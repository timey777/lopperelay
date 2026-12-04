#pragma once
// 字节通道（桥接模式的那座"桥"）。
//
// 握手、会话、文件传输都只认这一层，不认 socket：
//
//   IByteChannel
//     ├── TcpChannel     真的 TCP（net/tcp_channel.h）
//     ├── MemoryChannel  一对内存管道（本文件，自检用）
//     └── SecureChannel  装饰器：加解密 + 防重放（link/secure_channel.h）
//
// 好处很直接：握手协议可以在一根内存管道上跑完整流程，
// 自检不用开端口、不用等网络，也就不会 flaky。
//
// 帧格式（大端）：[长度 4 字节][负载 ...]，长度只算负载。
// 负载上限 kMaxFrameSize，防止对端用"长度 4GB"把内存撑爆。

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>

namespace lopperelay {
namespace net {

constexpr std::size_t kMaxFrameSize = 1u << 20;  // 1 MiB

class IByteChannel {
public:
    virtual ~IByteChannel() {}

    // 读满 len 字节。超时或对端关闭返回 false（不区分，调用方一律当断开）。
    virtual bool ReadExact(void* dst, std::size_t len, int timeoutMs) = 0;

    // 有没有数据可读（不消耗字节，最多等 timeoutMs）。
    //
    // 为什么需要它：ReadExact 把"超时"和"断线"都报成 false，而接收线程必须分清这两件事——
    // 空闲 200 ms 不该判定连接已死，但真断线了也不能傻等。先问一句"有东西吗"，
    // 有再去读整帧，就不会在半帧中间超时导致流失步。
    virtual bool WaitReadable(int timeoutMs) = 0;

    // 写满 len 字节。失败返回 false，通道应视为不可用。
    virtual bool WriteAll(const void* src, std::size_t len) = 0;

    // 主动关闭。可重复调用。
    virtual void Close() = 0;

    virtual bool open() const = 0;
};

// ── 帧读写：所有上层消息都走这两个函数 ──
bool WriteFrame(IByteChannel& channel, const std::string& payload);
bool ReadFrame(IByteChannel& channel, std::string* payload, int timeoutMs);

// ── 内存管道：一对儿互相连通的通道 ──
// 写进 a 的字节从 b 读出来，反之亦然。带超时，行为对齐 socket。
class MemoryChannel : public IByteChannel {
public:
    static void MakePair(MemoryChannel** a, MemoryChannel** b);

    bool ReadExact(void* dst, std::size_t len, int timeoutMs) override;
    bool WaitReadable(int timeoutMs) override;
    bool WriteAll(const void* src, std::size_t len) override;
    void Close() override;
    bool open() const override { return open_; }

    // 自检用：看看对面还没读走的字节数
    std::size_t pending() const;

private:
    struct Pipe {
        std::deque<std::uint8_t> data;
        std::mutex               mu;
        std::condition_variable  cv;
        bool                     closed = false;
    };

    MemoryChannel(std::shared_ptr<Pipe> in, std::shared_ptr<Pipe> out)
        : in_(std::move(in)), out_(std::move(out)) {}

    std::shared_ptr<Pipe> in_;
    std::shared_ptr<Pipe> out_;
    bool                  open_ = true;
};

}  // namespace net
}  // namespace lopperelay
