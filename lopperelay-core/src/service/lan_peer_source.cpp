#include "service/lan_peer_source.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#if defined(__ANDROID__)
#  include <android/log.h>
#endif

#include "net/interface_info.h"
#include "net/lan_socket.h"
#include "util/random.h"
#include "util/text.h"

namespace lopperelay {
namespace {

using net::FormatIpv4;
using net::LanSocket;
using net::LocalInterface;
using util::NowMs;

constexpr const char kMagicAnnounce[] = "RLY1\t";
constexpr const char kMagicQuery[]    = "RLYQ\t";
constexpr const char kMagicReply[]    = "RLYR\t";
constexpr std::size_t kMagicLen       = sizeof(kMagicAnnounce) - 1;

// 调试开关：设了 LOPPERELAY_DISCO_LOG=1 就把发现层的关键动作打到 stderr。
// 默认关——core 不依赖引擎日志，也不该在正常运行时刷屏；排查"为什么看不见"时再开。
//
// 安卓上没有环境变量可设（用户也不会为了排查去 adb），而且 native 的 stderr
// 在 APK 里一般直接被丢掉。所以安卓上默认开，改走 logcat：
//   adb logcat -s LoppeDisco
// 输出量很小（发现 / 置灰 / 遗忘各一行，外加每分钟一条统计）——这几行是
// "为什么对方看不见我"的唯一现场证据，比什么都看不见强。
bool Verbose()
{
#if defined(__ANDROID__)
    return true;
#else
    static const bool on = [] {
        const char* value = std::getenv("LOPPERELAY_DISCO_LOG");
        return value != nullptr && value[0] != '\0' && value[0] != '0';
    }();
    return on;
#endif
}

void Log(const std::string& line)
{
    if (!Verbose()) return;
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "LoppeDisco", "%s", line.c_str());
#else
    std::fprintf(stderr, "[disco] %s\n", line.c_str());
    std::fflush(stderr);
#endif
}

// 只影响节奏，不改协议。没有这两个口子，"置灰 → 抹掉"这条链一次要等 5 分钟才能验完。
void ApplyTimingOverrides(LanConfig* config)
{
    const auto read = [](const char* key, int fallback) {
        const char* value = std::getenv(key);
        if (value == nullptr || value[0] == '\0') return fallback;
        const int parsed = std::atoi(value);
        return parsed > 0 ? parsed : fallback;
    };
    config->expireMs = read("LOPPERELAY_DISCO_EXPIRE_MS", config->expireMs);
    config->forgetMs = read("LOPPERELAY_DISCO_FORGET_MS", config->forgetMs);
}

std::string IpToString(const sockaddr_in& addr)
{
    return FormatIpv4(addr.sin_addr.s_addr);
}

// 枚举不出网卡时的兜底：向一个公网地址"连"一下（UDP connect 不发包，只让内核
// 按路由表选出口），getsockname 拿本机出口 IP，再按 /24 当作一块网卡。
//
// 为什么需要：安卓上 EnumerateInterfaces 可能整段返回空 —— SELinux 拦 ioctl、
// 网络刚切过来时只有 IPv6 地址、某些 ROM 的 getifaddrs 不给 IPv4，都可能。
// 空 = 不加组播组、也不扫任何网段，手机就永远只能"被发现"：桌面看得见它，
// 它一直看不见桌面。猜 /24 是家用网段的常态；猜错也只是扫错网段，
// 不会比"完全不扫"更差。
std::vector<LocalInterface> FallbackInterfaces()
{
    std::vector<LocalInterface> out;
    if (!net::NetInit()) return out;

    const net::SocketHandle fd = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd == net::kInvalidSocket) return out;

    sockaddr_in probe;
    std::memset(&probe, 0, sizeof(probe));
    probe.sin_family      = AF_INET;
    probe.sin_port        = htons(53);
    probe.sin_addr.s_addr = ::inet_addr("223.5.5.5");

