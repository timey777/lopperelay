#include "util/device_uid.h"

#include <cstdio>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <vector>

#if defined(_WIN32)
#include <iphlpapi.h>
#include <winsock2.h>
#elif defined(__linux__) || defined(__ANDROID__)
#include <dirent.h>
#endif

#include "crypto/sha256.h"
#include "util/path.h"
#include "util/random.h"

namespace lopperelay {
namespace util {

namespace {

// ── MAC 地址 ──

#if defined(_WIN32)

// 第一块有 MAC 的网卡（顺序按系统给的，够用：uid 只要稳定不要求选哪块）
std::string NativeMacAddress()
{
    ULONG size = 0;
    if (::GetAdaptersInfo(nullptr, &size) != ERROR_BUFFER_OVERFLOW) return std::string();
    std::ostringstream mac;
    std::vector<std::uint8_t> buf(size);
    auto* head = reinterpret_cast<IP_ADAPTER_INFO*>(buf.data());
    if (::GetAdaptersInfo(head, &size) != NO_ERROR) return std::string();
    for (auto* a = head; a != nullptr; a = a->Next) {
        if (a->AddressLength != 6) continue;
        char text[3] = {0};
        for (std::size_t i = 0; i < 6; ++i) {
            std::snprintf(text, sizeof(text), "%02x", a->Address[i]);
            if (i > 0) mac << '-';
            mac << text;
        }
        return mac.str();
    }
    return std::string();
}

#elif defined(__linux__) || defined(__ANDROID__)

// /sys/class/net/<网卡>/address，跳过 lo。没有 root 也能读。
std::string NativeMacAddress()
{
    ::DIR* dir = ::opendir("/sys/class/net");
    if (dir == nullptr) return std::string();
    std::string found;
    while (dirent* e = ::readdir(dir)) {
        const std::string ifname = e->d_name;
        if (ifname == "." || ifname == ".." || ifname == "lo") continue;
        std::ifstream f("/sys/class/net/" + ifname + "/address");
        std::string mac;
        std::getline(f, mac);
        if (mac.size() >= 17) { found = mac; break; }
    }
    ::closedir(dir);
    return found;
}

#else

std::string NativeMacAddress() { return std::string(); }

#endif

// uid：MAC 混上随机盐再过 SHA-256（16 个 hex 字符）。随机盐保证同一台机器上
// 跑多个实例（各自独立的收件目录）也不会撞身份——只用 MAC 派生时两个实例
// 会得到同一个 uid，进而同一个 id，互相把对方当"自己"过滤掉，永远连不上。
// 结果落盘一次，之后一直用盘上那份：稳定性的来源是 device.cfg，不是 MAC。
std::string DeriveUid(const std::string& mac)
{
    std::uint8_t raw[16];
    if (!FillRandom(raw, sizeof(raw))) return std::string();

    std::string seed = mac;
    seed.append(reinterpret_cast<const char*>(raw), sizeof(raw));

    std::uint8_t digest[32];
    crypto::Sha256(seed.data(), seed.size(), digest);
    const std::string uid = crypto::ToHex(digest, 8);
    crypto::Wipe(digest, sizeof(digest));
    crypto::Wipe(raw, sizeof(raw));
    return uid;
}

// device.cfg：uid=<hex>\nname=<hex>\n。整文件只有这两个字段，都 hex 编码。
std::string ReadField(const std::string& path, const std::string& key)
{
    std::ifstream f(PathFromUtf8(path), std::ios::binary);
    if (!f) return std::string();
    std::string line;
    const std::string prefix = key + "=";
    while (std::getline(f, line)) {
        if (line.rfind(prefix, 0) == 0) return line.substr(prefix.size());
    }
    return std::string();
}

void WriteFile(const std::string& path, const std::string& uid, const std::string& nameHex)
{
    std::ofstream f(PathFromUtf8(path), std::ios::binary | std::ios::trunc);
    if (!f) return;
    f << "uid=" << uid << '\n';
    f << "name=" << nameHex << '\n';
}

std::string Dehex(const std::string& hex)
{
    std::vector<std::uint8_t> bytes(hex.size() / 2);
    if (!crypto::FromHex(hex, bytes.data(), bytes.size())) return std::string();
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

std::string Enhex(const std::string& utf8)
{
    return crypto::ToHex(reinterpret_cast<const std::uint8_t*>(utf8.data()), utf8.size());
}

}  // namespace

std::string LoadOrCreateDeviceUid(const std::string& storePath)
{
    const std::string stored = ReadField(storePath, "uid");
    if (!stored.empty()) return stored;

    const std::string uid = DeriveUid(NativeMacAddress());
    if (uid.empty()) return std::string();
    WriteFile(storePath, uid, ReadField(storePath, "name"));
    return uid;
}

std::string LoadDeviceName(const std::string& storePath)
{
    return Dehex(ReadField(storePath, "name"));
}

void StoreDeviceName(const std::string& storePath, const std::string& name)
{
    const std::string uid = ReadField(storePath, "uid");
    if (uid.empty()) return;   // uid 还没建过：只存名字没意义
    WriteFile(storePath, uid, Enhex(name));
}

}  // namespace util
}  // namespace lopperelay
