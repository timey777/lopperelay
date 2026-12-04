#include "net/lan_socket.h"

#include <cstring>

namespace lopperelay {
namespace net {

namespace {

constexpr int kRecvTimeoutMs = 200;

sockaddr_in ToSockaddr(std::uint32_t addr, int port)
{
    sockaddr_in target;
    std::memset(&target, 0, sizeof(target));
    target.sin_family = AF_INET;
    target.sin_port   = htons(static_cast<unsigned short>(port));
    target.sin_addr.s_addr = addr;
    return target;
}

}  // namespace

LanSocket::~LanSocket()
{
    Close();
}

bool LanSocket::Open(int port)
{
    Close();
    if (!NetInit()) return false;

    sock_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock_ == kInvalidSocket) return false;

    // 同一台机器上开两个实例（测试用）要能各自收到组播
    int yes = 1;
    ::setsockopt(sock_, SOL_SOCKET, SO_REUSEADDR,
                 reinterpret_cast<const char*>(&yes), sizeof(yes));

    const sockaddr_in local = ToSockaddr(htonl(INADDR_ANY), port);
    if (::bind(sock_, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) != 0) {
        Close();
        return false;
    }

    SetRecvTimeoutMs(sock_, kRecvTimeoutMs);

    // 发送侧默认参数：环回（同机多开互相能看见）+ TTL=1（不出本网段）
    ::setsockopt(sock_, IPPROTO_IP, IP_MULTICAST_LOOP,
                 reinterpret_cast<const char*>(&yes), sizeof(yes));
    int ttl = 1;
    ::setsockopt(sock_, IPPROTO_IP, IP_MULTICAST_TTL,
                 reinterpret_cast<const char*>(&ttl), sizeof(ttl));
    return true;
}

void LanSocket::Close()
{
    if (sock_ == kInvalidSocket) return;
    CloseSocket(sock_);
    sock_ = kInvalidSocket;
}

bool LanSocket::Join(const LocalInterface& iface, std::uint32_t group)
{
    if (sock_ == kInvalidSocket) return false;

    ip_mreq membership;
    std::memset(&membership, 0, sizeof(membership));
    membership.imr_multiaddr.s_addr = group;
    membership.imr_interface.s_addr = iface.addr;
    return ::setsockopt(sock_, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                        reinterpret_cast<const char*>(&membership),
                        sizeof(membership)) == 0;
}

bool LanSocket::SendGroup(const std::string& data, const LocalInterface& iface,
                          std::uint32_t group, int port)
{
    if (sock_ == kInvalidSocket) return false;

    // 发包前把出口钉在这块网卡上：不钉的话系统按默认路由挑，
    // 非默认路由的网段（虚拟机 NAT、host-only）一个包都发不出去。
    in_addr egress;
    egress.s_addr = iface.addr;
    ::setsockopt(sock_, IPPROTO_IP, IP_MULTICAST_IF,
                 reinterpret_cast<const char*>(&egress), sizeof(egress));

    const sockaddr_in target = ToSockaddr(group, port);
    const int sent = static_cast<int>(::sendto(
        sock_, data.data(), static_cast<int>(data.size()), 0,
        reinterpret_cast<const sockaddr*>(&target), sizeof(target)));
    return sent == static_cast<int>(data.size());
}

bool LanSocket::SendTo(const std::string& data, std::uint32_t addr, int port)
{
    if (sock_ == kInvalidSocket) return false;

    const sockaddr_in target = ToSockaddr(addr, port);
    const int sent = static_cast<int>(::sendto(
        sock_, data.data(), static_cast<int>(data.size()), 0,
        reinterpret_cast<const sockaddr*>(&target), sizeof(target)));
    return sent == static_cast<int>(data.size());
}

int LanSocket::Recv(char* buf, int cap, sockaddr_in* from)
{
    if (sock_ == kInvalidSocket) return -1;

    sockaddr_in source;
    std::memset(&source, 0, sizeof(source));
#if defined(_WIN32)
    int sourceLen = sizeof(source);
#else
    socklen_t sourceLen = sizeof(source);
#endif
    const int n = static_cast<int>(::recvfrom(
        sock_, buf, cap, 0, reinterpret_cast<sockaddr*>(&source), &sourceLen));
    if (n > 0 && from != nullptr) *from = source;
    return n;
}

}  // namespace net
}  // namespace lopperelay
