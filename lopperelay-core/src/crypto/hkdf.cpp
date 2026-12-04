#include "crypto/hkdf.h"

#include <cstring>

#include "crypto/sha256.h"

namespace lopperelay {
namespace crypto {

void HkdfSha256(const void* ikm, std::size_t ikmLen,
                const void* salt, std::size_t saltLen,
                const void* info, std::size_t infoLen,
                std::uint8_t* out, std::size_t outLen)
{
    if (out == nullptr || outLen == 0) return;

    // extract：没有 salt 时按 RFC 用全零
    static const std::uint8_t kZeroSalt[32] = {0};
    std::uint8_t prk[32];
    if (salt == nullptr || saltLen == 0) {
        HmacSha256(kZeroSalt, sizeof(kZeroSalt), ikm, ikmLen, prk);
    } else {
        HmacSha256(salt, saltLen, ikm, ikmLen, prk);
    }

    // expand：T(i) = HMAC(PRK, T(i-1) | info | i)
    std::uint8_t t[32];
    std::size_t tLen = 0;
    std::size_t written = 0;
    std::uint8_t counter = 1;

    while (written < outLen) {
        std::uint8_t buffer[32 + 256 + 1];
        std::size_t used = 0;
        if (tLen > 0) {
            std::memcpy(buffer, t, tLen);
            used += tLen;
        }
        const std::size_t takeInfo = (info == nullptr) ? 0 : infoLen;
        if (takeInfo > 0) {
            if (takeInfo > 256) return;  // 只支持短的 info 标签，超过就是调用方写错了
            std::memcpy(buffer + used, info, takeInfo);
            used += takeInfo;
        }
        buffer[used++] = counter++;

        HmacSha256(prk, sizeof(prk), buffer, used, t);
        tLen = sizeof(t);

        const std::size_t take = (outLen - written < sizeof(t)) ? (outLen - written) : sizeof(t);
        std::memcpy(out + written, t, take);
        written += take;
    }

    Wipe(prk, sizeof(prk));
    Wipe(t, sizeof(t));
}

}  // namespace crypto
}  // namespace lopperelay
