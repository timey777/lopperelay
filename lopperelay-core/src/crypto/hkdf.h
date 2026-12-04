#pragma once
// HKDF-SHA256（RFC 5869）：把"握手时算出来的共享值"摊成会话密钥。
//
// extract 把任意长度的原料压成定长 PRK，expand 再按 info 标签拉出多把互不相关的钥匙：
//
//   HKDF(authKey, salt=nonceA||nonceB, info="lopperelay-session-v1") → 128 字节
//     ├─ [0,32)   拨号方发送密钥
//     ├─ [32,64)  拨号方发送 MAC 密钥
//     ├─ [64,96)  监听方发送密钥
//     └─ [96,128) 监听方发送 MAC 密钥

#include <cstddef>
#include <cstdint>

namespace lopperelay {
namespace crypto {

void HkdfSha256(const void* ikm, std::size_t ikmLen,
                const void* salt, std::size_t saltLen,
                const void* info, std::size_t infoLen,
                std::uint8_t* out, std::size_t outLen);

}  // namespace crypto
}  // namespace lopperelay
