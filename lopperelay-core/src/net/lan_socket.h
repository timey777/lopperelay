#pragma once
// 发现层的唯一一个 UDP socket：收一包，多块网卡分别加组、分别发送。
//
// 为什么不是"每网卡一个 socket"：绑同一端口的多个 socket 在 Windows 上
// 只有最后绑的那个能收到单播（SO_REUSEADDR 的语义），探测回应会随机丢。
// 一个 socket 可以对同一个组播组在不同网卡上各加一次组；发送前把
// IP_MULTICAST_IF 指向要用的网卡即可——语义一样，收包路径唯一。

#include <cstdint>
#include <string>

#include "net/interface_info.h"
#include "net/socket_platform.h"

namespace lopperelay {
namespace net {

class LanSocket {
public:
    LanSocket() = default;
    ~LanSocket();

    LanSocket(const LanSocket&) = delete;
    LanSocket& operator=(const LanSocket&) = delete;

    // 建 UDP socket：绑 0.0.0.0:port、允许同机多开、200ms 收超时。
    bool Open(int port);
    void Close();
    bool valid() const { return sock_ != kInvalidSocket; }

    // 在某块网卡上加入组播组。同组多网卡各调一次（按网卡加组 = 每块网都能收）。
    bool Join(const LocalInterface& iface, std::uint32_t group);

    // 从指定网卡发一次组播（TTL=1，不出本网段）
    bool SendGroup(const std::string& data, const LocalInterface& iface,
                   std::uint32_t group, int port);

    // 单播：探测请求、探测回应都走它（不需要加组，到达即收）
    bool SendTo(const std::string& data, std::uint32_t addr, int port);

    // 收一包（最多等 200ms）。>0 字节数，0 超时，<0 出错。
    int Recv(char* buf, int cap, sockaddr_in* from);

private:
    SocketHandle sock_ = kInvalidSocket;
};

}  // namespace net
}  // namespace lopperelay
