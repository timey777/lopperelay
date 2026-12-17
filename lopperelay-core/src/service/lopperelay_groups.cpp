#include "service/lopperelay_groups.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <utility>

#include "crypto/sha256.h"
#include "identity/identity.h"
#include "service/lan_peer_source.h"
#include "service/local_peer_source.h"
#include "util/device_name.h"
#include "util/device_uid.h"
#include "util/path.h"
#include "util/random.h"

namespace fs = std::filesystem;

namespace lopperelay {

struct LoppeRelayGroups::Entry {
    std::unique_ptr<LoppeRelayService> service;
    GroupInfo                      info;
    int                            deviceListener = 0;
};

namespace {

// 组名落到目录名：剔掉路径分隔符和控制字符，空了就用 id。
std::string SafeDirName(const std::string& name, const std::string& fallback)
{
    std::string out;
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20) continue;
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') continue;
        out.push_back(c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out.empty() ? fallback : out;
}

std::string JoinDir(const std::string& base, const std::string& leaf)
{
    if (base.empty()) return leaf;
    const fs::path p = util::PathFromUtf8(base) / util::PathFromUtf8(leaf);
    return util::PathToUtf8(p);
}

// 组配置文件行格式：<key>=<hex 值>。名字/目录都是用户输入，统一 hex 编码，
// 不用考虑转义；密钥本来就是 hex。文件里没有任何明文密码。
constexpr const char* kGroupCfgName = "groups.cfg";

// 默认共享组的密码：首次启动（无配置）自动加这个组。
constexpr const char* kDefaultPassword = "lopperelay-demo-2026";

// 本机 uid 与昵称的落盘位置（收件根目录下，与 groups.cfg 并排）。
constexpr const char* kDeviceCfgName = "device.cfg";

std::string HexText(const std::string& utf8)
{
    return crypto::ToHex(reinterpret_cast<const std::uint8_t*>(utf8.data()),
                         utf8.size());
}

bool DehexText(const std::string& hex, std::string* utf8)
{
    std::vector<std::uint8_t> bytes(hex.size() / 2);
    if (!crypto::FromHex(hex, bytes.data(), bytes.size())) return false;
    utf8->assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return true;
}

// 配置以前和收件目录同层（桌面 Downloads/LoppeRelay、安卓 files/LoppeRelay）。现在它有自己的目录：
// 旧位置有、新位置没有的搬一次 —— 改路径不能让用户丢身份和组。
// 搬不动不要紧：旧位置那份还在，下次启动还会再试。
void MigrateConfig(const std::string& configRoot, const std::string& baseInbox)
{
    if (configRoot.empty() || baseInbox.empty() || configRoot == baseInbox) return;
    std::error_code ec;
    for (const char* name : {kDeviceCfgName, kGroupCfgName}) {
        const fs::path from = util::PathFromUtf8(baseInbox) / name;
        const fs::path to   = util::PathFromUtf8(configRoot) / name;
        if (!fs::exists(from, ec) || fs::exists(to, ec)) continue;
        fs::copy_file(from, to, ec);
        if (ec) continue;
        fs::remove(from, ec);
    }
}

}  // namespace

LoppeRelayGroups::LoppeRelayGroups() = default;

LoppeRelayGroups::~LoppeRelayGroups()
{
    StopAll();
}

bool LoppeRelayGroups::InitDefault(const std::string& deviceName, const std::string& baseInbox,
                              std::string* error, bool demo, const std::string& configDir)
{
    const std::string configRoot = configDir.empty() ? baseInbox : configDir;
    baseInbox_ = baseInbox;   // LoadGroups 恢复组时要用它：配置目录不再是收件目录
    std::error_code ec;
    if (!configRoot.empty()) fs::create_directories(util::PathFromUtf8(configRoot), ec);
    MigrateConfig(configRoot, baseInbox);

    // 设备 uid（MAC 派生或随机，首次落盘）与昵称（上次用的名字）
    deviceStorePath_ = JoinDir(configRoot, kDeviceCfgName);
    deviceUid_ = util::LoadOrCreateDeviceUid(deviceStorePath_);
    deviceName_ = util::LoadDeviceName(deviceStorePath_);
    if (deviceName_.empty()) {
        deviceName_ = deviceName.empty() ? util::RandomDeviceName() : deviceName;
        util::StoreDeviceName(deviceStorePath_, deviceName_);
    }
    configPath_ = JoinDir(configRoot, kGroupCfgName);

    std::ifstream probe(configPath_, std::ios::binary);
    const bool hasConfig = probe.good();

    if (hasConfig) {
        // 有配置：完全按配置恢复（用户退出的组不复活，包括共享组）
        LoadGroups(demo);
    } else {
        // 首次启动：默认加共享组
        Identity ident = Identity::FromPassword(kDefaultPassword);
        const std::string tag = ident.tag();
        std::array<std::uint8_t, 32> key = ident.authKey();
        ident.Clear();

        std::string err;
        if (!StartGroup(tag, "共享", key.data(), baseInbox, demo, true, false, &err)) {
            crypto::Wipe(key.data(), key.size());
            if (error) *error = err;
            return false;
        }
        crypto::Wipe(key.data(), key.size());
        SaveConfig();
    }

    if (started_) StartAll();
    if (error) error->clear();
    return true;
}

// 加组的共同路径：AddGroup（密码现派生）和配置恢复（密钥已存）都走这里。
// shared 决定组语义：共享组 = 发文件需确认 + 剪贴板同步默认关；
// 普通组（自建组） = 全免确认 + 剪贴板同步默认开。
bool LoppeRelayGroups::StartGroup(const std::string& tag, const std::string& name,
                             const std::uint8_t* authKey, const std::string& baseInbox,
                             bool demo, bool shared, bool clipboard, std::string* error)
{
    auto entry = std::make_unique<Entry>();
    entry->info.id = tag;
    entry->info.name = name;
    entry->info.fingerprint = tag.substr(0, 4);
    entry->info.shared = shared;
    entry->info.requireConfirm = shared;
    entry->info.clipboardEnabled = clipboard;
    entry->info.deviceName = deviceName_;
    entry->info.inboxDir = JoinDir(baseInbox, SafeDirName(name, tag));

    entry->service = std::make_unique<LoppeRelayService>();
    LoppeRelayService& svc = *entry->service;
    if (demo) svc.SetPeerSource(std::make_unique<LocalPeerSource>());
    else      svc.SetPeerSource(std::make_unique<LanPeerSource>());
    svc.SetInboxDir(entry->info.inboxDir);
    svc.SetDeviceName(deviceName_);
    svc.SetDeviceUid(deviceUid_);
    svc.SetGroupIdentity(tag, name);
    svc.SetRequireConfirm(shared);
    svc.SetClipboardEnabled(clipboard);
    svc.SetUiPost(uiPost_);

    std::array<std::uint8_t, 32> key{};
    std::copy(authKey, authKey + key.size(), key.begin());
    Identity ident = Identity::FromParts(tag, key);
    crypto::Wipe(key.data(), key.size());
    if (!ident.valid()) {
        if (error) *error = "身份创建失败";
        return false;
    }

    std::string err;
    if (!svc.SignInWithIdentity(deviceName_, std::move(ident), &err)) {
        if (error) *error = err;
        return false;
    }
    WireGroup(svc, tag);

    groups_.push_back(std::move(entry));
    return true;
}

bool LoppeRelayGroups::AddGroup(const std::string& name, const std::string& password,
                           const std::string& baseInbox, std::string* error)
{
    std::string reason;
    if (!Identity::CheckPassword(password, &reason)) {
        if (error) *error = reason;
        return false;
    }
    // 数量上限：所有组一起数（含共享组）
    if (groups_.size() >= kMaxGroups) {
        if (error) *error = "最多 " + std::to_string(kMaxGroups) + " 个组";
        return false;
    }

    Identity ident = Identity::FromPassword(password);
    if (!ident.valid()) {
        if (error) *error = "身份创建失败";
        return false;
    }
    const std::string tag = ident.tag();

    // 内置共享密码 → 加回来的是共享组（退出后可以用这个密码重新加入）
    Identity defaultIdent = Identity::FromPassword(kDefaultPassword);
    const bool shared = (defaultIdent.tag() == tag);
    defaultIdent.Clear();

    std::array<std::uint8_t, 32> key = ident.authKey();
    ident.Clear();

    // 同一密码已在组里：不重复添加
    for (const auto& g : groups_) {
        if (g->info.id == tag) {
            if (error) *error = "这个密码对应的组已经存在";
            return false;
        }
    }

    const std::string lowerName = name.empty() ? (shared ? "共享" : tag.substr(0, 4)) : name;
    // 共享组默认不同步剪贴板；自建组默认同步（界面上可改，改完落盘）
    if (!StartGroup(tag, lowerName, key.data(), baseInbox, false, shared, !shared, error)) {
        crypto::Wipe(key.data(), key.size());
        return false;
    }
    crypto::Wipe(key.data(), key.size());

    SaveConfig();
    if (started_) StartAll();
    NotifyGroupList();
    if (error) error->clear();
    return true;
}

bool LoppeRelayGroups::RemoveGroup(const std::string& groupId)
{
    for (auto it = groups_.begin(); it != groups_.end(); ++it) {
        if ((*it)->info.id != groupId) continue;
        groups_.erase(it);
        SaveConfig();
        NotifyGroupList();
        return true;
    }
    return false;
}

// 组配置：每组 id / name / key 三行，共享组多一行 shared=1。key 是 PBKDF2
// 派生密钥——拿到它可以加入这个组，但反推不出密码；「不可逆保存」落在这。
void LoppeRelayGroups::SaveConfig()
{
    if (configPath_.empty()) return;
    std::ostringstream out;
    out << "ver=2\n";                      // v2：共享组也入配置；旧格式没有这行
    for (const auto& g : groups_) {
        out << "id=" << g->info.id << '\n';
        out << "name=" << HexText(g->info.name) << '\n';
        out << "key=" << crypto::ToHex(g->service->identity().authKey().data(),
                                       g->service->identity().authKey().size())
            << '\n';
        if (g->info.shared) out << "shared=1\n";
        out << "clipboard=" << (g->info.clipboardEnabled ? 1 : 0) << '\n';
    }
    std::ofstream f(util::PathFromUtf8(configPath_), std::ios::binary | std::ios::trunc);
    if (!f) {
        std::cerr << "[groups] 组配置写不进去: " << configPath_ << "\n";
        return;
    }
    f << out.str();
}

void LoppeRelayGroups::LoadGroups(bool demo)
{
    if (configPath_.empty()) return;
    std::ifstream f(util::PathFromUtf8(configPath_), std::ios::binary);
    if (!f) return;

    std::string tag, nameHex, keyHex;
    bool shared = false;
    // clipboard= 行：老配置没有，缺省按新规则（共享组关、自建组开）
    bool clipOn = false;
    bool hasClip = false;
    bool ver2 = false;
    int restored = 0;
    std::string line;
    bool needRewrite = false;   // 老配置缺 clipboard= 行 → 加载完补写一次
    auto flush = [&]() {
        if (tag.empty() || nameHex.empty() || keyHex.empty()) return;
        std::array<std::uint8_t, 32> key{};
        if (tag.size() != 10 || !crypto::FromHex(keyHex, key.data(), key.size())) {
            std::cerr << "[groups] 跳过损坏的组配置: " << tag << "\n";
            return;
        }
        std::string name;
        if (!DehexText(nameHex, &name) || name.empty()) name = tag.substr(0, 4);
        // 与已有组重复 id 的配置是脏数据，跳过
        if (std::any_of(groups_.begin(), groups_.end(),
                        [&](const auto& g) { return g->info.id == tag; })) return;
        std::string err;
        const bool wantClip = hasClip ? clipOn : !shared;
        if (!hasClip) needRewrite = true;
        if (StartGroup(tag, name, key.data(), baseInbox_, demo, shared, wantClip, &err)) {
            ++restored;
        } else {
            std::cerr << "[groups] 恢复组失败(" << name << "): " << err << "\n";
        }
        crypto::Wipe(key.data(), key.size());
        tag.clear(); nameHex.clear(); keyHex.clear();
        shared = false; clipOn = false; hasClip = false;
    };
    while (std::getline(f, line)) {
        if (line == "ver=2")                { ver2 = true; }
        else if (line.rfind("id=", 0) == 0)        { flush(); tag = line.substr(3); }
        else if (line.rfind("name=", 0) == 0) nameHex = line.substr(5);
        else if (line.rfind("key=", 0) == 0)  keyHex = line.substr(4);
        else if (line.rfind("shared=", 0) == 0) shared = (line.substr(7) == "1");
        else if (line.rfind("clipboard=", 0) == 0) {
            clipOn = (line.substr(10) == "1");
            hasClip = true;
        }
    }
    flush();

    // 旧格式（v1）没存共享组：迁移一次，把默认共享组补回来
    if (!ver2) {
        const bool hasShared = std::any_of(groups_.begin(), groups_.end(),
                                           [](const auto& g) { return g->info.shared; });
        if (!hasShared) {
            Identity ident = Identity::FromPassword(kDefaultPassword);
            const std::string tag2 = ident.tag();
            std::array<std::uint8_t, 32> key2 = ident.authKey();
            ident.Clear();
            std::string err;
            if (StartGroup(tag2, "共享", key2.data(), baseInbox_, demo, true, false, &err)) {
                ++restored;
            }
            crypto::Wipe(key2.data(), key2.size());
        }
        SaveConfig();
    }
    // 老配置没写 clipboard=：按新默认补一次，之后就以文件里的为准
    if (needRewrite) SaveConfig();
    if (restored > 0) NotifyGroupList();
}

void LoppeRelayGroups::WireGroup(LoppeRelayService& service, const std::string& groupId)
{
    service.devices().AddListener([this] { if (onDevices_) onDevices_(); });
    service.transfers().AddListener([this] { if (onDevices_) onDevices_(); });
    service.SetOnPeerVerified([this, groupId](const link::PeerCard& peer) {
        if (onVerified_) onVerified_(groupId, peer);
    });
    // 请求回调：包一层带组 id，再转给上层（工作线程 → UI 由上层 post）
    service.SetOnRequest([this, groupId](const transport::FileOffer& offer,
                                          const std::string& peerId,
                                          const std::string& peerName) {
        if (!onRequest_) {
            // 没有界面监听者：默认放行，别让对方干等
            if (LoppeRelayService* svc = this->service(groupId))
                svc->AnswerRequest(peerId, offer.id, true, std::string());
            return;
        }
        IncomingRequest req;
        req.groupId = groupId;
        req.peerId = peerId;
        req.peerName = peerName;
        req.offer = offer;
        onRequest_(req);
    });
}

void LoppeRelayGroups::SetUiPost(IPeerSource::UiPost post)
{
    uiPost_ = post;
    for (auto& g : groups_) g->service->SetUiPost(post);
}

void LoppeRelayGroups::StartAll()
{
    for (auto& g : groups_) g->service->Start();
    started_ = true;
}

void LoppeRelayGroups::StopAll()
{
    for (auto& g : groups_) g->service->Stop();
    started_ = false;
}

void LoppeRelayGroups::RefreshDiscovery()
{
    for (auto& g : groups_) g->service->RefreshDiscovery();
}

std::vector<GroupInfo> LoppeRelayGroups::groups() const
{
    std::vector<GroupInfo> out;
    out.reserve(groups_.size());
    for (const auto& g : groups_) {
        GroupInfo info = g->info;
        info.deviceCount = g->service->devices().Count();
        info.onlineCount = g->service->devices().OnlineCount();
        out.push_back(std::move(info));
    }
    return out;
}

const GroupInfo* LoppeRelayGroups::findGroup(const std::string& groupId) const
{
    for (const auto& g : groups_) {
        if (g->info.id == groupId) return &g->info;
    }
    return nullptr;
}

std::vector<SendTarget> LoppeRelayGroups::sendTargets() const
{
    std::vector<SendTarget> out;
    for (const auto& g : groups_) {
        const auto peers = g->service->verifiedPeers();
        for (const auto& peer : peers) {
            if (peer.id == g->service->selfId()) continue;
            // 没档案（从没广播过，或者已经被发现层遗忘）就不出卡。
            // 会话表是会留死条目的：对端进程没了但 socket 还没报错时，会话仍在，
            // 只按会话出卡的话这张绿卡会永远挂在那儿——现在"被遗忘"能真正把它收走。
            const Device* dev = g->service->devices().Find(peer.id);
            if (dev == nullptr) continue;

            SendTarget t;
            t.groupId = g->info.id;
            t.groupName = g->info.name;
            t.peerId = peer.id;
            t.peerName = peer.name;
            t.ip = dev->ip();
            t.platform = peer.platform;
            // 绿点 = 有会话 且 发现层最近确实听到过它。只有会话不算数：
            // 断电 / 拔网线的对端可能迟迟等不到 TCP 报错，那时广播早就停了。
            t.online = dev->online();
            out.push_back(std::move(t));
        }

        // 认识、但此刻没有会话的设备也要列出来（置灰）。
        // 理由：设备卡是"往哪投"的清单，不是"谁在线"的清单——
        //   · 对端关机 / 断网时卡片应该先变灰，而不是立刻凭空消失（文件可以排进队列）；
        //   · 灰卡有保质期：发现层 `forgetMs` 一到就把 peer 抹掉，这里自然不再有它。
        for (const Device& device : g->service->devices().All()) {
            if (device.isSelf() || device.id() == g->service->selfId()) continue;
            const bool listed = std::any_of(
                out.begin(), out.end(),
                [&device](const SendTarget& t) { return t.peerId == device.id(); });
            if (listed) continue;

            SendTarget t;
            t.groupId = g->info.id;
            t.groupName = g->info.name;
            t.peerId = device.id();
            t.peerName = device.name();
            t.ip = device.ip();
            t.platform = device.platform();
            t.online = false;   // 没有会话 = 现在投不出去
            out.push_back(std::move(t));
        }
    }
    return out;
}

LoppeRelayService* LoppeRelayGroups::service(const std::string& groupId) const
{
    for (const auto& g : groups_) {
        if (g->info.id == groupId) return g->service.get();
    }
    return nullptr;
}

LoppeRelayService* LoppeRelayGroups::defaultService() const
{
    for (const auto& g : groups_) {
        if (g->info.shared) return g->service.get();
    }
    return groups_.empty() ? nullptr : groups_.front()->service.get();
}

std::vector<transport::TransferJob> LoppeRelayGroups::allJobs() const
{
    std::vector<transport::TransferJob> out;
    for (const auto& g : groups_) {
        auto jobs = g->service->transfers().jobs();
        for (auto& job : jobs) {
            if (job.groupId.empty()) {
                job.groupId = g->info.id;
                job.groupName = g->info.name;
            }
            out.push_back(std::move(job));
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const transport::TransferJob& a,
                                                const transport::TransferJob& b) {
        const long long ka = a.createdMs > 0 ? a.createdMs : a.startedMs;
        const long long kb = b.createdMs > 0 ? b.createdMs : b.startedMs;
        return ka > kb;
    });
    return out;
}

bool LoppeRelayGroups::CancelJob(const std::string& groupId, const std::string& jobId)
{
    LoppeRelayService* svc = service(groupId);
    if (svc == nullptr || jobId.empty()) return false;
    svc->transfers().Cancel(jobId);
    return true;
}

transport::ClipboardSync* LoppeRelayGroups::clipboard() const
{
    LoppeRelayService* svc = defaultService();
    return svc ? svc->clipboard() : nullptr;
}

bool LoppeRelayGroups::SetDefaultClipboardEnabled(bool enabled)
{
    LoppeRelayService* def = defaultService();
    if (def == nullptr) return false;

    for (auto& g : groups_) {
        if (g->service.get() != def) continue;
        g->info.clipboardEnabled = enabled;
        def->SetClipboardEnabled(enabled);   // 供下次重新 Start 时用
        if (auto* clip = def->clipboard()) clip->SetEnabled(enabled);  // 运行期立刻生效
        SaveConfig();                        // 落盘：groups.cfg 的 clipboard= 行
        NotifyGroupList();
        return true;
    }
    return false;
}

void LoppeRelayGroups::SetOnGroupListChanged(GroupListChanged handler)
{
    onGroupList_ = std::move(handler);
}

void LoppeRelayGroups::SetOnDevicesChanged(GroupListChanged handler)
{
    onDevices_ = std::move(handler);
}

void LoppeRelayGroups::SetOnRequest(RequestHandler handler)
{
    onRequest_ = std::move(handler);
}

void LoppeRelayGroups::SetOnPeerVerified(VerifiedHandler handler)
{
    onVerified_ = std::move(handler);
}

bool LoppeRelayGroups::AnswerRequest(const std::string& groupId, const std::string& peerId,
                                const std::string& jobId, bool ok, const std::string& reason)
{
    LoppeRelayService* svc = service(groupId);
    return svc ? svc->AnswerRequest(peerId, jobId, ok, reason) : false;
}

std::string LoppeRelayGroups::deviceName() const
{
    return deviceName_;
}

// 改名只换昵称：所有组广播新名字，id 不变（id 来自 tag+uid，见 lopperelay_service）。
void LoppeRelayGroups::SetDeviceName(const std::string& name)
{
    if (name.empty() || name == deviceName_) return;
    deviceName_ = name;
    util::StoreDeviceName(deviceStorePath_, name);
    for (auto& g : groups_) g->service->SetDeviceName(name);
    NotifyGroupList();
}

void LoppeRelayGroups::NotifyGroupList()
{
    if (onGroupList_) onGroupList_();
}

}  // namespace lopperelay
