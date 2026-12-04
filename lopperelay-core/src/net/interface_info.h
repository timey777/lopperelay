#pragma once
// 本机网卡的 IPv4 快照。
//
// 为什么是"全部网卡"而不是"挑一块"：多网卡机器上只有一块是默认路由
// （虚拟机 host-only/NAT、有线+无线、VPN 全算），组播加组和发送如果都挂在
// 默认那块上，其余网段永远听不见也喊不出——现象就是"对端明明在线，列表是空的"。
// 发现层因此按网卡分别加组、分别发送、分别探测。

#include <cstdint>
#include <string>
#include <vector>

#include "net/socket_platform.h"

namespace lopperelay {
namespace net {

// 一块网卡上的一个 IPv4 地址（地址 / 掩码都是网络序，直接用，不用转）
struct LocalInterface {
    std::string   name;             // "eth0" / "以太网"
    std::uint32_t addr      = 0;
    std::uint32_t mask      = 0;
    std::uint32_t broadcast = 0;    // addr | ~mask

    // 这台机器上的全部地址（探测时要跳过自己）
    bool operator==(const LocalInterface& other) const
    {
        return addr == other.addr && mask == other.mask && name == other.name;
    }
    bool operator!=(const LocalInterface& other) const { return !(*this == other); }
};

// 当前所有可用 IPv4 网卡：跳过回环、未配置、169.254 链路本地和蜂窝口。
// 顺序稳定（按网卡名排序），方便"快照变了没有"直接比数组。
std::vector<LocalInterface> EnumerateInterfaces();

// 网络序 → "192.168.26.1"（日志与探测目标用）
std::string FormatIpv4(std::uint32_t addr);

// 兼容旧调用：挑一块"最适合走组播"的网卡（wlan/eth 优先），0 = 没挑出来。
// 新代码请用 EnumerateInterfaces()——只挑一块正是多网卡失联的根因。
std::uint32_t PickMulticastInterface();

}  // namespace net
}  // namespace lopperelay
