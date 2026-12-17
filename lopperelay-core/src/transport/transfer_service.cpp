#include "transport/transfer_service.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <set>
#include <utility>

#include "util/path.h"
#include "util/random.h"

namespace fs = std::filesystem;

namespace lopperelay {
namespace transport {
namespace {

std::string MakeJobId()
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "j%016llx",
                  static_cast<unsigned long long>(util::RandomU64()));
    return buf;
}

void SleepMs(int ms)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

}  // namespace

// ───────────────────────────── 一条会话的工作单元 ─────────────────────────────

struct Worker {
    Worker(TransferService* o, std::shared_ptr<link::IPeerSession> s, const std::string& inbox)
        : owner(o)
        , session(std::move(s))
        , peerId(session->card().id)
        , peerName(session->card().name)
        , receiver(inbox)
    {
    }

    // 兜底：任何析构路径（包括 workers_ 里被 operator[] 覆盖）都先把两条
    // 线程收干净。std::thread 析构时若仍 joinable，会直接 std::terminate。
    ~Worker() { Stop(); }

    void Start()
    {
        running = true;
        reader = std::thread([this] { ReadLoop(); });
        writer = std::thread([this] { WriteLoop(); });
    }

    void Stop()
    {
        if (!running.exchange(false)) {
            Join();
            return;
        }
        if (session) session->Close();  // 打断阻塞中的 Receive
        Join();
    }

    void Join()
    {
        if (reader.joinable()) reader.join();
        if (writer.joinable()) writer.join();
    }

    // 等某条任务的回执。ok=true = 对端确认收到且校验通过；
    // 失败时把对端给的原因带回去，界面不用再猜"为什么没确认"。
    AckResult WaitAck(const std::string& jobId, int timeoutMs)
    {
        return WaitReply(acks, ackMu, ackCv, jobId, timeoutMs,
                         "对端在 " + std::to_string(timeoutMs / 1000) + " 秒内没有回执");
    }

    // 等对方对"能不能发"的回答。与 Ack 用两张表、两把锁：
    // 一条会话上可能同时有"请求许可"和"送达回执"，混在一张表里会互相吃掉。
    AckResult WaitPermit(const std::string& jobId, int timeoutMs)
    {
        return WaitReply(permits, permitMu, permitCv, jobId, timeoutMs,
                         "对方在 " + std::to_string(timeoutMs / 1000) + " 秒内没有回应");
    }

    // 把一次回答写进 permit 表，唤醒正在等的写线程。超时后没人等就直接丢弃，
    // 不会内存泄漏（下次同 id 会覆盖；这里不清也只是一条小 map）。
    void PutPermit(const std::string& jobId, bool ok, const std::string& reason)
    {
        {
            std::lock_guard<std::mutex> lock(permitMu);
            permits[jobId] = std::make_pair(ok, reason);
        }
        permitCv.notify_all();
    }

    // 界面（或默认放行路径）作答：把 Permit 消息发回对端。
    bool SendPermit(const std::string& jobId, bool ok, const std::string& reason)
    {
        if (!session) return false;
        std::string message;
        if (!EncodePermit(jobId, ok, reason, &message)) return false;
        return session->Send(message);
    }

    // 等答复的公共实现（Ack 与 Permit 各传各的表/锁/条件变量）
    static AckResult WaitReply(std::map<std::string, std::pair<bool, std::string>>& table,
                               std::mutex& mu, std::condition_variable& cv,
                               const std::string& jobId, int timeoutMs,
                               const std::string& timeoutText)
    {
        std::unique_lock<std::mutex> lock(mu);
        const bool arrived = cv.wait_for(
            lock, std::chrono::milliseconds(timeoutMs),
            [&table, &jobId] { return table.count(jobId) != 0; });
        if (!arrived) return AckResult{false, timeoutText};
        AckResult out;
        out.ok = table[jobId].first;
        out.reason = table[jobId].second;
        table.erase(jobId);
        return out;
    }

