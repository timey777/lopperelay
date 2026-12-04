#pragma once
// 密码学基础件：SHA-256 / HMAC-SHA256 / PBKDF2。
//
// 只做三件事，够用即可：
//   · SHA-256            摘要
//   · HMAC-SHA256        握手签名
//   · PBKDF2-HMAC-SHA256 把用户密码变成「慢」的密钥（挡住离线穷举）
//
// 不引第三方库，因为引擎包里没有 OpenSSL，而这几百行比引依赖便宜。

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace lopperelay {
namespace crypto {

void Sha256(const void* data, std::size_t len, std::uint8_t out[32]);

// 流式 SHA-256：大文件边读边算，不必把整个文件读进内存。
// 用法：Update 若干次 → Final 一次（之后不能再 Update）。
class Sha256Stream {
public:
    Sha256Stream();
    ~Sha256Stream();
    Sha256Stream(const Sha256Stream&) = delete;
    Sha256Stream& operator=(const Sha256Stream&) = delete;

    void Update(const void* data, std::size_t len);
    void Final(std::uint8_t out[32]);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

void HmacSha256(const void* key, std::size_t keyLen,
                const void* msg, std::size_t msgLen,
                std::uint8_t out[32]);

// RFC 8018。outLen <= 32 时只算一轮；大于 32 会自动分块。
// iterations 建议 >= 100000（见 identity.cpp 的说明）。
void Pbkdf2Sha256(const std::string& password, const std::string& salt,
                  int iterations, std::uint8_t* out, std::size_t outLen);

std::string ToHex(const std::uint8_t* data, std::size_t len);

// ToHex 的逆操作。长度不够或出现非 hex 字符时返回 false，失败时 out 内容未定义。
bool FromHex(const std::string& hex, std::uint8_t* out, std::size_t outLen);

// Crockford Base32：去掉 I / L / O / U，肉眼核对时不会看错。
std::string ToBase32(const std::uint8_t* data, std::size_t len);

// 把一段内存抹零（放密钥的地方用完就清）
void Wipe(void* data, std::size_t len);

}  // namespace crypto
}  // namespace lopperelay
