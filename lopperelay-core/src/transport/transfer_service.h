#pragma once
// 传输服务（门面）：排队、发送、接收、进度。
//
// 它把"一条会话"变成一个能干活的东西：
//
//   一条会话 = 一个读线程 + 一个写线程
//     读线程：收 Offer/Data/End/Ack/Abort/Clip，分派给接收端或回执表
//     写线程：从该设备的队列里取任务，调 SendFile 发完一个再取下一个
//
// 这就是"多线程发送"的落点：**N 台设备 = N 条写线程并行发**。同一条会话上的
// 多个文件仍然是串行的——一条 TCP 连接只有一个写方向，硬并行只会把帧搅乱。
//
// 为什么一条会话只有一个读者：帧是有序的，回执（Ack）和文件数据混在一条流里，
// 两个线程抢着读会互相吞掉对方的消息。所以"等回执"不能自己读，必须由读线程
// 收下来、写进回执表，写线程再去表里等。
//
// 会话没建立时任务留在 Queued：设备上线（会话打开）后自动开始，这就是离线排队。
// 队列在内存里，进程退出即丢——这是当前有意的简化，见 README。

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "link/peer_link.h"
#include "transport/file_receiver.h"
#include "transport/file_sender.h"
#include "transport/transfer.h"
#include "transport/wire.h"

namespace lopperelay {
namespace transport {

struct Worker;   // 定义在 transfer_service.cpp：一条会话的读线程 + 写线程

class TransferService {
public:
    struct Config {
        std::string inboxDir;                 // 收件目录（不存在会自动建）
        std::string groupId;                  // 组归属（界面显示用，可空）
        std::string groupName;
        long long   notifyIntervalMs = 120;   // 进度通知节流：UI 每秒最多看 8 次
        int         ackTimeoutMs     = 30000; // 等对端回执的超时
        std::size_t keepFinished     = 200;   // 完成的任务留多少条给界面显示
    };

    TransferService();
    ~TransferService();

    TransferService(const TransferService&) = delete;
    TransferService& operator=(const TransferService&) = delete;

    void Configure(const Config& config);
    const Config& config() const { return config_; }

    // 发送文件前是否要先问对方同意。共享组=true，自建组=false。
    // 只影响发件；收到文件永远由 onRequest 决定是否弹确认。
    void SetRequireConfirm(bool require) { requireConfirm_ = require; }
    bool requireConfirm() const { return requireConfirm_; }

    // 收到对方的发送请求（默认共享组的文件）。回调在工作线程上发生，
    // 界面自行 post 回 UI 线程弹确认框，再调 AnswerRequest。
    // 不设回调时默认放行——自建组/无头自检就是这个行为。
    using RequestHandler = std::function<void(const FileOffer& offer,
                                               const std::string& peerId,
                                               const std::string& peerName)>;
    void SetOnRequest(RequestHandler handler);

    // 对某条发送请求作答（同意=true）。界面弹窗后调用。
    // 返回是否真的发出去了（连接已断/请求已超时会返回 false）。
    bool AnswerRequest(const std::string& peerId, const std::string& jobId,
                       bool ok, const std::string& reason);

    // 接管连接的会话开关。不接之前：任务只会排队，谁也发不出去。
    void AttachLink(link::PeerLink* link);

    // 排队一个文件。返回 job id；参数不对返回空串。
    // peerName 只用于显示（界面传设备名进来），对端身份以 peerId 为准。
    std::string Enqueue(const std::string& path, const std::string& peerId,
                        const std::string& peerName);

    // 取消一个任务。已经在传的会在下一个 64 KiB 处停下并发 Abort 给对端。
    void Cancel(const std::string& jobId);

    // 任务快照（新的在前）。界面每次刷新拿一份，不持有内部引用。
    std::vector<TransferJob> jobs() const;
    std::vector<TransferJob> activeJobs() const;
    std::vector<TransferJob> finishedJobs() const;

    // 状态有任何变化就回调一次（工作线程上）。界面自己 UiDispatcher::post 回来。
    using Listener = std::function<void()>;
    void AddListener(Listener listener);

    // 剪贴板广播：发给所有已认证会话。返回发出去了几条。
    int BroadcastClip(const ClipMessage& clip);

