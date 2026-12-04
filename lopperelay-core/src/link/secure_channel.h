#pragma once
// 加密通道（装饰器）。
//
// 套在任意 IByteChannel 外面，上层看到的还是"一条能读能写的字节流"，
// 但线上跑的全是密文：
//
//   明文 ──[ISeal 按 32 KiB 切片加密]──▶ [长度帧] ──▶ 内层通道
//
// 为什么要装饰器而不是"给 TcpChannel 加个加密开关"：
//   握手、传输、将来的中继都只需要"一条安全的字节流"，
//   谁提供这条字节流不该影响它们。测试里换成内存管道也是同一种套法。
//
// 防重放由序号保证：每个方向一个单调递增计数，收到的序号必须严格等于期望值，
// 少一个、重复一个都直接断开（宁可断线重连，也不接受乱序数据）。

#include <cstdint>
#include <memory>
#include <string>

#include "crypto/seal.h"
#include "net/byte_channel.h"

namespace lopperelay {
namespace link {

class SecureChannel : public net::IByteChannel {
public:
    // 不传 seal 就用默认的 ChaCha20 + HMAC-SHA256
    SecureChannel(std::unique_ptr<net::IByteChannel> inner,
                  const std::uint8_t* sendKey, const std::uint8_t* recvKey,
                  std::shared_ptr<const crypto::ISeal> seal = nullptr);
    ~SecureChannel() override;

    bool ReadExact(void* dst, std::size_t len, int timeoutMs) override;
    bool WaitReadable(int timeoutMs) override;
    bool WriteAll(const void* src, std::size_t len) override;
    void Close() override;
    bool open() const override;

    const crypto::ISeal& seal() const { return *seal_; }

    // 单帧明文上限。做大文件传输时自己切片，别指望一帧装下整个文件。
    static constexpr std::size_t kChunkSize = 32u * 1024;

private:
    bool PullOneFrame(int timeoutMs);

    std::unique_ptr<net::IByteChannel>   inner_;
    std::shared_ptr<const crypto::ISeal> seal_;
    std::uint8_t                         sendKey_[crypto::ISeal::kKeyLen] = {0};
    std::uint8_t                         recvKey_[crypto::ISeal::kKeyLen] = {0};
    std::uint64_t                        sendSeq_ = 0;
    std::uint64_t                        recvSeq_ = 0;
    std::string                          plain_;    // 已解密、还没被读走
    std::size_t                          consumed_ = 0;
    bool                                 open_ = true;
};

}  // namespace link
}  // namespace lopperelay
