#include "link/peer_link.h"

#include <chrono>

#include "net/tcp_channel.h"
#include "util/random.h"

namespace lopperelay {
namespace link {

PeerLink::PeerLink(const Identity* identity, PeerCard self, PeerLinkConfig config)
    : identity_(identity)
    , self_(std::move(self))
    , config_(config)
    , shared_(std::make_shared<Shared>())
{
}

PeerLink::~PeerLink()
{
    Stop();
}

bool PeerLink::Start()
{
    if (shared_->running) return port_ > 0;
    if (identity_ == nullptr || !identity_->valid()) return false;

    shared_->running = true;
    std::shared_ptr<Shared> sh = shared_;
    worker_ = std::thread([this, sh] { AcceptLoop(sh); });
    dialer_ = std::thread([this, sh] { ServiceLoop(sh); });

    // 等监听结果：调用方拿到 port 之后要把它写进广播包，不能猜
    std::unique_lock<std::mutex> lock(sh->mu);
    sh->ready.wait_for(lock, std::chrono::seconds(2), [&sh] { return sh->listenState != 0; });
    if (sh->listenState != 1) port_ = 0;
    return port_ > 0;
}

void PeerLink::Stop()
{
    if (!shared_->running.exchange(false)) return;
    if (worker_.joinable()) worker_.join();
    if (dialer_.joinable()) dialer_.join();

    std::map<std::string, Session> closing;
    ClosedHandler closed;
    {
        std::lock_guard<std::mutex> lock(shared_->mu);
        closing.swap(shared_->sessions);
        shared_->pending.clear();
        closed = shared_->onSessionClosed;
        port_ = 0;
    }
    for (auto& item : closing) {
        if (item.second.channel) item.second.channel->Close();
        if (closed) closed(item.first);
    }
}

void PeerLink::WantPeer(const PeerCard& card, const std::string& host, int port)
{
    if (card.id.empty() || host.empty() || port <= 0) return;

    std::lock_guard<std::mutex> lock(shared_->mu);
    if (shared_->sessions.count(card.id) != 0) return;  // 已经认证过

    Candidate& candidate = shared_->pending[card.id];
    candidate.card = card;
    candidate.host = host;
    candidate.port = port;
}

bool PeerLink::EnqueueForTest(const PeerCard& card, const std::string& host, int port)
{
    if (card.id.empty() || host.empty() || port <= 0) return false;
    std::lock_guard<std::mutex> lock(shared_->mu);
    Candidate& candidate = shared_->pending[card.id];
    candidate.card = card;
    candidate.host = host;
    candidate.port = port;
    candidate.lastAttemptMs = 0;
    return true;
}

bool PeerLink::HasSession(const std::string& peerId) const
{
    std::lock_guard<std::mutex> lock(shared_->mu);
    return shared_->sessions.count(peerId) != 0;
}

std::vector<PeerCard> PeerLink::Sessions() const
{
    std::vector<PeerCard> cards;
    std::lock_guard<std::mutex> lock(shared_->mu);
    cards.reserve(shared_->sessions.size());
    for (const auto& item : shared_->sessions) cards.push_back(item.second.card);
    return cards;
}

void PeerLink::SetOnVerified(VerifiedHandler handler)
{
    std::lock_guard<std::mutex> lock(shared_->mu);
    shared_->onVerified = std::move(handler);
}

void PeerLink::SetOnSession(SessionHandler onOpened, ClosedHandler onClosed)
{
    std::lock_guard<std::mutex> lock(shared_->mu);
    shared_->onSessionOpened = std::move(onOpened);
    shared_->onSessionClosed = std::move(onClosed);
}

void PeerLink::SetOnSessionLost(LostHandler handler)
{
    std::lock_guard<std::mutex> lock(shared_->mu);
    shared_->onSessionLost = std::move(handler);
}

std::shared_ptr<IPeerSession> PeerLink::GetSession(const std::string& peerId) const
{
    std::lock_guard<std::mutex> lock(shared_->mu);
    auto it = shared_->sessions.find(peerId);
    if (it == shared_->sessions.end()) return nullptr;
    if (!it->second.channel || !it->second.channel->open()) return nullptr;
    return it->second.channel;
}

// 取一个该试的候选：跳过有会话的、冷却期内的
bool PeerLink::TakeCandidate(const std::shared_ptr<Shared>& sh, Candidate* out)
{
    std::lock_guard<std::mutex> lock(sh->mu);
    const long long now = util::NowMs();
    for (auto it = sh->pending.begin(); it != sh->pending.end(); ++it) {
        Candidate& candidate = it->second;
        if (sh->sessions.count(it->first) != 0) continue;
        if (candidate.lastAttemptMs != 0 && now - candidate.lastAttemptMs < config_.retryMs) {
            continue;
        }
        candidate.lastAttemptMs = now;
        *out = candidate;
        return true;
    }
    return false;
}

void PeerLink::AddSession(const std::shared_ptr<Shared>& sh, const SessionKeys& keys,
                          std::unique_ptr<net::IByteChannel> channel)
{
    PeerCard peer = keys.peer;
    auto secure = std::make_shared<SecureChannel>(std::move(channel), keys.sendKey, keys.recvKey);
    auto session = std::make_shared<SessionChannel>(peer, secure);

    VerifiedHandler verified;
    SessionHandler  opened;
    ClosedHandler   closed;
    std::shared_ptr<SessionChannel> replaced;
    {
        std::lock_guard<std::mutex> lock(sh->mu);
        auto existing = sh->sessions.find(peer.id);
        if (existing != sh->sessions.end()) replaced = existing->second.channel;

        sh->sessions[peer.id] = Session{peer, session};
        sh->pending.erase(peer.id);
        verified = sh->onVerified;
        opened = sh->onSessionOpened;
        closed = sh->onSessionClosed;
    }

    // 重连换掉旧连接：先让上层把旧接收线程收掉，再交新的出去，顺序不能反
    if (replaced && replaced.get() != session.get()) {
        replaced->Close();
        if (closed) closed(peer.id);
    }
    if (verified) verified(peer);  // 在工作线程上回调，上层自己决定要不要转 UI 线程
    if (opened) opened(session);
}

void PeerLink::AcceptLoop(std::shared_ptr<Shared> sh)
{
    net::TcpAcceptor acceptor;
    if (!acceptor.Listen(config_.port)) {
        {
            std::lock_guard<std::mutex> lock(sh->mu);
            sh->listenState = -1;
        }
        sh->ready.notify_all();
        return;
    }
    {
        std::lock_guard<std::mutex> lock(sh->mu);
        port_ = acceptor.port();   // Start() 在锁里读，别在锁外写
        sh->listenState = 1;
    }
    sh->ready.notify_all();

    while (sh->running) {
        std::unique_ptr<net::IByteChannel> incoming = acceptor.Accept(200);
        if (!incoming) continue;

        Handshake handshake(*identity_, self_);
        SessionKeys keys;
        if (handshake.Run(HandshakeRole::Listener, *incoming, &keys)) {
            AddSession(sh, keys, std::move(incoming));
        } else {
            incoming->Close();  // 密码不对 / 冒充：静默挂断
        }
        keys.Clear();
    }

    acceptor.Close();
}

void PeerLink::ServiceLoop(std::shared_ptr<Shared> sh)
{
    while (sh->running) {
        // 巡检放在这里而不是另开线程：这一段除了拨号没别的事，顺手做掉。
        // 它决定了"对端关机后界面多久变灰"，所以每轮都过一遍（内部 500ms 限频）。
        ReapDeadSessions(sh);

        Candidate candidate;
        if (!TakeCandidate(sh, &candidate)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }

        std::unique_ptr<net::IByteChannel> outgoing =
            net::TcpConnect(candidate.host, candidate.port, config_.dialTimeoutMs);
        if (!outgoing) continue;

        Handshake handshake(*identity_, self_);
        SessionKeys keys;
        if (handshake.Run(HandshakeRole::Dialer, *outgoing, &keys)) {
            AddSession(sh, keys, std::move(outgoing));
        } else {
            outgoing->Close();
        }
        keys.Clear();
    }
}

void PeerLink::ReapDeadSessions(const std::shared_ptr<Shared>& sh)
{
    const long long now = util::NowMs();
    if (lastReapMs_ != 0 && now - lastReapMs_ < 500) return;
    lastReapMs_ = now;

    // 断线判据只有 channel->open()：FIN / 保活判死 / 写失败最终都会把它关掉。
    // 注意不能只看 TCP 有没有 FIN —— 对端断电时是保活把 socket 置错的。
    std::vector<std::pair<std::string, std::shared_ptr<SessionChannel>>> dead;
    ClosedHandler closed;
    LostHandler   lost;
    {
        std::lock_guard<std::mutex> lock(sh->mu);
        for (auto it = sh->sessions.begin(); it != sh->sessions.end();) {
            const auto& channel = it->second.channel;
            if (channel && channel->open()) {
                ++it;
                continue;
            }
            dead.emplace_back(it->first, channel);
            it = sh->sessions.erase(it);
        }
        closed = sh->onSessionClosed;
        lost   = sh->onSessionLost;
    }

    // 锁外面再回调：上层会 StopWorker（要 join 读线程），占着锁会互相等
    for (const auto& item : dead) {
        if (item.second) item.second->Close();   // 已经是断的了，Close 幂等
        if (closed) closed(item.first);
        if (lost) lost(item.first);
    }
}

}  // namespace link
}  // namespace lopperelay
