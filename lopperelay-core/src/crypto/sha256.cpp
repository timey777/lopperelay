#include "crypto/sha256.h"

#include <cstring>
#include <vector>

namespace lopperelay {
namespace crypto {
namespace {

// FIPS 180-4 的 64 个轮常量
const std::uint32_t kK[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
    0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
    0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
    0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

inline std::uint32_t Rotr(std::uint32_t x, int n)
{
    return (x >> n) | (x << (32 - n));
}

struct Ctx {
    std::uint32_t state[8];
    std::uint64_t bitLen;
    std::uint8_t  buf[64];
    std::size_t   bufLen;
};

void Transform(std::uint32_t state[8], const std::uint8_t block[64])
{
    std::uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = (static_cast<std::uint32_t>(block[i * 4 + 0]) << 24) |
               (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
               (static_cast<std::uint32_t>(block[i * 4 + 3]));
    }
    for (int i = 16; i < 64; ++i) {
        const std::uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const std::uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    std::uint32_t e = state[4], f = state[5], g = state[6], h = state[7];

    for (int i = 0; i < 64; ++i) {
        const std::uint32_t S1 = Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25);
        const std::uint32_t ch = (e & f) ^ (~e & g);
        const std::uint32_t t1 = h + S1 + ch + kK[i] + w[i];
        const std::uint32_t S0 = Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22);
        const std::uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t t2 = S0 + mj;

        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }

    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

void CtxInit(Ctx& c)
{
    c.state[0] = 0x6a09e667u; c.state[1] = 0xbb67ae85u;
    c.state[2] = 0x3c6ef372u; c.state[3] = 0xa54ff53au;
    c.state[4] = 0x510e527fu; c.state[5] = 0x9b05688cu;
    c.state[6] = 0x1f83d9abu; c.state[7] = 0x5be0cd19u;
    c.bitLen = 0;
    c.bufLen = 0;
}

void CtxUpdate(Ctx& c, const std::uint8_t* p, std::size_t len)
{
    c.bitLen += static_cast<std::uint64_t>(len) * 8u;
    while (len > 0) {
        std::size_t take = 64 - c.bufLen;
        if (take > len) take = len;
        std::memcpy(c.buf + c.bufLen, p, take);
        c.bufLen += take;
        p += take;
        len -= take;
        if (c.bufLen == 64) {
            Transform(c.state, c.buf);
            c.bufLen = 0;
        }
    }
}

void CtxFinal(Ctx& c, std::uint8_t out[32])
{
    const std::uint64_t bits = c.bitLen;

    c.buf[c.bufLen++] = 0x80;
    if (c.bufLen > 56) {
        while (c.bufLen < 64) c.buf[c.bufLen++] = 0;
        Transform(c.state, c.buf);
        c.bufLen = 0;
    }
    while (c.bufLen < 56) c.buf[c.bufLen++] = 0;
    for (int i = 7; i >= 0; --i) {
        c.buf[c.bufLen++] = static_cast<std::uint8_t>(bits >> (i * 8));
    }
    Transform(c.state, c.buf);

    for (int i = 0; i < 8; ++i) {
        out[i * 4 + 0] = static_cast<std::uint8_t>(c.state[i] >> 24);
        out[i * 4 + 1] = static_cast<std::uint8_t>(c.state[i] >> 16);
        out[i * 4 + 2] = static_cast<std::uint8_t>(c.state[i] >> 8);
        out[i * 4 + 3] = static_cast<std::uint8_t>(c.state[i]);
    }
}

}  // namespace

struct Sha256Stream::Impl {
    Ctx ctx;
};

Sha256Stream::Sha256Stream()
    : impl_(new Impl())
{
    CtxInit(impl_->ctx);
}

Sha256Stream::~Sha256Stream() = default;

void Sha256Stream::Update(const void* data, std::size_t len)
{
    if (len == 0) return;
    CtxUpdate(impl_->ctx, static_cast<const std::uint8_t*>(data), len);
}

void Sha256Stream::Final(std::uint8_t out[32])
{
    CtxFinal(impl_->ctx, out);
}

void Sha256(const void* data, std::size_t len, std::uint8_t out[32])
{
    Ctx c;
    CtxInit(c);
    CtxUpdate(c, static_cast<const std::uint8_t*>(data), len);
    CtxFinal(c, out);
    Wipe(&c, sizeof(c));
}

void HmacSha256(const void* key, std::size_t keyLen,
                const void* msg, std::size_t msgLen,
                std::uint8_t out[32])
{
    const std::uint8_t* k = static_cast<const std::uint8_t*>(key);

    std::uint8_t block[64];
    std::memset(block, 0, sizeof(block));
    if (keyLen > 64) {
        Sha256(k, keyLen, block);          // 长 key 先摘要成 32 字节
    } else if (keyLen > 0) {
        std::memcpy(block, k, keyLen);
    }

    std::uint8_t ipad[64];
    std::uint8_t opad[64];
    for (int i = 0; i < 64; ++i) {
        ipad[i] = static_cast<std::uint8_t>(block[i] ^ 0x36);
        opad[i] = static_cast<std::uint8_t>(block[i] ^ 0x5c);
    }

    Ctx c;
    std::uint8_t inner[32];

    CtxInit(c);
    CtxUpdate(c, ipad, 64);
    CtxUpdate(c, static_cast<const std::uint8_t*>(msg), msgLen);
    CtxFinal(c, inner);

    CtxInit(c);
    CtxUpdate(c, opad, 64);
    CtxUpdate(c, inner, 32);
    CtxFinal(c, out);

    Wipe(block, sizeof(block));
    Wipe(ipad, sizeof(ipad));
    Wipe(opad, sizeof(opad));
    Wipe(inner, sizeof(inner));
    Wipe(&c, sizeof(c));
}

void Pbkdf2Sha256(const std::string& password, const std::string& salt,
                  int iterations, std::uint8_t* out, std::size_t outLen)
{
    if (out == nullptr || outLen == 0) return;
    if (iterations < 1) iterations = 1;

    const std::uint8_t* pwd = reinterpret_cast<const std::uint8_t*>(password.data());
    const std::size_t pwdLen = password.size();

    std::vector<std::uint8_t> block;
    block.reserve(salt.size() + 4);

    const std::size_t blocks = (outLen + 31) / 32;
    for (std::size_t b = 1; b <= blocks; ++b) {
        block.assign(salt.begin(), salt.end());
        block.push_back(static_cast<std::uint8_t>(b >> 24));
        block.push_back(static_cast<std::uint8_t>(b >> 16));
        block.push_back(static_cast<std::uint8_t>(b >> 8));
        block.push_back(static_cast<std::uint8_t>(b));

        std::uint8_t u[32];
        std::uint8_t t[32];
        std::uint8_t tmp[32];

        HmacSha256(pwd, pwdLen, block.data(), block.size(), u);
        std::memcpy(t, u, 32);

        for (int i = 1; i < iterations; ++i) {
            // 先算到 tmp 再拷回 u：HmacSha256 不允许输入输出同址
            HmacSha256(pwd, pwdLen, u, 32, tmp);
            std::memcpy(u, tmp, 32);
            for (int j = 0; j < 32; ++j) t[j] ^= u[j];
        }

        const std::size_t off = (b - 1) * 32;
        const std::size_t n = (outLen - off < 32) ? (outLen - off) : 32;
        std::memcpy(out + off, t, n);

        Wipe(u, sizeof(u));
        Wipe(t, sizeof(t));
        Wipe(tmp, sizeof(tmp));
    }
}

std::string ToHex(const std::uint8_t* data, std::size_t len)
{
    static const char* kHex = "0123456789abcdef";
    std::string r;
    r.reserve(len * 2);
    for (std::size_t i = 0; i < len; ++i) {
        r.push_back(kHex[data[i] >> 4]);
        r.push_back(kHex[data[i] & 0x0f]);
    }
    return r;
}

bool FromHex(const std::string& hex, std::uint8_t* out, std::size_t outLen)
{
    if (hex.size() != outLen * 2) return false;
    auto val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < outLen; ++i) {
        const int hi = val(hex[i * 2]);
        const int lo = val(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return true;
}

std::string ToBase32(const std::uint8_t* data, std::size_t len)
{
    static const char* kAlphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    std::string r;
    r.reserve((len * 8 + 4) / 5);

    std::uint32_t acc = 0;
    int bits = 0;
    for (std::size_t i = 0; i < len; ++i) {
        acc = (acc << 8) | data[i];
        bits += 8;
        while (bits >= 5) {
            r.push_back(kAlphabet[(acc >> (bits - 5)) & 0x1f]);
            bits -= 5;
        }
    }
    if (bits > 0) {
        r.push_back(kAlphabet[(acc << (5 - bits)) & 0x1f]);
    }
    return r;
}

void Wipe(void* data, std::size_t len)
{
    if (data == nullptr || len == 0) return;
    volatile std::uint8_t* p = static_cast<volatile std::uint8_t*>(data);
    while (len-- > 0) *p++ = 0;
}

}  // namespace crypto
}  // namespace lopperelay
