#pragma once
// ChaCha20 流密码（RFC 8439）。
//
// 只实现流密码本体，认证由 crypto/seal.h 用 HMAC 做（加密后 MAC）。
// 不自己写 Poly1305 的原因：26 位分段乘法的实现容易出边界错误，
// 而 ChaCha20 + HMAC-SHA256（EtM）是同样被认可的组合，安全性质不打折，
// 代码量还少一半，出错面小。

#include <cstddef>
#include <cstdint>

namespace lopperelay {
namespace crypto {

// 把 in 与密钥流异或写进 out（in 与 out 可以同一块内存）。len 任意。
void ChaCha20Xor(const std::uint8_t key[32], const std::uint8_t nonce[12],
                 std::uint32_t counter, const std::uint8_t* in, std::uint8_t* out,
                 std::size_t len);

}  // namespace crypto
}  // namespace lopperelay