    if (::connect(fd, reinterpret_cast<const sockaddr*>(&probe), sizeof(probe)) == 0) {
        sockaddr_in local;
        std::memset(&local, 0, sizeof(local));
#if defined(_WIN32)
        int localLen = sizeof(local);
#else
        socklen_t localLen = sizeof(local);
#endif
        if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &localLen) == 0 &&
            local.sin_addr.s_addr != 0 &&
            local.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) {
            LocalInterface item;
            item.name      = "(default)";
            item.addr      = local.sin_addr.s_addr;
            item.mask      = htonl(0xffffff00u);
            item.broadcast = item.addr | ~item.mask;
            out.push_back(item);
        }
    }
    net::CloseSocket(fd);
    return out;
}

// 心跳抖动：±jitterPct%，避免多台设备同拍起跳（同拍会让"一起掉线"变成集体现象）
int JitteredGap(const LanConfig& config, long long nowMs)
{
    const int spread = config.announceMs * config.jitterPct / 100;
    if (spread <= 0) return config.announceMs;
    const long long span = static_cast<long long>(spread) * 2 + 1;
    const int offset = static_cast<int>((nowMs / 1000) % span) - spread;
    return config.announceMs + offset;
}

// 回包的闸门：同一个来源在窗口内只回一次。
// 有人在整段扫我们时，这是"别把自己变成回包炸弹"的唯一防线。
class ReplyLimit {
public:
    bool Allow(std::uint32_t addr, long long nowMs, int windowMs)
    {
        if (last_.size() > 128) {
            for (auto it = last_.begin(); it != last_.end();) {
                if (nowMs - it->second > 30000) {
                    it = last_.erase(it);
                } else {
                    ++it;
                }
            }
        }
        const auto found = last_.find(addr);
        if (found != last_.end() && nowMs - found->second < windowMs) return false;
        last_[addr] = nowMs;
        return true;
    }

private:
    std::map<std::uint32_t, long long> last_;
};

}  // namespace

std::string EncodePacket(PacketKind kind, const std::string& tag, const std::string& id,
                         Platform platform, int tcpPort, const std::string& name)
{
    if (kind == PacketKind::Query) {
        // 询问只带"我是谁"：回应里才有名片，询问方不需要重复自己的名片
        std::string pkt = kMagicQuery;
        pkt += tag;
        pkt += '\t';
        pkt += id;
        return pkt;
    }

    std::string pkt = kind == PacketKind::Reply ? kMagicReply : kMagicAnnounce;
    pkt += tag;
    pkt += '\t';
    pkt += id;
    pkt += '\t';
    pkt += std::to_string(static_cast<int>(platform));
    pkt += '\t';
    pkt += std::to_string(tcpPort);
    pkt += '\t';
    pkt += util::SanitizeField(name, 48);
    return pkt;
}

std::string EncodeAnnounce(const std::string& tag, const std::string& id,
                           Platform platform, int tcpPort, const std::string& name)
{
    return EncodePacket(PacketKind::Announce, tag, id, platform, tcpPort, name);
}

bool DecodePacket(const std::string& packet, AnnouncePacket* out)
{
    AnnouncePacket parsed;
    if (packet.compare(0, kMagicLen, kMagicAnnounce) == 0) {
        parsed.kind = PacketKind::Announce;
    } else if (packet.compare(0, kMagicLen, kMagicReply) == 0) {
        parsed.kind = PacketKind::Reply;
    } else if (packet.compare(0, kMagicLen, kMagicQuery) == 0) {
        parsed.kind = PacketKind::Query;
    } else {
        return false;   // 不认识的包（含老版本）：当没收到
    }
    std::size_t start = kMagicLen;

    auto take = [&packet, &start](std::string* field) {
        const std::size_t tab = packet.find('\t', start);
        if (tab == std::string::npos) return false;
        *field = packet.substr(start, tab - start);
        start = tab + 1;
        return true;
    };

    std::string tag;
    std::string id;
    if (!take(&tag)) return false;

    if (parsed.kind == PacketKind::Query) {
        if (start >= packet.size()) return false;
        id = packet.substr(start);
        if (id.empty() || id.find('\t') != std::string::npos) return false;
    } else {
        std::string platform;
        std::string port;
        if (!take(&id) || !take(&platform) || !take(&port)) return false;
        if (start >= packet.size()) return false;   // 名字不能为空
        parsed.platform = static_cast<Platform>(std::atoi(platform.c_str()));
        parsed.tcpPort  = std::atoi(port.c_str());
        parsed.name     = packet.substr(start);
    }

    parsed.tag = tag;
    parsed.id  = id;
    if (out != nullptr) *out = std::move(parsed);
    return true;
}

