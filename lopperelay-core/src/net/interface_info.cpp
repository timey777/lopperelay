#include "net/interface_info.h"

#include <algorithm>
#include <cstring>

#if defined(_WIN32)
#  include <iphlpapi.h>
#endif

#if defined(__ANDROID__)
#  include <dlfcn.h>
#  include <android/log.h>
#  include <ifaddrs.h>
#endif

namespace lopperelay {
namespace net {
namespace {

// 一个地址能不能拿来通信：0.0.0.0 / 没掩码 / 169.254.x.x（DHCP 失败时自分配）
bool UsableAddress(std::uint32_t addr, std::uint32_t mask)
{
    if (addr == 0 || mask == 0) return false;
    if ((ntohl(addr) & 0xffff0000u) == 0xa9fe0000u) return false;
    return true;
}

// 回环和蜂窝口不参与局域网发现（蜂窝口上组播只会浪费流量）
bool SkipInterfaceName(const std::string& name)
{
    return name == "lo" || name.rfind("rmnet", 0) == 0 || name.rfind("ccmni", 0) == 0;
}

void SortAndDedup(std::vector<LocalInterface>* list)
{
    std::sort(list->begin(), list->end(), [](const LocalInterface& a, const LocalInterface& b) {
        if (a.name != b.name) return a.name < b.name;
        return a.addr < b.addr;
    });
    list->erase(std::unique(list->begin(), list->end()), list->end());
}

}  // namespace

std::string FormatIpv4(std::uint32_t addr)
{
    in_addr value;
    value.s_addr = addr;
    char text[INET_ADDRSTRLEN] = {0};
    ::inet_ntop(AF_INET, &value, text, sizeof(text));
    return text;
}

std::vector<LocalInterface> EnumerateInterfaces()
{
    std::vector<LocalInterface> out;

#if defined(_WIN32)

    ULONG size = 0;
    if (::GetAdaptersInfo(nullptr, &size) != ERROR_BUFFER_OVERFLOW) return out;
    std::vector<char> buf(size);
    auto* head = reinterpret_cast<IP_ADAPTER_INFO*>(buf.data());
    if (::GetAdaptersInfo(head, &size) != NO_ERROR) return out;

    for (IP_ADAPTER_INFO* a = head; a != nullptr; a = a->Next) {
        if (a->Type == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        const std::string name = a->Description[0] != '\0' ? a->Description : a->AdapterName;
        if (SkipInterfaceName(name)) continue;

        for (const IP_ADDR_STRING* ip = &a->IpAddressList; ip != nullptr; ip = ip->Next) {
            in_addr addr;
            in_addr mask;
            if (::inet_pton(AF_INET, ip->IpAddress.String, &addr) != 1) continue;
            if (::inet_pton(AF_INET, ip->IpMask.String, &mask) != 1) continue;
            if (!UsableAddress(addr.s_addr, mask.s_addr)) continue;

            LocalInterface item;
            item.name      = name;
            item.addr      = addr.s_addr;
            item.mask      = mask.s_addr;
            item.broadcast = item.addr | ~item.mask;
            out.push_back(item);
        }
    }

#elif defined(__linux__) || defined(__ANDROID__)

    // 安卓优先 getifaddrs（运行时取符号，见下面的说明）；桌面 Linux 仍走老路。
#if defined(__ANDROID__)
    // getifaddrs 是 bionic API 24 才有的符号，minSdk 是 21——不能直接链接，
    // 只能运行时 dlsym：24+ 的设备拿到（它走 netlink，应用域的 SELinux 放行），
    // 21~23 取不到符号再退回下面的 /sys/class/net + ioctl 老路。
    // 老路在部分新系统上会被 SELinux 的 socket ioctl 白名单拦掉（SIOCGIFADDR
    // 返回 EPERM），枚举出来是空——发现层没网卡可扫、也不加组，手机就永远
    // 只能"被发现"，看不见别人。所以这条退化路径必须兜住。
    using GetIfaddrsFn = int (*)(ifaddrs**);
    using FreeIfaddrsFn = void (*)(ifaddrs*);
    static const GetIfaddrsFn pGetIfaddrs =
        reinterpret_cast<GetIfaddrsFn>(::dlsym(RTLD_DEFAULT, "getifaddrs"));
    static const FreeIfaddrsFn pFreeIfaddrs =
        reinterpret_cast<FreeIfaddrsFn>(::dlsym(RTLD_DEFAULT, "freeifaddrs"));
    if (pGetIfaddrs != nullptr && pFreeIfaddrs != nullptr) {
        ifaddrs* list = nullptr;
        if (pGetIfaddrs(&list) == 0 && list != nullptr) {
            for (ifaddrs* it = list; it != nullptr; it = it->ifa_next) {
                if (it->ifa_addr == nullptr || it->ifa_addr->sa_family != AF_INET) continue;
                if ((it->ifa_flags & IFF_UP) == 0 || (it->ifa_flags & IFF_LOOPBACK) != 0) continue;
                const std::string name = it->ifa_name != nullptr ? it->ifa_name : "";
                if (SkipInterfaceName(name)) continue;

                const auto* addrSin = reinterpret_cast<const sockaddr_in*>(it->ifa_addr);
                const auto* maskSin = reinterpret_cast<const sockaddr_in*>(it->ifa_netmask);
                if (maskSin == nullptr) continue;

                const std::uint32_t addr = static_cast<std::uint32_t>(addrSin->sin_addr.s_addr);
                const std::uint32_t mask = static_cast<std::uint32_t>(maskSin->sin_addr.s_addr);
                if (!UsableAddress(addr, mask)) continue;

                LocalInterface item;
                item.name      = name;
                item.addr      = addr;
                item.mask      = mask;
                item.broadcast = addr | ~mask;
                out.push_back(item);
            }
            pFreeIfaddrs(list);

            SortAndDedup(&out);
            return out;
        }
    }
#endif

    // /sys/class/net 列名字 + ioctl 取地址/掩码。不用 getifaddrs：
    // bionic 里它是 API 24 才有的符号，minSdk 是 21。
    ::DIR* dir = ::opendir("/sys/class/net");
    if (dir == nullptr) return out;

    const SocketHandle probe = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (probe == kInvalidSocket) {
        ::closedir(dir);
        return out;
    }

    while (dirent* e = ::readdir(dir)) {
        const std::string name = e->d_name;
        if (name == "." || name == ".." || SkipInterfaceName(name)) continue;

        ifreq addrReq;
        std::memset(&addrReq, 0, sizeof(addrReq));
        std::strncpy(addrReq.ifr_name, name.c_str(), IFNAMSIZ - 1);
        if (::ioctl(probe, SIOCGIFADDR, &addrReq) != 0) continue;
        const auto* addrSin = reinterpret_cast<const sockaddr_in*>(&addrReq.ifr_addr);
        if (addrSin->sin_family != AF_INET) continue;

        ifreq maskReq;
        std::memset(&maskReq, 0, sizeof(maskReq));
        std::strncpy(maskReq.ifr_name, name.c_str(), IFNAMSIZ - 1);
        if (::ioctl(probe, SIOCGIFNETMASK, &maskReq) != 0) continue;
        const auto* maskSin = reinterpret_cast<const sockaddr_in*>(&maskReq.ifr_addr);

        const std::uint32_t addr = static_cast<std::uint32_t>(addrSin->sin_addr.s_addr);
        const std::uint32_t mask = static_cast<std::uint32_t>(maskSin->sin_addr.s_addr);
        if (!UsableAddress(addr, mask)) continue;

        LocalInterface item;
        item.name      = name;
        item.addr      = addr;
        item.mask      = mask;
        item.broadcast = addr | ~mask;
        out.push_back(item);
    }

    ::close(probe);
    ::closedir(dir);

#if defined(__ANDROID__)
    // 老路也是空 = 这台设备上两条枚举路全断（多见于 SELinux 拦 ioctl）：
    // 发现层没有网卡可扫、也不加组，只能"被发现"。logcat 留痕好定位。
    if (out.empty()) {
        __android_log_print(ANDROID_LOG_WARN, "LoppeDisco",
                            "interface enumeration empty: LAN discovery "
                            "(sweep + multicast join) is disabled");
    }
#endif

#else

    ifaddrs* list = nullptr;
    if (::getifaddrs(&list) != 0 || list == nullptr) return out;

    for (ifaddrs* it = list; it != nullptr; it = it->ifa_next) {
        if (it->ifa_addr == nullptr || it->ifa_addr->sa_family != AF_INET) continue;
        if ((it->ifa_flags & IFF_UP) == 0 || (it->ifa_flags & IFF_LOOPBACK) != 0) continue;
        const std::string name = it->ifa_name != nullptr ? it->ifa_name : "";
        if (SkipInterfaceName(name)) continue;

        const auto* addrSin = reinterpret_cast<const sockaddr_in*>(it->ifa_addr);
        const auto* maskSin = reinterpret_cast<const sockaddr_in*>(it->ifa_netmask);
        if (maskSin == nullptr) continue;

        const std::uint32_t addr = static_cast<std::uint32_t>(addrSin->sin_addr.s_addr);
        const std::uint32_t mask = static_cast<std::uint32_t>(maskSin->sin_addr.s_addr);
        if (!UsableAddress(addr, mask)) continue;

        LocalInterface item;
        item.name      = name;
        item.addr      = addr;
        item.mask      = mask;
        item.broadcast = addr | ~mask;
        out.push_back(item);
    }
    ::freeifaddrs(list);

#endif

    SortAndDedup(&out);
    return out;
}

std::uint32_t PickMulticastInterface()
{
    // 老语义：优先 wlan/eth（手机 WiFi+流量双网时电话卡会抢走 INADDR_ANY）
    const std::vector<LocalInterface> all = EnumerateInterfaces();
    for (const LocalInterface& item : all) {
        if (item.name.rfind("wlan", 0) == 0 || item.name.rfind("eth", 0) == 0) {
            return item.addr;
        }
    }
    return all.empty() ? 0 : all.front().addr;
}

}  // namespace net
}  // namespace lopperelay
