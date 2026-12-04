#include "net/tcp_channel.h"

#include <cstring>
#include <string>

#if !defined(_WIN32)
#  include <fcntl.h>
#endif

namespace lopperelay {
namespace net {
namespace {

bool SelectReadable(SocketHandle s, int timeoutMs)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval tv;
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
#if defined(_WIN32)
    const int n = ::select(0, &set, nullptr, nullptr, &tv);
#else
    const int n = ::select(static_cast<int>(s) + 1, &set, nullptr, nullptr, &tv);
#endif
    return n > 0;
}

bool SelectWritable(SocketHandle s, int timeoutMs)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval tv;
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
#if defined(_WIN32)
    const int n = ::select(0, nullptr, &set, nullptr, &tv);
#else
    const int n = ::select(static_cast<int>(s) + 1, nullptr, &set, nullptr, &tv);
#endif
    return n > 0;
}

bool SetNonBlocking(SocketHandle s, bool on)
{
#if defined(_WIN32)
    u_long mode = on ? 1 : 0;
    return ::ioctlsocket(s, FIONBIO, &mode) == 0;
#else
    const int flags = ::fcntl(s, F_GETFL, 0);
    if (flags < 0) return false;
    return ::fcntl(s, F_SETFL, on ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK)) == 0;
#endif
}

SocketHandle ConnectWithTimeout(const sockaddr* addr, int addrLen, int timeoutMs)
{
    SocketHandle s = ::socket(addr->sa_family, SOCK_STREAM, IPPROTO_TCP);
    if (s == kInvalidSocket) return kInvalidSocket;

    bool connected = false;
    if (SetNonBlocking(s, true)) {
        const int rc = ::connect(s, addr, addrLen);
        if (rc == 0) {
            connected = true;
        } else if (SelectWritable(s, timeoutMs)) {
            int err = -1;
#if defined(_WIN32)
            int len = sizeof(err);
#else
            socklen_t len = sizeof(err);
#endif
            if (::getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len) == 0) {
                connected = (err == 0);
            }
        }
        SetNonBlocking(s, false);
    }

    if (!connected) {
        CloseSocket(s);
        return kInvalidSocket;
    }

    int yes = 1;
    ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof(yes));
    // 保活：对端断电时也让这个 socket 自己报错（不然只能等发现层过期）
    EnableKeepAlive(s);
    return s;
}

}  // namespace

// ───────────────────────────── TcpChannel ─────────────────────────────

TcpChannel::TcpChannel(SocketHandle socket)
    : socket_(socket)
{
    SetRecvTimeoutMs(socket_, 15000);
    SetSendTimeoutMs(socket_, 15000);
}

TcpChannel::~TcpChannel()
{
    Close();
}

bool TcpChannel::ReadExact(void* dst, std::size_t len, int timeoutMs)
{
    if (dst == nullptr) return false;
    auto* out = static_cast<std::uint8_t*>(dst);

    std::size_t got = 0;
    while (got < len) {
        if (socket_ == kInvalidSocket) return false;
        if (!SelectReadable(socket_, timeoutMs)) return false;

        const int n = static_cast<int>(
            ::recv(socket_, reinterpret_cast<char*>(out + got),
                   static_cast<int>(len - got), 0));
        if (n <= 0) return false;  // 0 = 对端关了；<0 = 出错
        got += static_cast<std::size_t>(n);
    }
    return true;
}

bool TcpChannel::WaitReadable(int timeoutMs)
{
    if (socket_ == kInvalidSocket) return false;
    return SelectReadable(socket_, timeoutMs);
}

