#pragma once
// 平台 socket 的薄封装：只解决类型名、启动、关闭、超时。
//
// 上层（TcpChannel / UDP 发现）不再各自写 #if _WIN32，平台差异收敛在这一个文件里。

#include <cstddef>
#include <cstdint>
#include <string>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <mstcpip.h>      // SIO_KEEPALIVE_VALS：TCP 保活间隔
#else
#  include <arpa/inet.h>
#  include <cstring>        // strncpy / memset
#  if defined(__linux__) || defined(__ANDROID__)
#    include <dirent.h>     // /sys/class/net：组播挑网卡（见 PickMulticastInterface）
#    include <sys/ioctl.h>  // SIOCGIFADDR
#  else
#    include <ifaddrs.h>    // 其他 POSIX（macOS 等）
#  endif
#  include <net/if.h>       // ifreq / IFNAMSIZ / IFF_UP
#  include <netdb.h>        // getaddrinfo：Android 的 bionic 也在这里声明
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <sys/socket.h>
#  include <sys/time.h>
#  include <unistd.h>
#endif

namespace lopperelay {
namespace net {

#if defined(_WIN32)
using SocketHandle = SOCKET;
const SocketHandle kInvalidSocket = INVALID_SOCKET;

// 进程内只初始化一次；失败说明这台机器连 winsock 都起不来，后面全部无意义
inline bool NetInit()
{
    static const bool ok = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    return ok;
}

inline void CloseSocket(SocketHandle s)
{
    if (s != kInvalidSocket) ::closesocket(s);
}
#else
using SocketHandle = int;
const SocketHandle kInvalidSocket = -1;

inline bool NetInit() { return true; }

inline void CloseSocket(SocketHandle s)
{
    if (s != kInvalidSocket) ::close(s);
}
#endif

// 接收超时（毫秒）。0 表示不设超时。
inline bool SetRecvTimeoutMs(SocketHandle s, int ms)
{
#if defined(_WIN32)
    DWORD value = static_cast<DWORD>(ms);
    return ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO,
                        reinterpret_cast<const char*>(&value), sizeof(value)) == 0;
#else
    timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    return ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0;
#endif
}

// 发送超时（毫秒）
inline bool SetSendTimeoutMs(SocketHandle s, int ms)
{
#if defined(_WIN32)
    DWORD value = static_cast<DWORD>(ms);
    return ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO,
                        reinterpret_cast<const char*>(&value), sizeof(value)) == 0;
#else
    timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    return ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) == 0;
#endif
}

// TCP 保活：判断"对端还在不在"交给内核，不靠应用层心跳。
//
// 为什么不设就等于没有：TCP 是双向静默协议，对方拔网线 / 直接断电时我们这边
// 收不到任何东西，socket 会一直"活着"，recv 永远超时而不是报错。结果是界面上的
// 设备只能等发现层过期（两分钟）才变灰。开了保活，内核在 idleMs 空闲后开始探，
// 每 intervalMs 探一次，几次没应答应就会把这个 socket 置为出错 → select 可读
// → 读线程报断线，几百毫秒内就能反映到界面上。
//
// 参数按"局域网内设备"来定：空闲 10s 开始探、每 3s 一次。Windows 认毫秒，
// Linux 认秒（TCP_KEEPIDLE / TCP_KEEPINTVL / TCP_KEEPCNT）。
inline bool EnableKeepAlive(SocketHandle s, int idleMs = 10000, int intervalMs = 3000,
                            int probes = 3)
{
    if (s == kInvalidSocket) return false;
    int yes = 1;
    if (::setsockopt(s, SOL_SOCKET, SO_KEEPALIVE,
                     reinterpret_cast<const char*>(&yes), sizeof(yes)) != 0) {
        return false;
    }
#if defined(_WIN32)
    tcp_keepalive ka;
    ka.onoff = 1;
    ka.keepalivetime = static_cast<ULONG>(idleMs);
    ka.keepaliveinterval = static_cast<ULONG>(intervalMs);
    DWORD returned = 0;
    return ::WSAIoctl(s, SIO_KEEPALIVE_VALS, &ka, sizeof(ka), nullptr, 0,
                      &returned, nullptr, nullptr) == 0;
#else
    int idle = idleMs / 1000;
    int intvl = intervalMs / 1000;
    if (idle <= 0) idle = 1;
    if (intvl <= 0) intvl = 1;
    bool ok = ::setsockopt(s, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle)) == 0;
    ok = (::setsockopt(s, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl)) == 0) && ok;
#  if defined(TCP_KEEPCNT)
    ok = (::setsockopt(s, IPPROTO_TCP, TCP_KEEPCNT, &probes, sizeof(probes)) == 0) && ok;
#  endif
    return ok;
#endif
}

// 网卡枚举在 net/interface_info.h（EnumerateInterfaces）：多网卡要逐块加组/发送，
// 只挑一块会漏掉非默认路由的网段（虚拟机 NAT / 有线+无线 都踩过）。

}  // namespace net
}  // namespace lopperelay