bool DecodeAnnounce(const std::string& packet, std::string* tag, std::string* id,
                    Platform* platform, int* tcpPort, std::string* name)
{
    AnnouncePacket parsed;
    if (!DecodePacket(packet, &parsed)) return false;
    if (parsed.kind != PacketKind::Announce) return false;
    if (tag) *tag = parsed.tag;
    if (id) *id = parsed.id;
    if (platform) *platform = parsed.platform;
    if (tcpPort) *tcpPort = parsed.tcpPort;
    if (name) *name = parsed.name;
    return true;
}

struct LanPeerSource::Shared {
    std::mutex     mu;
    DeviceRegistry* registry = nullptr;
    std::map<std::string, Peer> peers;
    // 本轮要顺手从 registry 里抹掉的 id（发现线程收集，UI 线程执行）
    std::vector<std::string> forgotten;
    std::string    myTag;
    std::string    myId;
    std::string    myName;
    Platform       myPlatform = Platform::Unknown;
    int            myTcpPort = 0;
    link::IPeerLinkSink* link = nullptr;
    std::uint64_t  version = 0;
    std::uint64_t  appliedVersion = 0;
    std::atomic<bool> running{false};
    std::atomic<bool> probeRequest{false};
    UiPost         uiPost;
};

namespace {

// 只在 UI 线程执行：把快照落到 registry（registry 自己会通知界面）
// 锁里只做拷贝，Upsert 在外面做——它会一路调到界面重建，不能占着锁。
void ApplySnapshot(const std::shared_ptr<LanPeerSource::Shared>& sh)
{
    std::vector<Device> pending;
    std::vector<std::string> gone;
    DeviceRegistry* registry = nullptr;
    {
        std::lock_guard<std::mutex> lock(sh->mu);
        if (sh->registry == nullptr) return;
        if (sh->version == sh->appliedVersion && sh->forgotten.empty()) return;
        registry = sh->registry;
        pending.reserve(sh->peers.size());
        for (const auto& kv : sh->peers) {
            const auto& p = kv.second;
            Device device(kv.first, p.name, p.platform, p.online);
            device.SetIp(p.ip);
            pending.push_back(std::move(device));
        }
        gone.swap(sh->forgotten);
        sh->appliedVersion = sh->version;
    }

    for (const Device& device : pending) registry->Upsert(device);
    // 抹掉要放在 Upsert 之后：先补新的，再删旧的，中间不会有"整条空"的瞬间
    for (const std::string& id : gone) registry->Remove(id);
}

}  // namespace

LanPeerSource::LanPeerSource(LanConfig config)
    : config_(std::move(config))
    , shared_(std::make_shared<Shared>())
{
    ApplyTimingOverrides(&config_);
}

LanPeerSource::~LanPeerSource()
{
    Stop();
}

void LanPeerSource::SetUiPost(UiPost post)
{
    std::lock_guard<std::mutex> lock(shared_->mu);
    shared_->uiPost = std::move(post);
}

void LanPeerSource::Refresh()
{
    shared_->probeRequest = true;
}

