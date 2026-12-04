#include "bench.h"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "crypto/chacha20.h"
#include "crypto/seal.h"
#include "crypto/sha256.h"
#include "link/secure_channel.h"
#include "net/tcp_channel.h"

namespace lopperelay {
namespace {

constexpr std::size_t kTotal = 64u * 1024 * 1024;   // 每次量 64 MiB

double ElapsedSec(const std::chrono::steady_clock::time_point& from)
{
    const auto to = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(to - from).count();
}

std::string Line(const char* label, double seconds, std::size_t bytes)
{
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    char buf[160];
    std::snprintf(buf, sizeof(buf), "%-22s %7.1f MB/s  (%6.2f s / %d MiB)", label,
                  mb / (seconds > 0.0 ? seconds : 1e-9), seconds,
                  static_cast<int>(mb));
    return buf;
}

// 一块可复用的数据（不求随机性，只求不可压缩/不全是 0，避免被优化掉）
std::vector<std::uint8_t> Pattern(std::size_t size)
{
    std::vector<std::uint8_t> data(size);
    std::uint32_t x = 12345;
    for (std::size_t i = 0; i < size; ++i) {
        x = x * 1664525u + 1013904223u;
        data[i] = static_cast<std::uint8_t>(x >> 24);
    }
    return data;
}

}  // namespace

std::string RunBenchmark()
{
    std::string out;
    std::uint8_t key[64] = {7, 1, 4};

    const std::vector<std::uint8_t> data = Pattern(kTotal);
    const std::vector<std::uint8_t> sink(kTotal);

    // 1) SHA-256 流式
    {
        crypto::Sha256Stream hash;
        std::uint8_t digest[32];
        const auto t0 = std::chrono::steady_clock::now();
        hash.Update(data.data(), data.size());
        hash.Final(digest);
        out += Line("sha256", ElapsedSec(t0), data.size());
        out += "\n";
    }

    // 2) ChaCha20
    {
        std::vector<std::uint8_t> buf(kTotal);
        std::uint8_t nonce[12] = {0};
        const auto t0 = std::chrono::steady_clock::now();
        crypto::ChaCha20Xor(key, nonce, 0, data.data(), buf.data(), buf.size());
        out += Line("chacha20", ElapsedSec(t0), buf.size());
        out += "\n";
    }

    // 3) 封装（加密 + HMAC，32 KiB 一片，和会话层一样）
    {
        crypto::ChaCha20HmacSeal seal;
        std::string sealed;
        std::uint64_t seq = 0;
        const auto t0 = std::chrono::steady_clock::now();
        std::size_t offset = 0;
        while (offset < data.size()) {
            const std::size_t take = std::min<std::size_t>(32u * 1024, data.size() - offset);
            seal.Seal(key, seq++, data.data() + offset, take, &sealed);
            offset += take;
        }
        out += Line("seal (32 KiB 片)", ElapsedSec(t0), data.size());
        out += "\n";
    }

    // 4) 回环 TCP：裸字节流 vs 加了加密层。
    //    两者之差就是"我们自己代码"的开销，剩下的才是加密的账。
    for (int pass = 0; pass < 2; ++pass) {
        const bool secure = (pass == 1);
        net::TcpAcceptor acceptor;
        if (!acceptor.Listen(0, "127.0.0.1")) {
            out += "loopback        监听失败\n";
            continue;
        }

        std::size_t received = 0;
        std::thread reader([&] {
            std::unique_ptr<net::IByteChannel> conn = acceptor.Accept(2000);
            if (!conn) return;
            std::vector<std::uint8_t> buf(64 * 1024);
            while (received < data.size()) {
                const std::size_t want = std::min<std::size_t>(buf.size(), data.size() - received);
                if (!conn->ReadExact(buf.data(), want, 3000)) break;
                received += want;
            }
        });

        std::unique_ptr<net::IByteChannel> raw =
            net::TcpConnect("127.0.0.1", acceptor.port(), 2000);
        if (raw) {
            std::shared_ptr<crypto::ISeal> seal = std::make_shared<crypto::ChaCha20HmacSeal>();
            net::IByteChannel* channel = raw.get();
            std::unique_ptr<link::SecureChannel> secured;
            if (secure) {
                secured.reset(new link::SecureChannel(std::move(raw), key, key, seal));
                channel = secured.get();
            }
            const auto t0 = std::chrono::steady_clock::now();
            std::size_t offset = 0;
            while (offset < data.size()) {
                const std::size_t take = std::min<std::size_t>(64 * 1024, data.size() - offset);
                if (!channel->WriteAll(data.data() + offset, take)) break;
                offset += take;
            }
            const double seconds = ElapsedSec(t0);
            out += Line(secure ? "loopback + 加密" : "loopback 裸", seconds, offset);
            out += "\n";
            channel->Close();
        }
        reader.join();
        acceptor.Close();
    }

    (void)sink;
    return out;
}

}  // namespace lopperelay
