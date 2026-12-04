#include "util/random.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <bcrypt.h>
#elif defined(__linux__) && !defined(__ANDROID__)
#  include <fcntl.h>
#  include <sys/random.h>
#  include <unistd.h>
#elif defined(__ANDROID__)
// 不直接用 getrandom：低 API 等级的 bionic 没有这个符号，
// 而 /dev/urandom 在 Android 各版本上都能读
#  include <fcntl.h>
#  include <unistd.h>
#endif

namespace lopperelay {
namespace util {
namespace {

// 最后一道兜底：只保证"每次跑不一样"，不保证密码学强度。
void WeakMix(void* buf, std::size_t len)
{
    static std::mt19937_64 engine[] = {
        std::mt19937_64(std::random_device{}()),
        std::mt19937_64(static_cast<std::uint64_t>(NowMs()) ^
                        reinterpret_cast<std::uintptr_t>(buf)),
    };
    auto* out = static_cast<std::uint8_t*>(buf);
    for (std::size_t i = 0; i < len; ++i) {
        if (i % 8 == 0) {
            const std::uint64_t v = engine[0]() ^ engine[1]();
            std::memcpy(out + i, &v, (len - i < 8) ? (len - i) : 8);
        }
    }
}

#if defined(__linux__) || defined(__ANDROID__)
bool ReadUrandom(void* buf, std::size_t len)
{
    const int fd = ::open("/dev/urandom", O_RDONLY);
    if (fd < 0) return false;
    std::size_t got = 0;
    auto* out = static_cast<std::uint8_t*>(buf);
    while (got < len) {
        const ssize_t n = ::read(fd, out + got, len - got);
        if (n <= 0) break;
        got += static_cast<std::size_t>(n);
    }
    ::close(fd);
    return got == len;
}
#endif

}  // namespace

long long NowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

bool FillRandom(void* buf, std::size_t len)
{
    if (buf == nullptr || len == 0) return true;

#if defined(_WIN32)
    const NTSTATUS status = ::BCryptGenRandom(
        nullptr, static_cast<PUCHAR>(buf), static_cast<ULONG>(len),
        BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (status == 0) return true;
#elif defined(__linux__) || defined(__ANDROID__)
    auto* out = static_cast<std::uint8_t*>(buf);
#if defined(__linux__) && !defined(__ANDROID__)
    std::size_t got = 0;
    while (got < len) {
        const ssize_t n = ::getrandom(out + got, len - got, 0);
        if (n <= 0) break;
        got += static_cast<std::size_t>(n);
    }
    if (got == len) return true;
#else
    (void)out;
#endif
    if (ReadUrandom(buf, len)) return true;
#endif

    WeakMix(buf, len);
    return false;
}

std::uint64_t RandomU64()
{
    std::uint64_t v = 0;
    FillRandom(&v, sizeof(v));
    return v;
}

}  // namespace util
}  // namespace lopperelay
