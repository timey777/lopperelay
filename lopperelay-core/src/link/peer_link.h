#pragma once
// 会话管理：谁是可以安全发文件的设备。
//
// 它把"发现"和"信任"接在一起，但自己不认识广播包，也不认识界面：
//
//   发现层 ──WantPeer(名片, 地址, 端口)──▶ PeerLink ──握手──▶ 会话（加密字节流）
//                                            │
//                                            └──Sessions()──▶ 上层：谁已认证
//
// 线程模型：两个工作线程。
//   收线线程 —— 只听、只做监听方握手
//   维护线程 —— 拨排队中的候选 + 巡检会话是否还活着（见 ReapDeadSessions）
// 为什么必须分开：两边同时看见对方时都会去拨，如果收发共用一个线程，
// 双方都会卡在"等对方发挑战包"上（连接其实躺在 listen backlog 里没人 accept），
// 然后各自超时、重试、再互等。拆开之后，任何一方拨过来的连接都有人及时接。
// 所有回调都发生在这两个线程上，**别在里面直接改控件**。

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "identity/identity.h"
#include "link/handshake.h"
#include "link/peer_session.h"
#include "link/secure_channel.h"

namespace lopperelay {
namespace link {

// 发现层只需要这两个能力，不必认识 PeerLink 内部（接口隔离）
class IPeerLinkSink {
public:
    virtual ~IPeerLinkSink() {}

    // 我这边在哪个端口等连接；0 表示暂时没有连接能力
    virtual int ListenPort() const = 0;

    // 看到一台设备：帮我把安全连接建起来。已经连上的、刚试过冷却中的，由实现自己忽略。
    virtual void Offer(const PeerCard& card, const std::string& host, int port) = 0;
};

struct PeerLinkConfig {
    int port          = 0;     // 0 = 让系统挑，起来后读 port()
    int dialTimeoutMs = 2000;  // 拨号超时
    int retryMs       = 3000;  // 同一台设备两次尝试之间的间隔
};

class PeerLink {
public:
    // identity 的生命周期由上层保证（比本对象长）
    PeerLink(const Identity* identity, PeerCard self, PeerLinkConfig config = PeerLinkConfig());
    ~PeerLink();

    PeerLink(const PeerLink&) = delete;
    PeerLink& operator=(const PeerLink&) = delete;

    bool Start();
    void Stop();

    int  port() const { return port_; }
    bool listening() const { return port_ > 0; }

    // 发现层每看到一台设备就调一次：已经在会话里的会被忽略，刚试过的等冷却
    void WantPeer(const PeerCard& card, const std::string& host, int port);

    bool HasSession(const std::string& peerId) const;
    std::vector<PeerCard> Sessions() const;

    // 握手成功时回调一次（工作线程）
    using VerifiedHandler = std::function<void(const PeerCard&)>;
    void SetOnVerified(VerifiedHandler handler);

    // 会话开/关。传输层靠这两个回调决定"该不该给这台设备起接收线程"。
    // 同一个 peer 重连时：先 onClosed(旧)，再 onOpened(新)。
    using SessionHandler = std::function<void(std::shared_ptr<IPeerSession>)>;
    using ClosedHandler  = std::function<void(const std::string& peerId)>;
    void SetOnSession(SessionHandler onOpened, ClosedHandler onClosed);

    // 会话**真的断了**（对端关闭 / 保活判死 / 写失败），只有这条会通知；
    // 重连替换那种"先关旧再开新"不算，走上面那个 onClosed。
    // 上层据此立刻把设备标成不可达：心跳过期太钝，关机这件事 TCP 先知道。
    using LostHandler = std::function<void(const std::string& peerId)>;
    void SetOnSessionLost(LostHandler handler);

    // 取一条可用会话；没有（还没握手 / 已断）返回 nullptr
    std::shared_ptr<IPeerSession> GetSession(const std::string& peerId) const;

    // 自检用：手工塞一个未连接的候选，返回是否入队
    bool EnqueueForTest(const PeerCard& card, const std::string& host, int port);

private:
    struct Candidate {
        PeerCard    card;
        std::string host;
        int         port = 0;
        long long   lastAttemptMs = 0;
    };

    // 一条已经认证过的连接（channel 内部是 SecureChannel）
    struct Session {
        PeerCard                        card;
        std::shared_ptr<SessionChannel> channel;
    };

    struct Shared {
        std::mutex                          mu;
        std::map<std::string, Candidate>    pending;
        std::map<std::string, Session>      sessions;
        std::atomic<bool>                   running{false};
        int                                 listenState = 0;  // 0 未知 / 1 成功 / -1 失败
        std::condition_variable             ready;
        VerifiedHandler                     onVerified;
        SessionHandler                      onSessionOpened;
        ClosedHandler                       onSessionClosed;
        LostHandler                         onSessionLost;
    };

    void AcceptLoop(std::shared_ptr<Shared> sh);
    // 拨号 + 会话巡检（同一个线程：巡检不占时间，另开线程不划算）
    void ServiceLoop(std::shared_ptr<Shared> sh);
    // 清掉已经断掉的会话，并通知 lost / closed。断线信号有三个来源：
    // 对端的 FIN（读线程读到 EOF 直接 Close）、保活判死（内核置错）、写失败（Send 里 Close）——
    // 三个都会让 channel->open() 变 false，所以这里只看这一个判据。
    void ReapDeadSessions(const std::shared_ptr<Shared>& sh);
    bool TakeCandidate(const std::shared_ptr<Shared>& sh, Candidate* out);
    void AddSession(const std::shared_ptr<Shared>& sh, const SessionKeys& keys,
                    std::unique_ptr<net::IByteChannel> channel);

    const Identity*         identity_ = nullptr;
    PeerCard                self_;
    PeerLinkConfig          config_;
    std::shared_ptr<Shared> shared_;
    std::thread             worker_;   // 收线
    std::thread             dialer_;   // 拨号 + 巡检
    long long               lastReapMs_ = 0;   // 只在 dialer_ 线程上读写
    int                     port_ = 0;
};

}  // namespace link
}  // namespace lopperelay
