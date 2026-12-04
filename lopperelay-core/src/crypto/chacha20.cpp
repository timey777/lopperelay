#include "crypto/chacha20.h"

#include <algorithm>
#include <cstring>

#include "crypto/sha256.h"

namespace lopperelay {
namespace crypto {
namespace {

inline std::uint32_t Rotl(std::uint32_t v, int bits)
{
    return (v << bits) | (v >> (32 - bits));
}

inline std::uint32_t Load32(const std::uint8_t* p)
{
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

inline void Store32(std::uint8_t* p, std::uint32_t v)
{
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
    p[2] = static_cast<std::uint8_t>(v >> 16);
    p[3] = static_cast<std::uint8_t>(v >> 24);
}

inline void QuarterRound(std::uint32_t* s, int a, int b, int c, int d)
{
    s[a] += s[b]; s[d] = Rotl(s[d] ^ s[a], 16);
    s[c] += s[d]; s[b] = Rotl(s[b] ^ s[c], 12);
    s[a] += s[b]; s[d] = Rotl(s[d] ^ s[a], 8);
    s[c] += s[d]; s[b] = Rotl(s[b] ^ s[c], 7);
}

// 一个 64 字节密钥流块
void Block(const std::uint32_t state[16], std::uint8_t out[64])
{
    std::uint32_t x[16];
    std::memcpy(x, state, sizeof(x));

    for (int round = 0; round < 10; ++round) {
        QuarterRound(x, 0, 4, 8, 12);
        QuarterRound(x, 1, 5, 9, 13);
        QuarterRound(x, 2, 6, 10, 14);
        QuarterRound(x, 3, 7, 11, 15);
        QuarterRound(x, 0, 5, 10, 15);
        QuarterRound(x, 1, 6, 11, 12);
        QuarterRound(x, 2, 7, 8, 13);
        QuarterRound(x, 3, 4, 9, 14);
    }

    for (int i = 0; i < 16; ++i) Store32(out + i * 4, x[i] + state[i]);
}

}  // namespace

void ChaCha20Xor(const std::uint8_t key[32], const std::uint8_t nonce[12],
                 std::uint32_t counter, const std::uint8_t* in, std::uint8_t* out,
                 std::size_t len)
{
    if (len == 0) return;

    // 常量 "expand 32-byte k"
    std::uint32_t state[16];
    state[0] = 0x61707865;
    state[1] = 0x3320646e;
    state[2] = 0x79622d32;
    state[3] = 0x6b206574;
    for (int i = 0; i < 8; ++i) state[4 + i] = Load32(key + i * 4);
    state[12] = counter;
    for (int i = 0; i < 3; ++i) state[13 + i] = Load32(nonce + i * 4);

    std::uint8_t stream[64];
    std::size_t offset = 0;
    while (offset < len) {
        Block(state, stream);
        ++state[12];  // 计数器 32 位回绕：单个会话不会跑满 256 GB

        const std::size_t take = std::min<std::size_t>(64, len - offset);
        for (std::size_t i = 0; i < take; ++i) {
            out[offset + i] = static_cast<std::uint8_t>(in[offset + i] ^ stream[i]);
        }
        offset += take;
    }

    Wipe(stream, sizeof(stream));
    Wipe(state, sizeof(state));
}

}  // namespace crypto
}  // namespace lopperelay
