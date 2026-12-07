#pragma once
// 局域网发现：组播常态点名 + 单播探测兜底，两条通道同一条入账路径。
//
// 规则（对应 PRD「密码即身份」）：
//   · 只广播一个 tag（由密码派生，不含密码信息），不广播密码、不广播任何密钥
//   · 收到包先比 tag：不一样就**当没收到**（不回包、不记录、不显示）
//   · 同一个 id 的包续命 expireMs，超时就当掉线（设备留在列表里，变灰）
//   · 再离线 forgetMs 就从列表里抹掉——身份是会死的（重装、换配置、临时拷一份），
//     只置灰不删除的话设备条会越攒越多，变成一排再也回不来的僵尸卡
//
// 为什么要两条通道：
//   组播只在同一个二层域里有效。虚拟机 NAT、有线+无线双网、跨 VLAN 这些
//   环境里组播出不去（或者只从默认路由那块网卡出去），对端明明在线也看不见。
//   所以再加一条单播：按每块网卡的 /24 点名询问，谁在谁就回一张名片。
//   探测包和广播包走同一个解码、同一条入账路径——不引入第二套状态。
//
// 线程：
//   一个后台线程收发包，**不碰 DeviceRegistry**；它只维护自己的快照，
//   有变化就 post 一个任务到 UI 线程去改列表（引擎的 UiDispatcher）。
//   没注入 UiPost 时（无头自检）退化成就地改——那种情况下没有界面监听者。

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "model/device.h"
#include "service/peer_source.h"
#include "service/probe_schedule.h"

namespace lopperelay {

struct LanConfig {
    std::string group      = "239.255.42.99";  // 管理范围组播地址（239.255.0.0/16）
    int         port       = 47811;            // 发现端口（UDP）
    // 心跳 40 秒：1 秒一次会让手机的 WiFi 射频一直醒着。首次发现不靠它——
    // 新来的立刻自报，我们听到新面孔也会单播回一张名片；自己看别人则靠探测。
    int         announceMs = 40000;
    int         expireMs   = 120000;           // 三个心跳周期没动静才判离线
    int         forgetMs   = 180000;           // 离线再满 3 分钟就从设备条里抹掉（不是只变灰）
    int         jitterPct  = 20;               // 心跳抖动：±20%，避免多台同拍

    bool        enableProbe = true;            // 关掉就只剩组播（老行为）
    ProbeConfig probe;                         // 探测节奏（见 probe_schedule.h）
};

// 包的种类。三种都只带 tag + 名片，没有任何密钥材料。
//   Announce —— 组播常态点名（"我在"）
//   Query    —— 单播询问（"还有人吗"）
//   Reply    —— 单播回应（"我在"）。收到者不许再回，否则两边互相回声
enum class PacketKind { Announce, Query, Reply };

// 包格式（纯文本，一行，方便抓包看）：
//   RLY1\t<tag>\t<id>\t<platform>\t<tcpPort>\t<name>   组播点名
//   RLYQ\t<tag>\t<id>                                  单播询问
//   RLYR\t<tag>\t<id>\t<platform>\t<tcpPort>\t<name>   单播回应
// 端口是"去哪儿握手"，没有它发现层找到的设备也连不上。
// 名字放最后，允许空格和中文；控制字符会被剔掉。
// 老版本只认 RLY1，另两种的 magic 对不上会被静默丢弃——不需要版本协商。
std::string EncodeAnnounce(const std::string& tag, const std::string& id,
                           Platform platform, int tcpPort, const std::string& name);

struct AnnouncePacket {
    PacketKind  kind = PacketKind::Announce;
    std::string tag;
    std::string id;
    std::string name;
    Platform    platform = Platform::Unknown;
    int         tcpPort  = 0;
};

std::string EncodePacket(PacketKind kind, const std::string& tag, const std::string& id,
                         Platform platform, int tcpPort, const std::string& name);
bool DecodePacket(const std::string& packet, AnnouncePacket* out);

// 兼容老接口：只认 RLY1（自检 / 老调用点用），RLYQ/RLYR 返回 false
bool DecodeAnnounce(const std::string& packet, std::string* tag, std::string* id,
                    Platform* platform, int* tcpPort, std::string* name);

class LanPeerSource : public IPeerSource {
public:
    explicit LanPeerSource(LanConfig config = LanConfig());
    ~LanPeerSource() override;

    const char* Kind() const override { return "局域网"; }

    void Start(DeviceRegistry* registry, const PeerContext& ctx) override;
    void Stop() override;

    // 手动刷新：让后台线程立刻重播自己 + 重扫全部网段（界面上的"搜索"按钮）
    void Refresh() override;

    void SetUiPost(UiPost post) override;

    // 连接层报告会话状态：握手成功 = 刚确认过它活着；会话断开 = 它已经不可达。
    // 断线这一条比心跳快得多（心跳 40s、过期 120s），是"关机即置灰"的来源。
    void OnSessionState(const std::string& peerId, bool reachable) override;

    // 自检用：手工喂一包，返回是否被接受（只有 tag 对得上才接受）
    bool FeedPacket(const std::string& packet, const std::string& myTag, const std::string& myId);

    // ── 以下是实现细节，公开只是为了让 .cpp 里的自由函数能碰到（不对外使用）──
    struct Peer {
        std::string name;
        std::string ip;          // 最近一次广播的来源 IP（界面显示用）
        Platform    platform = Platform::Unknown;
        long long   lastSeenMs = 0;
        // 默认**不在线**：这个结构在建档那一刻就插进 map（`peers[id]` 会默认构造），
        // 那时还没收到过它任何一包。写成 true 会让"刚冒出来的新设备"看起来像
        // "本来就绿着"，依赖"它原来是不是绿的"做判断的地方就全部反了
        // （曾经因此不再单播回名片，见 Run 里收到组播点名的分支）。
        bool        online = false;
    };

    struct Shared;

private:
    void Run(std::shared_ptr<Shared> sh);

    LanConfig                        config_;
    std::shared_ptr<Shared>          shared_;
    std::thread                      thread_;
};

}  // namespace lopperelay