    void ReadLoop()
    {
        while (running) {
            std::string message;
            const link::ReadResult result = session->Receive(&message, 300);
            if (result == link::ReadResult::Timeout) continue;
            if (result == link::ReadResult::Closed) break;
            Handle(message);
        }
        // 读线程是"连接是否还活着"的唯一判断者：它退出了，写线程也不用再试
        running = false;
    }

    void WriteLoop()
    {
        while (running) {
            TransferService::Task task;
            if (!owner->TakeNext(peerId, &task)) {
                SleepMs(150);  // 队列空：轻量轮询，别为一条空闲会话耗一个核心
                continue;
            }

            // 共享组要先问对方同意：传 WaitPermit；自建组不传，直接发。
            // 用 owner 的配置决定，而不是会话——同一进程里不同组策略不同。
            PermitWaiter permitWaiter;
            if (owner->requireConfirm_) {
                permitWaiter = [this](const std::string& id, int timeoutMs) {
                    return WaitPermit(id, timeoutMs);
                };
            }

            SendResult result = SendFile(
                *session, task.id, task.path, task.name, *task.cancel,
                [this, &task](std::uint64_t done, std::uint64_t total) {
                    owner->UpdateProgress(task.id, done, total);
                },
                [this](const std::string& id, int timeoutMs) { return WaitAck(id, timeoutMs); },
                permitWaiter);

            if (result.ok) {
                owner->MarkDone(task.id, task.path);
            } else if (result.canceled) {
                owner->MarkCanceled(task.id);
            } else {
                owner->MarkFailed(task.id, result.error);
            }
        }
    }

    void Handle(const std::string& message)
    {
        switch (PeekType(message)) {
        case MsgType::Request: HandleRequest(message); break;
        case MsgType::Permit:  HandlePermit(message); break;
        case MsgType::Offer:   HandleOffer(message); break;
        case MsgType::Data:    HandleData(message); break;
        case MsgType::End:     HandleEnd(message); break;
        case MsgType::Ack:     HandleAck(message); break;
        case MsgType::Abort:   HandleAbort(message); break;
        case MsgType::Clip:    HandleClip(message); break;
        case MsgType::MicOn:   HandleMicOn(message); break;
        case MsgType::MicPcm:  HandleMicPcm(message); break;
        case MsgType::MicOff:  HandleMicOff(message); break;
        default: break;  // 不认识的消息直接忽略：宁可少做，不要乱做
        }
    }

    void SendAbort(const std::string& id, const std::string& reason)
    {
        std::string message;
        if (EncodeAbort(id, reason, &message)) session->Send(message);
    }

    // 对方请求"我能不能发这个文件"。有上层回调就交给它弹窗决定；
    // 没有回调（自建组 / 无头自检）就当场放行——这是免确认组的语义。
    void HandleRequest(const std::string& message)
    {
        FileOffer offer;
        if (!DecodeRequest(message, &offer)) return;

        if (owner->onRequest_) {
            owner->onRequest_(offer, peerId, peerName);
        } else {
            SendPermit(offer.id, true, std::string());
        }
    }

    // 收到对方对"我发出去的请求"的回答：唤醒写线程的 WaitPermit。
    // 拒绝时顺便把本地任务标记失败，发件箱立刻显示原因，不用等文件数据。
    void HandlePermit(const std::string& message)
    {
        std::string id, reason;
        bool ok = false;
        if (!DecodePermit(message, &id, &ok, &reason)) return;
        PutPermit(id, ok, reason);
        if (!ok) owner->MarkFailed(id, reason.empty() ? "对方拒绝了文件" : reason);
    }

    void HandleOffer(const std::string& message)
    {
        FileOffer offer;
        if (!DecodeOffer(message, &offer)) return;

        std::string reason;
        if (!receiver.Begin(offer, &reason)) {
            SendAbort(offer.id, reason);
            return;
        }
        owner->AddIncoming(offer, peerId, peerName);
    }

