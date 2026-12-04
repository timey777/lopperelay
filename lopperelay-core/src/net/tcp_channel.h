#pragma once
// TCP 通道：IByteChannel 的真实实现（适配器）。
//
// 两件事：
//   TcpConnect  —— 拨号，拿回一条 IByteChannel
//   TcpAcceptor —— 监听 + 接受，每个进来的连接也是一条 IByteChannel
//
// 非阻塞只做到"带超时的阻塞"这一层：握手和传输都是短连接，
// 用 epoll / IOCP 的复杂度换不来什么。

#include <memory>
#include <string>

#include "net/byte_channel.h"
#include "net/socket_platform.h"

namespace lopperelay {
namespace net {

class TcpChannel : public IByteChannel {
public:
    explicit TcpChannel(SocketHandle socket);
    ~TcpChannel() override;

    bool ReadExact(void* dst, std::size_t len, int timeoutMs) override;
    bool WaitReadable(int timeoutMs) override;
    bool WriteAll(const void* src, std::size_t len) override;
    void Close() override;
    bool open() const override { return socket_ != kInvalidSocket; }

private:
    SocketHandle socket_ = kInvalidSocket;
};

std::unique_ptr<IByteChannel> TcpConnect(const std::string& host, int port, int timeoutMs);

class TcpAcceptor {
public:
    TcpAcceptor() = default;
    ~TcpAcceptor();

    TcpAcceptor(const TcpAcceptor&) = delete;
    TcpAcceptor& operator=(const TcpAcceptor&) = delete;

    // port 传 0 = 让系统分配，起来后用 port() 读实际端口
    bool Listen(int port, const std::string& bindHost = "0.0.0.0");
    int  port() const { return port_; }

    // 最多等 timeoutMs；没人连进来返回 nullptr
    std::unique_ptr<IByteChannel> Accept(int timeoutMs);

    void Close();

private:
    SocketHandle socket_ = kInvalidSocket;
    int          port_ = 0;
};

}  // namespace net
}  // namespace lopperelay