// 会话状态 → 在线标记。这里的"在线"就是设备卡片上的那颗点，所以两个方向都要接：
//   reachable=false：TCP 断了（对端关闭 / 保活判死），立刻置灰，不等 120s 过期
//   reachable=true ：刚握手成功，说明刚才那条"断"已经恢复，别让它灰着等下一次心跳
// 只改快照，然后走和发现线程完全相同的发布路径（ApplySnapshot → registry → 界面）。
void LanPeerSource::OnSessionState(const std::string& peerId, bool reachable)
{
    if (peerId.empty()) return;
    const std::shared_ptr<Shared> sh = shared_;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(sh->mu);
        auto it = sh->peers.find(peerId);
        // 还没收到过它的名片：没有可改的条目。置灰无从下手（它本来就不在列表里），
        // 恢复也不用急——下一次广播/探测回应会把它带回来。
        if (it == sh->peers.end()) return;
        Peer& peer = it->second;
        if (peer.online == reachable) return;
        peer.online = reachable;
        if (reachable) peer.lastSeenMs = util::NowMs();   // 刚确认过活着，别让过期判定又把它掐掉
        ++sh->version;
        changed = true;
        if (Verbose()) {
            Log(std::string(reachable ? "会话建立 " : "会话断开 ") + peer.name + " " + peer.ip);
        }
    }
    if (!changed) return;

    UiPost post;
    {
        std::lock_guard<std::mutex> lock(sh->mu);
        post = sh->uiPost;
    }
    if (post) {
        post([sh] { ApplySnapshot(sh); });
    } else {
        ApplySnapshot(sh);   // 无头自检：没有界面监听者，就地改
    }
}

bool LanPeerSource::FeedPacket(const std::string& packet, const std::string& myTag,
                               const std::string& myId)
{
    AnnouncePacket parsed;
    if (!DecodePacket(packet, &parsed)) return false;
    if (parsed.kind == PacketKind::Query) return false;   // 询问不产生设备

    // tag 不一致 = 不是同一个身份 = 当没收到。这一行就是"密码不同互相看不见"。
    if (parsed.tag != myTag) return false;
    if (parsed.id == myId) return false;  // 自己的广播

    std::lock_guard<std::mutex> lock(shared_->mu);
    Peer& p = shared_->peers[parsed.id];
    p.name = parsed.name;
    p.platform = parsed.platform;
    p.lastSeenMs = NowMs();
    p.online = true;
    ++shared_->version;
    return true;
}

void LanPeerSource::Start(DeviceRegistry* registry, const PeerContext& ctx)
{
    if (shared_->running) return;
    if (registry == nullptr || ctx.identity == nullptr || !ctx.identity->valid()) return;

    {
        std::lock_guard<std::mutex> lock(shared_->mu);
        shared_->registry = registry;
        shared_->myTag = ctx.identity->tag();
        shared_->myId = ctx.selfId ? *ctx.selfId : std::string();
        shared_->myName = ctx.deviceName ? *ctx.deviceName : std::string();
        shared_->myPlatform = ctx.platform;
        shared_->link = ctx.link;
        shared_->myTcpPort = ctx.link ? ctx.link->ListenPort() : 0;
        shared_->peers.clear();
        shared_->forgotten.clear();
        shared_->version = 0;
        shared_->appliedVersion = 0;
    }
    shared_->probeRequest = false;
    shared_->running = true;

    std::shared_ptr<Shared> sh = shared_;
    thread_ = std::thread([this, sh] { Run(sh); });
}

void LanPeerSource::Stop()
{
    if (!shared_->running.exchange(false)) return;
    if (thread_.joinable()) thread_.join();

    std::lock_guard<std::mutex> lock(shared_->mu);
    shared_->registry = nullptr;   // 之后到达的 post 任务会自己变成空操作
    shared_->peers.clear();
    shared_->forgotten.clear();
}