    void HandleData(const std::string& message)
    {
        std::string id, chunk;
        std::uint64_t offset = 0;
        if (!DecodeData(message, &id, &offset, &chunk)) return;

        if (owner->IsJobCanceled(id)) {
            if (abortedIncoming_.insert(id).second) {
                receiver.Abort(id);
                SendAbort(id, "接收方取消");
            }
            return;
        }

        std::string reason;
        if (!receiver.Write(id, offset, chunk.data(), chunk.size(), &reason)) {
            receiver.Abort(id);
            owner->MarkFailed(id, reason);
            SendAbort(id, reason);
            return;
        }

        FileReceiver::Progress progress;
        if (receiver.GetProgress(id, &progress)) {
            owner->UpdateProgress(id, progress.done, progress.size);
        }
    }

    void HandleEnd(const std::string& message)
    {
        std::string id;
        std::uint8_t digest[32] = {0};
        bool hasDigest = false;
        if (!DecodeEnd(message, &id, digest)) return;
        // DecodeEnd 把"没有摘要"写成全 0，接收端据此跳过校验
        for (int i = 0; i < 32; ++i) {
            if (digest[i] != 0) { hasDigest = true; break; }
        }

        if (owner->IsJobCanceled(id)) {
            if (abortedIncoming_.insert(id).second) {
                receiver.Abort(id);
                SendAbort(id, "接收方取消");
            }
            return;
        }

        std::string finalPath;
        std::string reason;
        const bool ok = receiver.Finish(id, hasDigest ? digest : nullptr, &finalPath, &reason);

        std::string ack;
        if (EncodeAck(id, ok, ok ? std::string() : reason, &ack)) session->Send(ack);

        if (ok) {
            owner->MarkDone(id, finalPath);
        } else {
            owner->MarkFailed(id, reason);
        }
    }

    void HandleAck(const std::string& message)
    {
        std::string id, reason;
        bool ok = false;
        if (!DecodeAck(message, &id, &ok, &reason)) return;

        {
            std::lock_guard<std::mutex> lock(ackMu);
            acks[id] = std::make_pair(ok, reason);
        }
        ackCv.notify_all();
    }

    void HandleAbort(const std::string& message)
    {
        std::string id, reason;
        if (!DecodeAbort(message, &id, &reason)) return;
        receiver.Abort(id);
        const std::string text = reason.empty() ? "对端中止" : ("对端中止：" + reason);

        // 中止也是回执：不然发送方要干等 30 秒，最后只看到一句笼统的"没有确认"。
        {
            std::lock_guard<std::mutex> lock(ackMu);
            acks[id] = std::make_pair(false, text);
        }
        ackCv.notify_all();
        owner->MarkFailed(id, text);
        owner->FlagCanceled(id);
    }

    void HandleClip(const std::string& message)
    {
        ClipMessage clip;
        if (!DecodeClip(message, &clip)) return;
        if (owner->onClip_) owner->onClip_(clip, peerName);
    }

    void HandleMicOn(const std::string& message)
    {
        MicOnMessage on;
        if (!DecodeMicOn(message, &on)) return;
        if (owner->onMicOn_) owner->onMicOn_(on, peerName);
    }

    void HandleMicPcm(const std::string& message)
    {
        MicPcmMessage pcm;
        if (!DecodeMicPcm(message, &pcm)) return;
        if (owner->onMicPcm_) owner->onMicPcm_(pcm, peerName);
    }

    void HandleMicOff(const std::string& message)
    {
        std::string id;
        if (!DecodeMicOff(message, &id)) return;
        if (owner->onMicOff_) owner->onMicOff_(id, peerName);
    }

    TransferService*                    owner = nullptr;
    std::shared_ptr<link::IPeerSession> session;
    std::string                         peerId;
    std::string                         peerName;
    FileReceiver                        receiver;
    std::atomic<bool>                   running{false};
    std::thread                         reader;
    std::thread                         writer;

    std::mutex                                          ackMu;
    std::condition_variable                             ackCv;
    std::map<std::string, std::pair<bool, std::string>> acks;

    std::mutex                                          permitMu;
    std::condition_variable                             permitCv;
    std::map<std::string, std::pair<bool, std::string>> permits;
    std::set<std::string>                               abortedIncoming_;
};

