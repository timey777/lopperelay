#pragma once
// 门面：界面只跟这一个对象打交道，不碰 Identity / Registry / PeerSource 的细节。
//
// 组合关系：
//   LoppeRelayService
//     ├── Identity           密码派生的身份
//     ├── DeviceRegistry     设备列表（观察者）
//     ├── IPeerSource        设备从哪来（策略，可换）
//     ├── PeerLink           安全问题：握手 + 加密会话（发现层通过 IPeerLinkSink 递交候选）
//     ├── TransferService    传输：排队 / 发送 / 接收 / 进度（每条会话两个线程）
//     └── ClipboardSync      剪贴板：本机复制 → 广播，对端发来 → 写回

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "identity/identity.h"
#include "model/device_registry.h"
#include "service/peer_source.h"
#include "transport/clipboard_sync.h"
#include "transport/mic_bridge.h"
#include "transport/transfer_service.h"

namespace lopperelay {

class LoppeRelayService : public link::IPeerLinkSink {
public:
    LoppeRelayService();
    ~LoppeRelayService();

    LoppeRelayService(const LoppeRelayService&) = delete;
    LoppeRelayService& operator=(const LoppeRelayService&) = delete;

    // 首次启动就是全部设置：一个名字 + 一个密码。
    // 失败时把原因写进 error（界面直接显示），返回 false。
    bool SignIn(const std::string& deviceName, const std::string& password,
                std::string* error);

    // 用已派生的身份登录（组配置恢复用）：不经过密码。
    bool SignInWithIdentity(const std::string& deviceName, Identity ident,
                            std::string* error);

    // 组身份：仅用于界面给任务归类，不影响握手/加密。SignIn 前设。
    void SetGroupIdentity(const std::string& id, const std::string& name)
    { groupId_ = id; groupName_ = name; }

    void SignOut();

    bool signedIn() const { return identity_.valid(); }

    const Identity& identity() const { return identity_; }

    const std::string& deviceName() const { return deviceName_; }
    void SetDeviceName(const std::string& name);

    // 设备唯一标识（MAC 派生或落盘随机）。要在 SignIn 前设；id 由 tag+uid 派生，
    // 重启不变、改名不变。
    void SetDeviceUid(const std::string& uid)
    { if (!signedIn()) deviceUid_ = uid; }

    // 本机在列表里的 id
    const std::string& selfId() const { return selfId_; }

    DeviceRegistry& devices() { return registry_; }
    const DeviceRegistry& devices() const { return registry_; }

    // 换发现方式（策略）。传 nullptr = 不发现任何设备。
    // 已经在运行时换，会先停旧的再起新的。
    void SetPeerSource(std::unique_ptr<IPeerSource> source);
    const char* peerSourceKind() const;

    // 把"在 UI 线程执行任务"的能力转给发现层（后台线程收到的设备要回到 UI 线程改列表）。
    // 桌面/安卓传 loppe::UiDispatcher::instance().post；不传的场合只适合无头自检。
    void SetUiPost(IPeerSource::UiPost post);

    // ── 传输与剪贴板 ──

    transport::TransferService& transfers() { return transfers_; }
    transport::ClipboardSync*   clipboard() { return clipboard_.get(); }
    transport::MicBridge&       mic() { return mic_; }

    // 收件目录。要在 SignIn / Start 之前设；不设就用工作目录下的 LoppeRelay/。
    void SetInboxDir(const std::string& dir);
    const std::string& inboxDir() const { return inboxDir_; }

    // 组策略：共享组要先问对方同意才发文件；自建组直接发。
    // 必须在 SignIn 前设（SignIn 会 Start），运行期别改。
    void SetRequireConfirm(bool require) { requireConfirm_ = require; }
    bool requireConfirm() const { return requireConfirm_; }

    // 该组参不参与跨设备剪贴板同步（自建组 = false）。
    // 不影响历史 / 界面"复制"：那两件事与本机系统剪贴板打交道，与组无关。
    // 同样要在 SignIn 前设。
    void SetClipboardEnabled(bool enabled) { clipboardEnabled_ = enabled; }
    bool clipboardEnabled() const { return clipboardEnabled_; }

    // 给某台设备发一个文件，返回任务 id（空串 = 文件不存在 / 设备 id 为空）。
    // 设备离线也能排队：会话建起来（对端上线）后自动开始。
    // peerName 只用于界面显示。**能传就传**：设备表的快照是异步落在 UI 线程上的，
    // 握手可能比它先到，这时候查表会查不到，界面上就会出现一串 id 而不是设备名。
    std::string SendFile(const std::string& path, const std::string& peerId,
                         const std::string& peerName = std::string());

    // 已经完成握手（= 确实知道密码）的设备。列表里的"在线"只说明广播还在，
    // 这里的才算"能安全发东西过去"。
    std::vector<link::PeerCard> verifiedPeers() const;

    using VerifiedHandler = std::function<void(const link::PeerCard&)>;

    // 回调在连接层的工作线程上发生，界面自己负责转回 UI 线程
    void SetOnPeerVerified(VerifiedHandler handler);

    // 收到发送请求（共享组）。回调在工作线程上，界面 post 回 UI 线程弹确认。
    using RequestHandler = transport::TransferService::RequestHandler;
    void SetOnRequest(RequestHandler handler);
    // 界面弹窗后作答：peerId 是请求来源，jobId 是那条请求
    bool AnswerRequest(const std::string& peerId, const std::string& jobId,
                       bool ok, const std::string& reason);

    // ── IPeerLinkSink：发现层 → 连接层 ──
    int  ListenPort() const override;
    void Offer(const link::PeerCard& card, const std::string& host, int port) override;

    void Start();
    void Stop();
    bool started() const { return started_; }

    // 立刻重新找一遍设备（手动搜索）：只给发现层丢个标志，发包在它自己的线程里。
    void RefreshDiscovery();

private:
    void PublishSelf();

    // 连接层的三个回调往同一处装：握手成功 / 会话真的断了。
    // 两边都要先过发现层（"在线"标记是它管的），再把事件交给界面。
    void InstallLinkCallbacks();
    // 会话状态 → 设备列表。有发现层就交给它（它才知道 peers 里有什么），
    // 没有（自检 / 自定义策略）就直接改注册表，并且要回 UI 线程改。
    void ReportReachability(const std::string& peerId, bool reachable);

    Identity                      identity_;
    std::string                   deviceName_;
    std::string                   deviceUid_;   // 本机稳定标识（id 的另一半来源）
    std::string                   selfId_;
    DeviceRegistry                registry_;
    std::unique_ptr<IPeerSource>  source_;
    std::unique_ptr<link::PeerLink> link_;
    VerifiedHandler               onVerified_;
    RequestHandler                onRequest_;
    IPeerSource::UiPost           uiPost_;

    transport::TransferService                 transfers_;
    transport::MicBridge                       mic_{&transfers_};
    std::unique_ptr<transport::ClipboardSync>  clipboard_;
    std::string                                inboxDir_;
    std::string                   groupId_;
    std::string                   groupName_;
    bool                          requireConfirm_   = false;
    bool                          clipboardEnabled_ = true;

    bool                          started_ = false;
};

}  // namespace lopperelay
