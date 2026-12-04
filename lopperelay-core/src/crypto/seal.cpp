#include "crypto/seal.h"

#include <cstring>

#include "crypto/chacha20.h"
#include "crypto/sha256.h"

namespace lopperelay {
namespace crypto {
namespace {

void StoreBE64(std::uint8_t* p, std::uint64_t v)
{
    for (int i = 7; i >= 0; --i) {
        p[i] = static_cast<std::uint8_t>(v);
        v >>= 8;
    }
}

std::uint64_t LoadBE64(const std::uint8_t* p)
{
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v = (v << 8) | p[i];
    return v;
}

// nonce = 4 字节零 + 8 字节序号。序号唯一 → nonce 唯一。
void MakeNonce(std::uint64_t seq, std::uint8_t nonce[12])
{
    std::memset(nonce, 0, 4);
    StoreBE64(nonce + 4, seq);
}

// 定长比较，不提前退出：防止用比较耗时反推校验值
bool ConstantTimeEqual(const std::uint8_t* a, const std::uint8_t* b, std::size_t len)
{
    std::uint8_t diff = 0;
    for (std::size_t i = 0; i < len; ++i) diff |= static_cast<std::uint8_t>(a[i] ^ b[i]);
    return diff == 0;
}

}  // namespace

bool ChaCha20HmacSeal::Seal(const std::uint8_t* key, std::uint64_t seq,
                            const void* plain, std::size_t len, std::string* out) const
{
    if (key == nullptr || out == nullptr) return false;
    if (len > 0 && plain == nullptr) return false;

    out->assign(ISeal::kSeqLen + len + ISeal::kTagLen, '\0');
    auto* base = reinterpret_cast<std::uint8_t*>(&(*out)[0]);

    StoreBE64(base, seq);
    if (len > 0) {
        std::uint8_t nonce[12];
        MakeNonce(seq, nonce);
        ChaCha20Xor(key, nonce, 0, static_cast<const std::uint8_t*>(plain),
                    base + ISeal::kSeqLen, len);
        Wipe(nonce, sizeof(nonce));
    }

    // 加密后校验：MAC 覆盖序号和密文，密文被改动一个字节就通不过
    std::uint8_t tag[32];
    HmacSha256(key + 32, 32, base, ISeal::kSeqLen + len, tag);
    std::memcpy(base + ISeal::kSeqLen + len, tag, sizeof(tag));
    Wipe(tag, sizeof(tag));
    return true;
}

bool ChaCha20HmacSeal::Open(const std::uint8_t* key, std::uint64_t expectedSeq,
                            const std::string& sealed, std::string* plain) const
{
    if (key == nullptr || plain == nullptr) return false;
    if (sealed.size() < ISeal::kSeqLen + ISeal::kTagLen) return false;

    const auto* base = reinterpret_cast<const std::uint8_t*>(sealed.data());
    const std::size_t bodyLen = sealed.size() - ISeal::kSeqLen - ISeal::kTagLen;

    // 先校验再解密：别把没验证的数据喂给解密路径
    std::uint8_t tag[32];
    HmacSha256(key + 32, 32, base, ISeal::kSeqLen + bodyLen, tag);
    const bool ok = ConstantTimeEqual(tag, base + ISeal::kSeqLen + bodyLen, sizeof(tag));
    Wipe(tag, sizeof(tag));
    if (!ok) return false;

    const std::uint64_t seq = LoadBE64(base);
    if (seq != expectedSeq) return false;  // 重放或者乱序：直接丢

    plain->assign(bodyLen, '\0');
    if (bodyLen > 0) {
        std::uint8_t nonce[12];
        MakeNonce(seq, nonce);
        ChaCha20Xor(key, nonce, 0, base + ISeal::kSeqLen,
                    reinterpret_cast<std::uint8_t*>(&(*plain)[0]), bodyLen);
        Wipe(nonce, sizeof(nonce));
    }
    return true;
}

}  // namespace crypto
}  // namespace lopperelay