// ───────────────────────────── TransferService ─────────────────────────────

TransferService::TransferService() = default;

TransferService::~TransferService()
{
    StopAllWorkers();
}

void TransferService::Configure(const Config& config)
{
    config_ = config;
    if (!config_.inboxDir.empty()) {
        std::error_code ec;
        fs::create_directories(util::PathFromUtf8(config_.inboxDir), ec);
    }
}

void TransferService::AttachLink(link::PeerLink* link)
{
    if (link == nullptr) {
        // 连接层要走了：先把工作线程收干净，别让它们在会话销毁后再去读通道
        StopAllWorkers();
        link_ = nullptr;
        return;
    }
    link_ = link;

    link_->SetOnSession(
        [this](std::shared_ptr<link::IPeerSession> session) { OnSessionOpened(std::move(session)); },
        [this](const std::string& peerId) { OnSessionClosed(peerId); });
}

// ── 会话生命周期 ──

void TransferService::OnSessionOpened(std::shared_ptr<link::IPeerSession> session)
{
    if (!session) return;
    StopWorker(session->card().id);   // 重连：旧连接的工作线程先收掉
    StartWorker(session);
}

void TransferService::OnSessionClosed(const std::string& peerId)
{
    StopWorker(peerId);
}

void TransferService::StartWorker(const std::shared_ptr<link::IPeerSession>& session)
{
    // AcceptLoop / ServiceLoop 会并发为同一 peer 回调，整个替换过程必须串行。
    std::lock_guard<std::mutex> ops(workerOpsMu_);

    auto worker = std::make_shared<Worker>(this, session, config_.inboxDir);
    std::shared_ptr<Worker> old;
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = workers_.find(worker->peerId);
        if (it != workers_.end()) {
            old = std::move(it->second);
            it->second = worker;
        } else {
            workers_.emplace(worker->peerId, worker);
        }
    }
    // 摘下来的旧 Worker 必须在锁外 Stop：它的读线程回调还可能要拿 mu_。
    // 先收干净旧的再启新的，避免同一 peer 短时间存在两个读线程抢同一条流。
    if (old) old->Stop();
    worker->Start();
}

void TransferService::StopWorker(const std::string& peerId)
{
    std::lock_guard<std::mutex> ops(workerOpsMu_);
    std::shared_ptr<Worker> worker;
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = workers_.find(peerId);
        if (it == workers_.end()) return;
        worker = std::move(it->second);
        workers_.erase(it);
    }
    worker->Stop();
}

void TransferService::StopAllWorkers()
{
    std::lock_guard<std::mutex> ops(workerOpsMu_);
    std::map<std::string, std::shared_ptr<Worker>> all;
    {
        std::lock_guard<std::mutex> lock(mu_);
        all.swap(workers_);
    }
    for (auto& item : all) item.second->Stop();
}

// ── 排队与取消 ──

std::string TransferService::Enqueue(const std::string& path, const std::string& peerId,
                                     const std::string& peerName)
{
    if (path.empty() || peerId.empty()) return "";

    const fs::path fsPath = util::PathFromUtf8(path);
    std::error_code ec;

    // 传文件夹：递归收集，按"文件夹名/子路径"逐个入队 —— 接收端会建出同样的目录树。
    // 上限 2000 个文件：一次拖一个巨大目录不该把队列和内存塞爆。
    if (fs::is_directory(fsPath, ec)) {
        constexpr std::size_t kMaxDirFiles = 2000;
        const std::string root = util::PathToUtf8(fsPath.filename());
        std::vector<std::pair<std::string, std::string>> files;   // {绝对路径, 相对名}

        fs::recursive_directory_iterator it(fsPath, fs::directory_options::skip_permission_denied, ec);
        const fs::recursive_directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code typeEc;
            if (!it->is_regular_file(typeEc) || typeEc) continue;   // 目录 / 符号链接 / 设备文件都跳过
            std::error_code relEc;
            const fs::path rel = fs::relative(it->path(), fsPath, relEc);
            if (relEc) continue;
            files.emplace_back(util::PathToUtf8(it->path()),
                               root + "/" + rel.generic_string());
            if (files.size() >= kMaxDirFiles) break;
        }
        if (files.empty()) return "";

        std::string firstId;
        {
            std::lock_guard<std::mutex> lock(mu_);
            for (const auto& f : files) {
                const std::string id = EnqueueLocked(f.first, peerId, peerName, f.second);
                if (firstId.empty()) firstId = id;
            }
        }
        if (!firstId.empty()) Notify(true);
        return firstId;
    }

    if (!fs::is_regular_file(fsPath, ec)) return "";

    std::string id;
    {
        std::lock_guard<std::mutex> lock(mu_);
        id = EnqueueLocked(path, peerId, peerName);
    }
    if (!id.empty()) Notify(true);
    return id;
}

