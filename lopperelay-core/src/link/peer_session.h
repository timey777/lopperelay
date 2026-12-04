#pragma once
// 会话端口：一条已经认证过的、可以并发写的双向消息管道。
//
// 为什么要再包一层（SecureChannel 外面）：
//
//   1. **并发安全**。SecureChannel 每次 WriteAll 会按 32 KiB 切片、给每片单独编号加密，
//      两个线程同时写会让切片交错，接收端拼出来的就是垃圾。这里用一把写锁保证
//      "一条消息 = 连续的一段密文帧"。
//   2. **分清超时和断线**。Receive 返回三态（有消息 / 暂时没有 / 断了），
//      接收线程才能"空闲就继续等、断了就退出"，不会把安静误判成掉线。
//   3. **抽象**。传输层只认 IPeerSession，不认识 TCP、握手、密钥。
//      自检里换成内存管道造出来的会话，传输逻辑不用开端口。
//
// 线程约定：
//   Send       可以被任意多个线程同时调用（内部串行化）
//   Receive    只允许一个读者线程（帧是有序的，多读者没有意义）

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "link/handshake.h"
#include "link/secure_channel.h"

namespace lopperelay {
namespace link {

enum class ReadResult {
    Message,  // 收到一条完整消息
    Timeout,  // 暂时没有（连接还好好的）
    Closed,   // 对端关了、或者通道出错
};

class IPeerSession {
public:
    virtual ~IPeerSession() {}

    virtual const PeerCard& card() const = 0;

    // 发一条完整消息。返回 false = 通道已经不可用。
    virtual bool Send(const std::string& payload) = 0;

    // 收一条消息，最多等 timeoutMs。
    virtual ReadResult Receive(std::string* payload, int timeoutMs) = 0;

    virtual void Close() = 0;
    virtual bool open() const = 0;
};

class SessionChannel : public IPeerSession {
public:
    // channel 通常是 SecureChannel；自检里可以直接塞内存管道（不加密，只验传输逻辑）
    SessionChannel(PeerCard card, std::shared_ptr<net::IByteChannel> channel);
    ~SessionChannel() override;

    const PeerCard& card() const override { return card_; }

    bool Send(const std::string& payload) override;
    ReadResult Receive(std::string* payload, int timeoutMs) override;

    void Close() override;
    bool open() const override;

private:
    PeerCard                          card_;
    std::shared_ptr<net::IByteChannel> channel_;
    std::mutex                     sendMu_;   // 串行化写入：一条消息的密文帧不能被别的消息插进去
    std::atomic<bool>              closed_{false};
};

// 自检/无网络场景：用一对内存管道接出来的会话（不加密，只验传输逻辑）
std::shared_ptr<SessionChannel> MakeMemorySessionPair(
    const PeerCard& selfCard, const PeerCard& peerCard,
    std::shared_ptr<SessionChannel>* other);

}  // namespace link
}  // namespace lopperelay