void LanPeerSource::Run(std::shared_ptr<Shared> sh)
{
    LanSocket sock;
    std::vector<LocalInterface> ifaces;
    ProbeSchedule schedule;
    schedule.Configure(config_.probe);

    const std::uint32_t groupAddr = ::inet_addr(config_.group.c_str());

    // 打开（或重开）socket：按**每块网卡**各加一次组。路由器换了、WiFi 重连、
    // DHCP 换 IP、虚拟机网络模式变了之后，启动时钉死的那块网卡就过期了——
    // 而且不重开就永远好不了，所以打开逻辑收进这里，循环里随时可以重来。
    auto OpenSocket = [&]() -> bool {
        if (!sock.Open(config_.port)) {
            Log("socket 打不开，端口 " + std::to_string(config_.port));
            return false;
        }
        bool ok = true;
        for (const LocalInterface& item : ifaces) {
            if (!sock.Join(item, groupAddr)) {
                ok = false;
                Log("加组失败：" + item.name + " " + FormatIpv4(item.addr));
            }
        }
        return ok;
    };

    // 网卡快照对一次：变了就重开 socket、重扫网段。返回 true = 变了。
    auto RefreshInterfaces = [&]() -> bool {
        std::vector<LocalInterface> latest = net::EnumerateInterfaces();
        if (latest.empty()) latest = FallbackInterfaces();   // 枚举为空：按出口地址推 /24
        if (latest == ifaces) return false;
        ifaces = std::move(latest);
        schedule.SetInterfaces(ifaces, config_.port);

        if (Verbose()) {
            std::string text = "网卡 ";
            for (const LocalInterface& item : ifaces) {
                text += item.name + "=" + FormatIpv4(item.addr) + " ";
            }
            text += "| 待扫 " + std::to_string(schedule.sweepTotal()) + " 个地址";
            Log(text);
        }
        return true;
    };

    // 目标网卡：枚举不出来时退回"任意网卡"（0），至少还能发出去
    std::vector<LocalInterface> sendTargets;
    auto CollectTargets = [&]() {
        sendTargets = ifaces;
        if (sendTargets.empty()) {
            LocalInterface any;
            sendTargets.push_back(any);
        }
    };

    RefreshInterfaces();
    if (!OpenSocket()) Log("发现层没就绪，继续重试");

    long long lastIfaceCheck = 0;
    long long lastAnnounce = 0;
    long long lastExpire = 0;
    long long lastReport = NowMs();
    int sendFails = 0;
    bool dirty = false;
    ReplyLimit replies;
    char buf[512];

    // 本机名片（组播点名和单播回应共用一份）
    auto BuildSelf = [sh](PacketKind kind) {
        std::lock_guard<std::mutex> lock(sh->mu);
        return EncodePacket(kind, sh->myTag, sh->myId, sh->myPlatform, sh->myTcpPort,
                            sh->myName);
    };

    long long sentAnnounce = 0;
    long long sentProbe = 0;
    long long sentReply = 0;
    long long recvAnnounce = 0;
    long long recvQuery = 0;

    while (sh->running) {
        const long long now = NowMs();

        // 0. 自愈：网卡地址会变（WiFi 重连 / DHCP 换 IP / 虚拟机换网络模式）。
        //    每 5 秒对一次快照：变了、或者 socket 没就绪，就重开 + 重扫。
        if (now - lastIfaceCheck >= 5000) {
            lastIfaceCheck = now;
            const bool changed = RefreshInterfaces();
            if (changed || !sock.valid()) {
                OpenSocket();
                lastAnnounce = 0;   // 重开完立刻播一轮，别等上个周期
                schedule.Rescan();
            }
        }

        // 1. 手动刷新（界面上的"搜索"）：立刻重播自己 + 重扫全部网段
        if (sh->probeRequest.exchange(false)) {
            schedule.Rescan();
            lastAnnounce = 0;
            Log("手动刷新：重播 + 重扫");
        }

        // 2. 定时播自己：每块网卡各发一份（只从默认路由发会漏掉别的网段）
        if (sock.valid() && now - lastAnnounce >= JitteredGap(config_, now)) {
            const std::string packet = BuildSelf(PacketKind::Announce);
            if (packet.size() > kMagicLen) {
                CollectTargets();
                bool any = false;
                for (const LocalInterface& item : sendTargets) {
                    if (sock.SendGroup(packet, item, groupAddr, config_.port)) any = true;
                }
                if (any) {
                    sendFails = 0;
                    ++sentAnnounce;
                } else if (++sendFails >= 3) {
                    // 连续发不出去（IP 刚换、还没就绪）：别等了，马上重开
                    sendFails = 0;
                    OpenSocket();
                    lastAnnounce = 0;
                }
            }
            lastAnnounce = now;
        }

        // 3. 单播探测：组播到不了的地方（跨网段、虚拟机 NAT、多网卡）靠它点名。
        //    每拍最多一批，Due() 自己按退避排出下一次。
        if (sock.valid() && config_.enableProbe) {
            std::vector<ProbeTarget> due;
            due.reserve(static_cast<std::size_t>(config_.probe.sweepBatch) + 8);
            schedule.Due(now, config_.probe.sweepBatch + 8, &due);
            for (const ProbeTarget& target : due) {
                const std::string packet = BuildSelf(PacketKind::Query);
                if (sock.SendTo(packet, target.addr, target.port)) ++sentProbe;
            }
        }

        // 4. 收包（最多阻塞 200ms）
        if (sock.valid()) {
            sockaddr_in from;
            const int n = sock.Recv(buf, sizeof(buf) - 1, &from);
            if (n > 0) {
                buf[n] = '\0';
                const std::string packet(buf, static_cast<std::size_t>(n));

                AnnouncePacket parsed;
                if (DecodePacket(packet, &parsed)) {
                    const std::uint32_t fromAddr = from.sin_addr.s_addr;
                    const int fromPort = static_cast<int>(ntohs(from.sin_port));

                    // tag 不一致 = 不是同一个身份 = 当没收到（密码即身份）
                    const bool sameIdentity = parsed.tag == sh->myTag;
                    const bool fromSelf = parsed.id == sh->myId;

                    if (!sameIdentity) {
                        // 静默：不回包、不记录、不显示
                    } else if (parsed.kind == PacketKind::Query) {
                        // 询问：回一张自己的名片。不回的话对方永远不知道我在。
                        Log("收到询问 " + IpToString(from));
                        if (replies.Allow(fromAddr, now, 1000)) {
                            const std::string reply = BuildSelf(PacketKind::Reply);
                            if (sock.SendTo(reply, fromAddr, fromPort)) {
                                ++sentReply;
                                Log("回应询问 → " + IpToString(from) + ":" +
                                    std::to_string(fromPort));
                            }
                        }
                        ++recvQuery;
                    } else if (!fromSelf && !parsed.id.empty()) {
                        ++recvAnnounce;

                        link::IPeerLinkSink* sink = nullptr;
                        const std::string ip = IpToString(from);
                        {
                            std::lock_guard<std::mutex> lock(sh->mu);
                            Peer& peer = sh->peers[parsed.id];
                            const bool changed = (peer.name != parsed.name) ||
                                                 (peer.platform != parsed.platform) ||
                                                 (peer.ip != ip) || !peer.online;
                            peer.name = parsed.name;
                            peer.ip = ip;
                            peer.platform = parsed.platform;
                            peer.lastSeenMs = now;
                            peer.online = true;
                            if (changed) {
                                ++sh->version;
                                dirty = true;
                            }
                            sink = sh->link;
                            if (changed && Verbose()) {
                                Log("发现 " + parsed.name + " " + ip + " port=" +
                                    std::to_string(parsed.tcpPort));
                            }
                        }

                        // 收到组播点名就单播回一张名片 —— 这是"对方看见我"的**唯一**
                        // 快速通道：它自己那一侧的组播可能根本收不到（手机 WiFi 侧的
                        // IGMP snooping 把下行组播丢了、或它压根没加组），那样它只能
                        // 等我下一轮心跳（40 秒）或自己的网段扫描。回一张名片它立刻就有我。
                        //
                        // 不要加"只对新设备回"这类条件：那要判断"它原来是不是绿的"，
                        // 而 map 里刚插进去的条目默认状态很容易判错（曾经因为默认
                        // online=true，第一次收到新设备就判定"它本来在线"而不回包，
                        // 现象是"桌面能看见手机、手机一直看不见桌面"）。
                        // 防回包风暴交给 ReplyLimit：同一个来源 5 秒最多回一次。
                        if (parsed.kind == PacketKind::Announce &&
                            replies.Allow(fromAddr, now, 5000)) {
                            const std::string reply = BuildSelf(PacketKind::Reply);
                            if (sock.SendTo(reply, fromAddr, fromPort)) {
                                ++sentReply;
                                Log("回应点名 → " + IpToString(from) + ":" +
                                    std::to_string(fromPort));
                            }
                        }

                        // 建档/续命：以后组播要是哑了，点名也能把它叫出来
                        schedule.Touch(fromAddr, parsed.tcpPort > 0 ? parsed.tcpPort
                                                                    : config_.port);

                        // 建连是另一层的事：这里只递交名片和地址（别占着发现层的锁）
                        if (sink != nullptr && parsed.tcpPort > 0) {
                            link::PeerCard card;
                            card.tag = parsed.tag;
                            card.id = parsed.id;
                            card.name = parsed.name;
                            card.platform = parsed.platform;
                            sink->Offer(card, ip, parsed.tcpPort);
                        }
                    }
                }
            }
        }

        // 5. 超时判离线（一秒查一次就够）；离线够久再抹掉
        if (now - lastExpire >= 1000) {
            lastExpire = now;
            std::lock_guard<std::mutex> lock(sh->mu);
            for (auto it = sh->peers.begin(); it != sh->peers.end();) {
                Peer& p = it->second;
                if (p.online && now - p.lastSeenMs > config_.expireMs) {
                    p.online = false;
                    ++sh->version;
                    dirty = true;
                    if (Verbose()) Log("置灰 " + p.name + "（超过 " +
                                       std::to_string(config_.expireMs) + "ms 没动静）");
                }
                // 抹掉而不是一直留着：身份会死（重装 / 换配置 / 临时拷一份跑一次），
                // 只置灰的话设备条会越攒越多，还全是同一个 IP、同样的名字前缀。
                if (!p.online && now - p.lastSeenMs > config_.forgetMs) {
                    if (Verbose()) {
                        Log("遗忘 " + p.name + " " + p.ip + "（离线超过 " +
                            std::to_string(config_.forgetMs) + "ms）");
                    }
                    sh->forgotten.push_back(it->first);
                    ++sh->version;
                    dirty = true;
                    it = sh->peers.erase(it);
                    continue;
                }
                ++it;
            }
        }

        // 6. 有变化 → 送回 UI 线程改列表
        if (dirty) {
            dirty = false;
            UiPost post;
            {
                std::lock_guard<std::mutex> lock(sh->mu);
                post = sh->uiPost;
            }
            if (post) {
                post([sh] { ApplySnapshot(sh); });
            } else {
                ApplySnapshot(sh);  // 无头自检：没有界面监听者，就地改
            }
        }

        // 7. 一分钟一条统计（只在开了 LOPPERELAY_DISCO_LOG 时）
        if (Verbose() && now - lastReport >= 60000) {
            lastReport = now;
            Log("播 " + std::to_string(sentAnnounce) + " 问 " + std::to_string(sentProbe) +
                " 回 " + std::to_string(sentReply) + " 收 " + std::to_string(recvAnnounce) +
                "/" + std::to_string(recvQuery) + " 对端 " +
                std::to_string(schedule.peerCount()));
            sentAnnounce = sentProbe = sentReply = recvAnnounce = recvQuery = 0;
        }
    }

    sock.Close();
}

}  // namespace lopperelay