std::string TransferService::EnqueueLocked(const std::string& path, const std::string& peerId,
                                           const std::string& peerName, const std::string& name)
{
    JobEntry entry;
    entry.job.id = MakeJobId();
    entry.job.peerId = peerId;
    entry.job.peerName = peerName;
    entry.job.groupId = config_.groupId;
    entry.job.groupName = config_.groupName;
    entry.job.fileName = name.empty()
                             ? util::PathToUtf8(util::PathFromUtf8(path).filename())
                             : name;
    entry.job.path = path;
    entry.job.dir = TransferDir::Outgoing;
    entry.job.state = TransferState::Queued;
    entry.job.createdMs = TransferJob::wallMs();

    std::error_code ec;
    entry.job.size = static_cast<std::uint64_t>(fs::file_size(util::PathFromUtf8(path), ec));
    if (ec) entry.job.size = 0;
    entry.cancel = std::make_shared<std::atomic<bool>>(false);

    const std::string id = entry.job.id;
    jobs_[id] = entry;
    order_.insert(order_.begin(), id);
    queues_[peerId].push_back(id);

    // 只留最近 keepFinished 条完成的；正在传的永不清理
    if (order_.size() > config_.keepFinished) {
        for (std::size_t i = order_.size(); i-- > 0;) {
            if (order_.size() <= config_.keepFinished) break;
            const std::string& old = order_[i];
            auto it = jobs_.find(old);
            if (it == jobs_.end()) {
                order_.erase(order_.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            if (!it->second.job.finished()) continue;
            jobs_.erase(it);
            order_.erase(order_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    return id;
}

void TransferService::Cancel(const std::string& jobId)
{
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = jobs_.find(jobId);
        if (it == jobs_.end()) return;

        TransferJob& job = it->second.job;
        if (job.finished()) return;
        job.state = TransferState::Canceled;
        job.error = "已取消";
        job.finishedMs = TransferJob::nowMs();
        if (it->second.cancel) it->second.cancel->store(true);
    }
    Notify(true);
}

// ── 任务快照 ──

std::vector<TransferJob> TransferService::jobs() const
{
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<TransferJob> out;
    out.reserve(order_.size());
    for (const std::string& id : order_) {
        auto it = jobs_.find(id);
        if (it != jobs_.end()) out.push_back(it->second.job);
    }
    return out;
}

std::vector<TransferJob> TransferService::activeJobs() const
{
    std::vector<TransferJob> out;
    for (const TransferJob& job : jobs()) {
        if (!job.finished()) out.push_back(job);
    }
    return out;
}

std::vector<TransferJob> TransferService::finishedJobs() const
{
    std::vector<TransferJob> out;
    for (const TransferJob& job : jobs()) {
        if (job.finished()) out.push_back(job);
    }
    return out;
}

void TransferService::AddListener(Listener listener)
{
    if (!listener) return;
    std::lock_guard<std::mutex> lock(mu_);
    listeners_.push_back(std::move(listener));
}

// ── Worker 回调 ──

bool TransferService::TakeNext(const std::string& peerId, Task* out)
{
    if (out == nullptr) return false;

    std::lock_guard<std::mutex> lock(mu_);
    auto queueIt = queues_.find(peerId);
    if (queueIt == queues_.end()) return false;

    std::deque<std::string>& queue = queueIt->second;
    while (!queue.empty()) {
        const std::string id = queue.front();
        queue.pop_front();

        auto it = jobs_.find(id);
        if (it == jobs_.end()) continue;

        JobEntry& entry = it->second;
        if (entry.job.state != TransferState::Queued) continue;  // 已取消 / 已失败

        entry.job.state = TransferState::Sending;
        entry.job.startedMs = TransferJob::nowMs();
        entry.job.done = 0;

        out->id = id;
        out->path = entry.job.path;
        out->name = entry.job.fileName;
        out->cancel = entry.cancel;
        return true;
    }
    return false;
}

void TransferService::UpdateProgress(const std::string& jobId, std::uint64_t done,
                                     std::uint64_t size)
{
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = jobs_.find(jobId);
        if (it == jobs_.end()) return;
        TransferJob& job = it->second.job;
        if (job.finished()) return;
        job.done = done;
        if (size > 0) job.size = size;
        if (job.startedMs == 0) job.startedMs = TransferJob::nowMs();
    }
    Notify(false);  // 节流：一块 64 KiB 一次回调，界面扛不住也没必要扛
}

void TransferService::MarkDone(const std::string& jobId, const std::string& finalPath)
{
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = jobs_.find(jobId);
        if (it == jobs_.end()) return;
        TransferJob& job = it->second.job;
        if (job.finished()) return;
        job.state = TransferState::Done;
        job.done = job.size;
        job.finishedMs = TransferJob::nowMs();
        if (!finalPath.empty()) job.path = finalPath;
        job.error.clear();
    }
    Notify(true);
}

void TransferService::MarkFailed(const std::string& jobId, const std::string& error)
{
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = jobs_.find(jobId);
        if (it == jobs_.end()) return;
        TransferJob& job = it->second.job;
        if (job.finished()) return;
        job.state = TransferState::Failed;
        job.error = error;
        job.finishedMs = TransferJob::nowMs();
    }
    Notify(true);
}

void TransferService::MarkCanceled(const std::string& jobId)
{
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = jobs_.find(jobId);
        if (it == jobs_.end()) return;
        TransferJob& job = it->second.job;
        if (job.finished()) return;
        job.state = TransferState::Canceled;
        job.error = "已取消";
        job.finishedMs = TransferJob::nowMs();
    }
    Notify(true);
}

