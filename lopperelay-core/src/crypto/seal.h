#pragma once
// 认证加密（策略模式）。
//
// 会话层只认这个接口，不认具体算法：
//   ChaCha20HmacSeal  现在的实现：ChaCha20 加密 + HMAC-SHA256 加密后校验
//   （以后要换 AES-GCM 或加硬件加速，加一个实现、改一行构造参数即可）
//
// 一把 64 字节的钥匙分两半：前 32 加密、后 32 校验。加密和校验用同一把钥匙
// 是常见的实现事故，这里从类型上就不给它机会。
//
// 封装后的布局： [序号 8][密文 n][校验 32]
//   · 序号既是 ChaCha20 的 nonce（同一把钥匙下永不重复），也在校验范围里，
//     所以改序号会让校验失败 —— 重放和乱序都挡在这里

#include <cstddef>
#include <cstdint>
#include <string>

namespace lopperelay {
namespace crypto {

class ISeal {
public:
    static constexpr std::size_t kKeyLen  = 64;  // 32 加密 + 32 校验
    static constexpr std::size_t kSeqLen  = 8;
    static constexpr std::size_t kTagLen  = 32;

    virtual ~ISeal() {}

    virtual const char* Name() const = 0;

    // plain 可以是任意内存（含明文常量）；out 里是 [序号|密文|校验]
    virtual bool Seal(const std::uint8_t* key, std::uint64_t seq,
                      const void* plain, std::size_t len, std::string* out) const = 0;

    // 序号对不上、校验失败、长度不对 —— 一律返回 false，不区分原因
    // （区分了就等于告诉攻击者"你只差一点"，没好处）
    virtual bool Open(const std::uint8_t* key, std::uint64_t expectedSeq,
                      const std::string& sealed, std::string* plain) const = 0;
};

class ChaCha20HmacSeal : public ISeal {
public:
    const char* Name() const override { return "ChaCha20+HMAC-SHA256"; }

    bool Seal(const std::uint8_t* key, std::uint64_t seq,
              const void* plain, std::size_t len, std::string* out) const override;

    bool Open(const std::uint8_t* key, std::uint64_t expectedSeq,
              const std::string& sealed, std::string* plain) const override;
};

}  // namespace crypto
}  // namespace lopperelay
