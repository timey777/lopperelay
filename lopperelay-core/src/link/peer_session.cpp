#include "link/peer_session.h"

#include <utility>

#include "net/byte_channel.h"

namespace lopperelay {
namespace link {

SessionChannel::SessionChannel(PeerCard card, std::shared_ptr<net::IByteChannel> channel)
    : card_(std::move(card))
    , channel_(std::move(channel))
{
}

SessionChannel::~SessionChannel()
{
    Close();
}

bool SessionChannel::open() const
{
    return !closed_ && channel_ != nullptr && channel_->open();
}

void SessionChannel::Close()
{
    if (closed_.exchange(true)) return;
    if (channel_) channel_->Close();
}

bool SessionChannel::Send(const std::string& payload)
{
    if (!open()) return false;

    // 整条消息一把锁：SecureChannel 内部会按 32 KiB 切片，切片之间必须连续
    std::lock_guard<std::mutex> lock(sendMu_);
    if (!open()) return false;
    if (!net::WriteFrame(*channel_, payload)) {
        Close();
        return false;
    }
    return true;
}

ReadResult SessionChannel::Receive(std::string* payload, int timeoutMs)
{
    if (payload == nullptr || !open()) return ReadResult::Closed;

    // 先问"有没有东西"，避免在半帧中间超时（那会让后续字节全部错位）
    if (!channel_->WaitReadable(timeoutMs)) {
        return open() ? ReadResult::Timeout : ReadResult::Closed;
    }
    if (!net::ReadFrame(*channel_, payload, 1000)) {
        Close();
        return ReadResult::Closed;
    }
    return ReadResult::Message;
}

// ─────────────────────── 自检用：一对内存会话 ───────────────────────

std::shared_ptr<SessionChannel> MakeMemorySessionPair(
    const PeerCard& selfCard, const PeerCard& peerCard,
    std::shared_ptr<SessionChannel>* other)
{
    net::MemoryChannel* a = nullptr;
    net::MemoryChannel* b = nullptr;
    net::MemoryChannel::MakePair(&a, &b);

    // a 写进 b：把 a 当成"我"，读的也是 a（对端写进 b 的字节从 a 出来）
    auto mine = std::make_shared<SessionChannel>(selfCard, std::shared_ptr<net::IByteChannel>(a));
    auto theirs = std::make_shared<SessionChannel>(peerCard, std::shared_ptr<net::IByteChannel>(b));
    if (other) *other = theirs;
    return mine;
}

}  // namespace link
}  // namespace lopperelay