bool TcpChannel::WriteAll(const void* src, std::size_t len)
{
    if (src == nullptr) return len == 0;
    const auto* in = static_cast<const std::uint8_t*>(src);

#if defined(MSG_NOSIGNAL)
    const int flags = MSG_NOSIGNAL;  // 别让对端断开把进程打成 SIGPIPE
#else
    const int flags = 0;
#endif

    std::size_t sent = 0;
    while (sent < len) {
        if (socket_ == kInvalidSocket) return false;
        const int n = static_cast<int>(
            ::send(socket_, reinterpret_cast<const char*>(in + sent),
                   static_cast<int>(len - sent), flags));
        if (n <= 0) return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

void TcpChannel::Close()
{
    if (socket_ == kInvalidSocket) return;
    ::shutdown(socket_, 2);
    CloseSocket(socket_);
    socket_ = kInvalidSocket;
}

// ───────────────────────────── 拨号 ─────────────────────────────

std::unique_ptr<IByteChannel> TcpConnect(const std::string& host, int port, int timeoutMs)
{
    if (!NetInit() || host.empty() || port <= 0) return nullptr;

    addrinfo hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* list = nullptr;
    const std::string service = std::to_string(port);
    if (::getaddrinfo(host.c_str(), service.c_str(), &hints, &list) != 0) return nullptr;

    std::unique_ptr<IByteChannel> channel;
    for (addrinfo* it = list; it != nullptr; it = it->ai_next) {
        const SocketHandle s = ConnectWithTimeout(it->ai_addr,
                                                  static_cast<int>(it->ai_addrlen), timeoutMs);
        if (s != kInvalidSocket) {
            channel.reset(new TcpChannel(s));
            break;
        }
    }
    ::freeaddrinfo(list);
    return channel;
}

// ───────────────────────────── 监听 ─────────────────────────────

TcpAcceptor::~TcpAcceptor()
{
    Close();
}

bool TcpAcceptor::Listen(int port, const std::string& bindHost)
{
    if (!NetInit()) return false;
    Close();

    socket_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socket_ == kInvalidSocket) return false;

    int yes = 1;
    ::setsockopt(socket_, SOL_SOCKET, SO_REUSEADDR,
                 reinterpret_cast<const char*>(&yes), sizeof(yes));

    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<unsigned short>(port));
    addr.sin_addr.s_addr = bindHost.empty() ? htonl(INADDR_ANY) : ::inet_addr(bindHost.c_str());

    if (::bind(socket_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        Close();
        return false;
    }
    if (::listen(socket_, 8) != 0) {
        Close();
        return false;
    }

    // port 传 0 时端口是系统挑的，读回来告诉别人
    sockaddr_in bound;
#if defined(_WIN32)
    int boundLen = sizeof(bound);
#else
    socklen_t boundLen = sizeof(bound);
#endif
    std::memset(&bound, 0, sizeof(bound));
    if (::getsockname(socket_, reinterpret_cast<sockaddr*>(&bound), &boundLen) == 0) {
        port_ = ntohs(bound.sin_port);
    } else {
        port_ = port;
    }
    return true;
}

std::unique_ptr<IByteChannel> TcpAcceptor::Accept(int timeoutMs)
{
    if (socket_ == kInvalidSocket) return nullptr;
    if (!SelectReadable(socket_, timeoutMs)) return nullptr;

    sockaddr_in peer;
#if defined(_WIN32)
    int peerLen = sizeof(peer);
#else
    socklen_t peerLen = sizeof(peer);
#endif
    std::memset(&peer, 0, sizeof(peer));
    const SocketHandle client = ::accept(socket_, reinterpret_cast<sockaddr*>(&peer), &peerLen);
    if (client == kInvalidSocket) return nullptr;

    int yes = 1;
    ::setsockopt(client, IPPROTO_TCP, TCP_NODELAY,
                 reinterpret_cast<const char*>(&yes), sizeof(yes));
    EnableKeepAlive(client);   // 和拨号侧一样：断线要能自己报出来
    return std::unique_ptr<IByteChannel>(new TcpChannel(client));
}

void TcpAcceptor::Close()
{
    if (socket_ == kInvalidSocket) return;
    CloseSocket(socket_);
    socket_ = kInvalidSocket;
    port_ = 0;
}

}  // namespace net
}  // namespace lopperelay