bool TransferService::IsJobCanceled(const std::string& jobId) const
{
    std::lock_guard<std::mutex> lock(mu_);
    auto it = jobs_.find(jobId);
    return it != jobs_.end() && it->second.job.state == TransferState::Canceled;
}

void TransferService::FlagCanceled(const std::string& jobId)
{
    std::lock_guard<std::mutex> lock(mu_);
    auto it = jobs_.find(jobId);
    if (it == jobs_.end()) return;
    if (it->second.cancel) it->second.cancel->store(true);
}

void TransferService::AddIncoming(const FileOffer& offer, const std::string& peerId,
                                  const std::string& peerName)
{
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto existing = jobs_.find(offer.id);
        if (existing != jobs_.end()) {
            TransferJob& job = existing->second.job;
            job.state = TransferState::Sending;
            job.done = 0;
            job.size = offer.size;
            job.createdMs = TransferJob::wallMs();
            job.startedMs = TransferJob::nowMs();
            job.finishedMs = 0;
            job.error.clear();
        } else {
            JobEntry entry;
            entry.job.id = offer.id;
            entry.job.peerId = peerId;
            entry.job.peerName = peerName;
            entry.job.groupId = config_.groupId;
            entry.job.groupName = config_.groupName;
            entry.job.fileName = SafeRelativePath(offer.name);
            entry.job.size = offer.size;
            entry.job.dir = TransferDir::Incoming;
            entry.job.state = TransferState::Sending;
            entry.job.createdMs = TransferJob::wallMs();
            entry.job.startedMs = TransferJob::nowMs();
            entry.cancel = std::make_shared<std::atomic<bool>>(false);
            jobs_[offer.id] = entry;
            order_.insert(order_.begin(), offer.id);
        }
    }
    Notify(true);
}

