#include "service/lopperelay_service.h"

#include <cstdint>

#include "crypto/sha256.h"
#include "service/lan_peer_source.h"

namespace lopperelay {
namespace {

Platform HostPlatform()
{
#if defined(__ANDROID__)
    return Platform::Android;
#elif defined(_WIN32)
    return Platform::Windows;
#elif defined(__APPLE__)
    return Platform::MacOS;
#elif defined(__linux__)
    return Platform::Linux;
#else
    return Platform::Unknown;
#endif
}

// 本机 id：由 身份 tag + 设备 uid 派生。uid 是这台机器的稳定标识
// （MAC 派生或首次随机后落盘），所以重启不变；改名也不变——名字只是昵称，
// 换密码才换 id（换密码本来就等于换了身份）。
std::string MakeSelfId(const std::string& tag, const std::string& uid)
{
    const std::string seed = tag + "/" + uid;
    std::uint8_t digest[32];
    crypto::Sha256(seed.data(), seed.size(), digest);
    std::string id = crypto::ToHex(digest, 4);  // 8 个十六进制字符够用
    crypto::Wipe(digest, sizeof(digest));
    return id;
}

}  // namespace

LoppeRelayService::LoppeRelayService()
    : source_(new LanPeerSource())
{
}

LoppeRelayService::~LoppeRelayService()
{
    Stop();
    identity_.Clear();
}

bool LoppeRelayService::SignIn(const std::string& deviceName, const std::string& password,
                          std::string* error)
{
    std::string reason;
    if (!Identity::CheckPassword(password, &reason)) {
        if (error) *error = reason;
        return false;
    }

    Identity next = Identity::FromPassword(password);
    if (!next.valid()) {
        if (error) *error = "身份创建失败";
        return false;
    }

    return SignInWithIdentity(deviceName, next, error);
}

bool LoppeRelayService::SignInWithIdentity(const std::string& deviceName,
                                      Identity ident, std::string* error)
{
    if (!ident.valid()) {
        if (error) *error = "身份无效";
        return false;
    }

    Stop();

    identity_ = ident;
    ident.Clear();              // 临时件用完就抹，密钥只留一份在 identity_ 里

    deviceName_ = deviceName.empty() ? "本机" : deviceName;
    // id = tag + 设备 uid（MAC 派生或落盘随机），与名字无关；uid 没设过时
    // 退回用名字派生（无头自检等场景），不影响真实应用的稳定 id。
    const std::string& idSource = deviceUid_.empty() ? deviceName_ : deviceUid_;
    selfId_ = MakeSelfId(identity_.tag(), idSource);

    registry_.ClearPeers();
    PublishSelf();
    Start();

    if (error) error->clear();
    return true;
}

void LoppeRelayService::SignOut()
{
    Stop();
    registry_.ClearPeers();
    registry_.Remove(selfId_);
    identity_.Clear();
    selfId_.clear();
    deviceName_.clear();
}

void LoppeRelayService::SetDeviceName(const std::string& name)
{
    if (name.empty() || name == deviceName_) return;
    deviceName_ = name;
    if (!identity_.valid()) return;

    // 名字只是昵称：id 不变，直接广播新名字，对端按 id 更新显示
    PublishSelf();
}

void LoppeRelayService::SetUiPost(IPeerSource::UiPost post)
{
    uiPost_ = post;
    if (source_) source_->SetUiPost(post);
}

void LoppeRelayService::SetInboxDir(const std::string& dir)
{
    inboxDir_ = dir;
}

std::string LoppeRelayService::SendFile(const std::string& path, const std::string& peerId,
                                   const std::string& peerName)
{
    if (path.empty() || peerId.empty()) return std::string();

    // 名字优先用调用方给的（来自对端名片，一定是对的）；
    // 没给才查设备表——但设备表的快照是异步落的，这一刻可能还查不到。
    std::string name = peerName;
    if (name.empty()) {
        const Device* device = registry_.Find(peerId);
        name = (device != nullptr) ? device->name() : peerId;
    }
    return transfers_.Enqueue(path, peerId, name);
}

void LoppeRelayService::SetPeerSource(std::unique_ptr<IPeerSource> source)
{
    const bool wasStarted = started_;
    Stop();
    source_ = std::move(source);
    if (wasStarted) Start();
}

const char* LoppeRelayService::peerSourceKind() const
{
    return source_ ? source_->Kind() : "无";
}

void LoppeRelayService::Start()
{
    if (started_ || !identity_.valid()) return;

    // 连接层先起来：发现层要把它监听的端口写进广播包
    if (!link_) {
        link::PeerCard self;
        self.tag = identity_.tag();
        self.id = selfId_;
        self.name = deviceName_;
        self.platform = HostPlatform();

        link::PeerLinkConfig config;   // port = 0：让系统挑，避免同机多开抢端口
        link_ = std::unique_ptr<link::PeerLink>(new link::PeerLink(&identity_, self, config));
        InstallLinkCallbacks();
        link_->Start();
    }

    // 传输层：先接管会话开关（此后每建立一条会话，就多一对收发线程）
    transfers_.SetRequireConfirm(requireConfirm_);
    transfers_.SetOnRequest(onRequest_);
    if (transfers_.config().inboxDir.empty()) {
        transport::TransferService::Config cfg;
        cfg.inboxDir = inboxDir_.empty() ? std::string("LoppeRelay") : inboxDir_;
        cfg.groupId = groupId_;
        cfg.groupName = groupName_;
        transfers_.Configure(cfg);
    }
    transfers_.AttachLink(link_.get());

    // 每个组都有 ClipboardSync：它同时管「本机历史 + 写系统剪贴板」和「跨设备同步」。
    // clipboardEnabled_ 只决定要不要同步（轮询/广播），不影响界面上的"复制"——
    // 复制只是把一段文字写进本机系统剪贴板，跟组参不参与同步无关。
    if (!clipboard_) {
        clipboard_.reset(
            new transport::ClipboardSync(&transfers_, transport::CreateClipboard()));
        clipboard_->SetEnabled(clipboardEnabled_);
    }
    // 对端发来的剪贴板：写回本机 + 记历史（在传输层的工作线程上，本身不碰控件）
    transfers_.SetOnClip([this](const transport::ClipMessage& clip, const std::string& from) {
        if (clipboard_) clipboard_->ApplyRemote(clip, from);
    });
    if (clipboard_) clipboard_->Start();

    // 音频流：收到对端的 MicOn/Pcm/Off 交给本组的 MicBridge 解码。
    // 是否真的喂给虚拟麦克风由宿主 SetSink 决定（没设就只收不播）。
    transfers_.SetOnMicOn([this](const transport::MicOnMessage& on, const std::string& from) {
        mic_.OnMicOn(on, from);
    });
    transfers_.SetOnMicPcm([this](const transport::MicPcmMessage& pcm, const std::string& from) {
        mic_.OnMicPcm(pcm, from);
    });
    transfers_.SetOnMicOff([this](const std::string& id, const std::string& from) {
        mic_.OnMicOff(id, from);
    });

    if (source_) {
        PeerContext ctx;
        ctx.identity = &identity_;
        ctx.selfId = &selfId_;
        ctx.deviceName = &deviceName_;
        ctx.platform = HostPlatform();
        ctx.link = this;
        source_->SetUiPost(uiPost_);
        source_->Start(&registry_, ctx);
    }
    started_ = true;
}

void LoppeRelayService::Stop()
{
    if (!started_) return;

    if (clipboard_) {
        clipboard_->Stop();
        clipboard_.reset();
    }
    if (source_) source_->Stop();
    // 传输层要先停：它的工作线程还拿着会话，会话一断它们会去访问已释放的连接
    transfers_.AttachLink(nullptr);
    if (link_) {
        link_->Stop();
        link_.reset();
    }
    started_ = false;
}

int LoppeRelayService::ListenPort() const
{
    return link_ ? link_->port() : 0;
}

void LoppeRelayService::RefreshDiscovery()
{
    if (source_) source_->Refresh();
}

void LoppeRelayService::Offer(const link::PeerCard& card, const std::string& host, int port)
{
    if (link_) link_->WantPeer(card, host, port);
}

std::vector<link::PeerCard> LoppeRelayService::verifiedPeers() const
{
    return link_ ? link_->Sessions() : std::vector<link::PeerCard>();
}

void LoppeRelayService::SetOnPeerVerified(VerifiedHandler handler)
{
    onVerified_ = handler;
    InstallLinkCallbacks();   // 别直接 SetOnVerified：那会把"顺手通知发现层"那半截覆盖掉
}

void LoppeRelayService::InstallLinkCallbacks()
{
    if (!link_) return;

    // 握手成功 = 确实能投递。先告诉发现层（它可能刚因为"会话断"把卡片置灰了），
    // 再把名片交给界面（界面自己负责转 UI 线程——回调在连接层工作线程上）。
    link_->SetOnVerified([this](const link::PeerCard& card) {
        ReportReachability(card.id, true);
        if (onVerified_) onVerified_(card);
    });

    // 会话真的断了：对端关闭 / 保活判死 / 写失败。心跳要等到 120s 过期才发现，
    // 而设备关机这件事 TCP 比心跳先知道——这里就是"立刻置灰"。
    link_->SetOnSessionLost([this](const std::string& peerId) {
        ReportReachability(peerId, false);
    });
}

void LoppeRelayService::ReportReachability(const std::string& peerId, bool reachable)
{
    if (peerId.empty()) return;

    // 首选路径：发现层自己维护 peers（还有 ip、lastSeenMs），改它才不会在
    // 下一次快照发布时被"在线"覆盖回去。
    if (source_) {
        source_->OnSessionState(peerId, reachable);
        return;
    }

    // 没有发现层：直接动注册表。registry 没有锁，所以必须回到 UI 线程再改；
    // 连 uiPost 都没有的场合只可能是无头自检，就地改即可。
    if (uiPost_) {
        uiPost_([this, peerId, reachable] { registry_.SetOnline(peerId, reachable); });
    } else {
        registry_.SetOnline(peerId, reachable);
    }
}

void LoppeRelayService::SetOnRequest(RequestHandler handler)
{
    onRequest_ = handler;
    transfers_.SetOnRequest(handler);
}

bool LoppeRelayService::AnswerRequest(const std::string& peerId, const std::string& jobId,
                                 bool ok, const std::string& reason)
{
    return transfers_.AnswerRequest(peerId, jobId, ok, reason);
}

void LoppeRelayService::PublishSelf()
{
    Device self(selfId_, deviceName_, HostPlatform(), true);
    self.MarkSelf();
    registry_.Upsert(self);
}

}  // namespace lopperelay