    // 收到对端的剪贴板（工作线程）。上层负责写回系统剪贴板 + 记历史。
    using ClipHandler = std::function<void(const ClipMessage&, const std::string& fromName)>;
    void SetOnClip(ClipHandler handler);

    // 麦克风音频消息：发给所有已认证会话（工作线程调用，不在 UI 线程）。
    int BroadcastMicOn(const MicOnMessage& on);
    int BroadcastMicPcm(const MicPcmMessage& pcm);
    int BroadcastMicOff(const std::string& id);

    // 收到对端的音频消息（读线程）。上层解码、喂给平台输出设备。
    using MicOnHandler  = std::function<void(const MicOnMessage&, const std::string& fromName)>;
    using MicPcmHandler = std::function<void(const MicPcmMessage&, const std::string& fromName)>;
    using MicOffHandler = std::function<void(const std::string& id, const std::string& fromName)>;
    void SetOnMicOn(MicOnHandler handler);
    void SetOnMicPcm(MicPcmHandler handler);
    void SetOnMicOff(MicOffHandler handler);

    // 自检用：直接塞一条会话进来（不经过 PeerLink）。
    // 两端各塞一条内存管道会话，就能在同一个进程里跑完整的
    // "排队 → 发送 → 落盘 → 回执 → 完成"，不用开端口、也不会 flaky。
    void AttachSessionForTest(const std::shared_ptr<link::IPeerSession>& session);

private:
    friend struct Worker;

    struct JobEntry {
        TransferJob                        job;
        std::shared_ptr<std::atomic<bool>> cancel;  // 写线程每 64 KiB 看一次
    };

    // name 非空时用它当显示名 / 对端落盘名（传文件夹时是 "文件夹/子路径"）
    std::string EnqueueLocked(const std::string& path, const std::string& peerId,
                              const std::string& peerName,
                              const std::string& name = std::string());

    // 以下都在持有 mu_ 的上下文之外调用（监听者可能反过来读服务）
    void Notify(bool immediate);

    // ── Worker 用到的回调 ──
    struct Task {
        std::string                        id;
        std::string                        path;
        std::string                        name;   // 对端落盘用的相对路径（传文件夹时带子目录）
        std::shared_ptr<std::atomic<bool>> cancel;
    };
    bool TakeNext(const std::string& peerId, Task* out);
    void UpdateProgress(const std::string& jobId, std::uint64_t done, std::uint64_t size);
    void MarkDone(const std::string& jobId, const std::string& finalPath);
    void MarkFailed(const std::string& jobId, const std::string& error);
    void MarkCanceled(const std::string& jobId);
    bool IsJobCanceled(const std::string& jobId) const;
    void FlagCanceled(const std::string& jobId);
    void AddIncoming(const FileOffer& offer, const std::string& peerId,
                     const std::string& peerName);

    void OnSessionOpened(std::shared_ptr<link::IPeerSession> session);
    void OnSessionClosed(const std::string& peerId);
    void StartWorker(const std::shared_ptr<link::IPeerSession>& session);
    void StopWorker(const std::string& peerId);
    void StopAllWorkers();

    // 会话 attach/detach 串行化：StopWorker + StartWorker 必须成组执行。
    // AcceptLoop 与 ServiceLoop 会并发为同一 peer 回调，不串行就会建出两条
    // Worker 互相覆盖，被覆盖那条的两个 std::thread 仍 joinable → terminate。
    std::mutex                                    workerOpsMu_;
    mutable std::mutex                            mu_;
    std::map<std::string, JobEntry>               jobs_;
    std::vector<std::string>                      order_;     // 新的在前
    std::map<std::string, std::deque<std::string>> queues_;   // peerId → jobId
    std::map<std::string, std::shared_ptr<Worker>> workers_;
    std::vector<Listener>                         listeners_;
    ClipHandler                                   onClip_;
    MicOnHandler                                  onMicOn_;
    MicPcmHandler                                 onMicPcm_;
    MicOffHandler                                 onMicOff_;

    Config          config_;
    link::PeerLink* link_ = nullptr;
    std::atomic<std::uint64_t> nextId_{1};
    bool            requireConfirm_ = false;
    RequestHandler  onRequest_;

    std::mutex notifyMu_;
    long long  lastNotifyMs_ = 0;
};

}  // namespace transport
}  // namespace lopperelay