// ── 剪贴板 ──

int TransferService::BroadcastClip(const ClipMessage& clip)
{
    std::string message;
    if (!EncodeClip(clip, &message)) return 0;

    std::vector<std::shared_ptr<Worker>> workers;
    {
        std::lock_guard<std::mutex> lock(mu_);
        workers.reserve(workers_.size());
        for (auto& item : workers_) workers.push_back(item.second);
    }

    int sent = 0;
    for (auto& worker : workers) {
        if (worker->session && worker->session->Send(message)) ++sent;
    }
    return sent;
}

namespace {

int BroadcastMic(const std::string& message,
                 std::mutex& mu,
                 const std::map<std::string, std::shared_ptr<Worker>>& workers)
{
    std::vector<std::shared_ptr<Worker>> snapshot;
    {
        std::lock_guard<std::mutex> lock(mu);
        snapshot.reserve(workers.size());
        for (const auto& item : workers) snapshot.push_back(item.second);
    }
    int sent = 0;
    for (const auto& worker : snapshot) {
        if (worker->session && worker->session->Send(message)) ++sent;
    }
    return sent;
}

}  // namespace

int TransferService::BroadcastMicOn(const MicOnMessage& on)
{
    std::string message;
    if (!EncodeMicOn(on, &message)) return 0;
    return BroadcastMic(message, mu_, workers_);
}

int TransferService::BroadcastMicPcm(const MicPcmMessage& pcm)
{
    std::string message;
    if (!EncodeMicPcm(pcm, &message)) return 0;
    return BroadcastMic(message, mu_, workers_);
}

int TransferService::BroadcastMicOff(const std::string& id)
{
    std::string message;
    if (!EncodeMicOff(id, &message)) return 0;
    return BroadcastMic(message, mu_, workers_);
}

void TransferService::SetOnMicOn(MicOnHandler handler)
{
    std::lock_guard<std::mutex> lock(mu_);
    onMicOn_ = std::move(handler);
}

void TransferService::SetOnMicPcm(MicPcmHandler handler)
{
    std::lock_guard<std::mutex> lock(mu_);
    onMicPcm_ = std::move(handler);
}

void TransferService::SetOnMicOff(MicOffHandler handler)
{
    std::lock_guard<std::mutex> lock(mu_);
    onMicOff_ = std::move(handler);
}

void TransferService::AttachSessionForTest(const std::shared_ptr<link::IPeerSession>& session)
{
    if (session) StartWorker(session);
}

void TransferService::SetOnClip(ClipHandler handler)
{
    std::lock_guard<std::mutex> lock(mu_);
    onClip_ = std::move(handler);
}

void TransferService::SetOnRequest(RequestHandler handler)
{
    std::lock_guard<std::mutex> lock(mu_);
    onRequest_ = std::move(handler);
}

bool TransferService::AnswerRequest(const std::string& peerId, const std::string& jobId,
                                    bool ok, const std::string& reason)
{
    std::shared_ptr<Worker> worker;
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = workers_.find(peerId);
        if (it == workers_.end()) return false;
        worker = it->second;
    }
    // 读线程回 Permit 消息；写线程那边由对端的 HandlePermit 唤醒。
    // 本地不 PutPermit：这是"我发给别人"的请求，答复在对端，这里只负责回包。
    return worker->SendPermit(jobId, ok, reason);
}

// ── 通知 ──

void TransferService::Notify(bool immediate)
{
    const long long now = TransferJob::nowMs();
    {
        std::lock_guard<std::mutex> lock(notifyMu_);
        if (!immediate && now - lastNotifyMs_ < config_.notifyIntervalMs) return;
        lastNotifyMs_ = now;
    }

    std::vector<Listener> listeners;
    {
        std::lock_guard<std::mutex> lock(mu_);
        listeners = listeners_;
    }
    // 在锁外调：监听者常常要反过来读 jobs()，持锁调会自己把自己锁死
    for (auto& listener : listeners) listener();
}

}  // namespace transport
}  // namespace lopperelay
