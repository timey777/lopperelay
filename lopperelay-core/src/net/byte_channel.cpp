#include "net/byte_channel.h"

#include <chrono>
#include <memory>

namespace lopperelay {
namespace net {
namespace {

void PutU32(std::uint8_t* p, std::uint32_t v)
{
    p[0] = static_cast<std::uint8_t>(v >> 24);
    p[1] = static_cast<std::uint8_t>(v >> 16);
    p[2] = static_cast<std::uint8_t>(v >> 8);
    p[3] = static_cast<std::uint8_t>(v);
}

std::uint32_t GetU32(const std::uint8_t* p)
{
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) |
           static_cast<std::uint32_t>(p[3]);
}

}  // namespace

bool WriteFrame(IByteChannel& channel, const std::string& payload)
{
    if (payload.size() > kMaxFrameSize) return false;

    std::string buffer(4, '\0');
    PutU32(reinterpret_cast<std::uint8_t*>(&buffer[0]),
           static_cast<std::uint32_t>(payload.size()));
    buffer += payload;
    return channel.WriteAll(buffer.data(), buffer.size());
}

bool ReadFrame(IByteChannel& channel, std::string* payload, int timeoutMs)
{
    if (payload == nullptr) return false;

    std::uint8_t header[4];
    if (!channel.ReadExact(header, sizeof(header), timeoutMs)) return false;
    const std::uint32_t len = GetU32(header);
    if (len > kMaxFrameSize) return false;  // 对端在瞎报长度

    payload->assign(len, '\0');
    if (len == 0) return true;
    return channel.ReadExact(&(*payload)[0], len, timeoutMs);
}

// ───────────────────────────── MemoryChannel ─────────────────────────────

void MemoryChannel::MakePair(MemoryChannel** a, MemoryChannel** b)
{
    auto ab = std::make_shared<Pipe>();  // a 写 / b 读
    auto ba = std::make_shared<Pipe>();  // b 写 / a 读
    *a = new MemoryChannel(ba, ab);
    *b = new MemoryChannel(ab, ba);
}

bool MemoryChannel::ReadExact(void* dst, std::size_t len, int timeoutMs)
{
    if (dst == nullptr) return false;
    auto* out = static_cast<std::uint8_t*>(dst);

    std::unique_lock<std::mutex> lock(in_->mu);
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(timeoutMs < 0 ? 0 : timeoutMs);

    std::size_t got = 0;
    while (got < len) {
        if (!in_->data.empty()) {
            const std::size_t take = (in_->data.size() < len - got) ? in_->data.size() : len - got;
            for (std::size_t i = 0; i < take; ++i) {
                out[got + i] = in_->data.front();
                in_->data.pop_front();
            }
            got += take;
            continue;
        }
        if (in_->closed) return false;  // 对面关了，剩下的读不到
        if (in_->cv.wait_until(lock, deadline) == std::cv_status::timeout && in_->data.empty()) {
            return false;
        }
    }
    return true;
}

bool MemoryChannel::WaitReadable(int timeoutMs)
{
    std::unique_lock<std::mutex> lock(in_->mu);
    if (!in_->data.empty()) return true;
    if (in_->closed) return false;

    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(timeoutMs < 0 ? 0 : timeoutMs);
    in_->cv.wait_until(lock, deadline, [this] { return !in_->data.empty() || in_->closed; });
    return !in_->data.empty();
}

bool MemoryChannel::WriteAll(const void* src, std::size_t len)
{
    if (!open_) return false;
    if (len == 0) return true;

    const auto* in = static_cast<const std::uint8_t*>(src);
    {
        std::lock_guard<std::mutex> lock(out_->mu);
        if (out_->closed) return false;
        out_->data.insert(out_->data.end(), in, in + len);
    }
    out_->cv.notify_all();
    return true;
}

void MemoryChannel::Close()
{
    if (!open_) return;
    open_ = false;
    {
        std::lock_guard<std::mutex> lock(out_->mu);
        out_->closed = true;
    }
    out_->cv.notify_all();
}

std::size_t MemoryChannel::pending() const
{
    std::lock_guard<std::mutex> lock(in_->mu);
    return in_->data.size();
}

}  // namespace net
}  // namespace lopperelay
