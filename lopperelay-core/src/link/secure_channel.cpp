#include "link/secure_channel.h"

#include <algorithm>
#include <cstring>

#include "crypto/sha256.h"  // Wipe

namespace lopperelay {
namespace link {

SecureChannel::SecureChannel(std::unique_ptr<net::IByteChannel> inner,
                             const std::uint8_t* sendKey, const std::uint8_t* recvKey,
                             std::shared_ptr<const crypto::ISeal> seal)
    : inner_(std::move(inner))
    , seal_(seal ? std::move(seal) : std::make_shared<crypto::ChaCha20HmacSeal>())
{
    if (sendKey) std::memcpy(sendKey_, sendKey, sizeof(sendKey_));
    if (recvKey) std::memcpy(recvKey_, recvKey, sizeof(recvKey_));
}

SecureChannel::~SecureChannel()
{
    Close();
    crypto::Wipe(sendKey_, sizeof(sendKey_));
    crypto::Wipe(recvKey_, sizeof(recvKey_));
}

bool SecureChannel::open() const
{
    return open_ && inner_ != nullptr && inner_->open();
}

void SecureChannel::Close()
{
    open_ = false;
    if (inner_) inner_->Close();
}

// 读一整帧、验鉴权、解密、放进缓冲
bool SecureChannel::PullOneFrame(int timeoutMs)
{
    if (inner_ == nullptr) return false;

    std::string sealed;
    if (!net::ReadFrame(*inner_, &sealed, timeoutMs)) {
        open_ = false;
        return false;
    }

    std::string plain;
    if (!seal_->Open(recvKey_, recvSeq_, sealed, &plain)) {
        // 序号不对 / 校验不过：有人改数据、或者两个连接串了。断开，不重试。
        open_ = false;
        return false;
    }
    ++recvSeq_;

    plain_.swap(plain);
    consumed_ = 0;
    return true;
}

bool SecureChannel::ReadExact(void* dst, std::size_t len, int timeoutMs)
{
    if (!open_ || (dst == nullptr && len > 0)) return false;
    auto* out = static_cast<std::uint8_t*>(dst);

    std::size_t got = 0;
    while (got < len) {
        if (consumed_ >= plain_.size()) {
            if (!PullOneFrame(timeoutMs)) return false;
            if (plain_.empty()) continue;  // 空帧，继续等下一帧
        }
        const std::size_t take = std::min(len - got, plain_.size() - consumed_);
        std::memcpy(out + got, plain_.data() + consumed_, take);
        got += take;
        consumed_ += take;
    }
    return true;
}

bool SecureChannel::WaitReadable(int timeoutMs)
{
    if (!open_ || inner_ == nullptr) return false;
    // 已经解出来的明文还没读完，就是"有数据"，别再去问底层
    if (consumed_ < plain_.size()) return true;
    return inner_->WaitReadable(timeoutMs);
}

bool SecureChannel::WriteAll(const void* src, std::size_t len)
{
    if (!open_ || inner_ == nullptr) return false;
    if (len > 0 && src == nullptr) return false;

    const auto* in = static_cast<const std::uint8_t*>(src);
    std::size_t sent = 0;
    while (sent < len) {
        const std::size_t take = std::min(kChunkSize, len - sent);
        std::string sealed;
        if (!seal_->Seal(sendKey_, sendSeq_, in + sent, take, &sealed)) return false;
        ++sendSeq_;
        if (!net::WriteFrame(*inner_, sealed)) {
            open_ = false;
            return false;
        }
        sent += take;
    }
    return true;
}

}  // namespace link
}  // namespace lopperelay
