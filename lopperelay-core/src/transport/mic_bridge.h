#pragma once
// 麦克风流桥接：接收端把 μ-law 解码成 PCM 喂给平台虚拟麦克风；
// 发送端把外部采集线程的 PCM 编码成 μ-law 广播给已认证设备。
// 平台 API（WASAPI / PulseAudio / AudioRecord）都不在 core 里。
// 同时只接一个活跃流：新 MicOn 覆盖旧的，多个手机同时推流需混音，超出当前范围。

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

#include "transport/transfer_service.h"
#include "transport/wire.h"

namespace lopperelay {
namespace transport {

constexpr std::uint32_t kMicSampleRate = 8000;
constexpr std::size_t   kMicSamplesPerFrame = 160;   // 20 ms @ 8 kHz
constexpr std::size_t   kMicPcmBytesPerFrame = kMicSamplesPerFrame * 2;

class IMicSink {
public:
    virtual ~IMicSink() {}
    virtual bool Open(std::uint32_t sampleRate) = 0;
    virtual void WritePcm(const char* pcm16le, std::size_t bytes) = 0;
    virtual void Close() = 0;
};

class MicBridge {
public:
    explicit MicBridge(TransferService* transfers);
    ~MicBridge();

    MicBridge(const MicBridge&) = delete;
    MicBridge& operator=(const MicBridge&) = delete;

    // 接收侧：sink 生命周期由调用方管（本类只借用指针）
    void SetSink(IMicSink* sink);
    void OnMicOn(const MicOnMessage& on, const std::string& fromName);
    void OnMicPcm(const MicPcmMessage& pcm, const std::string& fromName);
    void OnMicOff(const std::string& id, const std::string& fromName);

    // 推流：采集线程在外部，逐帧把 PCM16LE 推进来。
    // BeginStream 开流（广播 MicOn），PushFrame 编码广播一帧，EndStream 关流。
    bool BeginStream();
    void PushFrame(const char* pcm16le, std::size_t bytes);
    void EndStream();

private:
    TransferService*   transfers_ = nullptr;
    IMicSink*          sink_ = nullptr;
    mutable std::mutex sinkMu_;

    std::string   activeId_;
    std::uint32_t lastSeq_ = 0;
    std::atomic<bool> receiving_{false};

    std::atomic<bool>  sending_{false};
    std::string        sendId_;
    std::uint32_t      sendSeq_ = 0;
    mutable std::mutex stateMu_;
};

}  // namespace transport
}  // namespace lopperelay
