#include "transport/mic_bridge.h"

#include "transport/ulaw.h"

namespace lopperelay {
namespace transport {

MicBridge::MicBridge(TransferService* transfers)
    : transfers_(transfers)
{
}

MicBridge::~MicBridge()
{
    EndStream();
    IMicSink* sink = nullptr;
    {
        std::lock_guard<std::mutex> lock(sinkMu_);
        sink = sink_;
    }
    if (sink && receiving_) sink->Close();
}

void MicBridge::SetSink(IMicSink* sink)
{
    std::lock_guard<std::mutex> lock(sinkMu_);
    sink_ = sink;
}

void MicBridge::OnMicOn(const MicOnMessage& on, const std::string&)
{
    {
        std::lock_guard<std::mutex> lock(stateMu_);
        activeId_ = on.id;
        lastSeq_ = 0;
        receiving_ = true;
    }

    IMicSink* sink = nullptr;
    {
        std::lock_guard<std::mutex> lock(sinkMu_);
        sink = sink_;
    }
    if (sink) sink->Open(on.sampleRate ? on.sampleRate : kMicSampleRate);
}

void MicBridge::OnMicPcm(const MicPcmMessage& pcm, const std::string&)
{
    IMicSink* sink = nullptr;
    {
        std::lock_guard<std::mutex> lock(sinkMu_);
        sink = sink_;
    }
    if (!sink) return;

    // 对方开麦克风时可能还没建立会话：MicOn 广播给 0 个人丢了，后续 MicPcm 却会
    // 随着会话建立陆续到达。收到不认识流的 PCM 就按「后加入者补收」处理，
    // 自动当成新流开始接收并打开输出，不等重发 MicOn（否则接收端永远不打开 sink）。
    bool adopted = false;
    {
        std::lock_guard<std::mutex> lock(stateMu_);
        if (!receiving_ || activeId_.empty()) {
            activeId_ = pcm.id;
            lastSeq_ = 0;
            receiving_ = true;
            adopted = true;
        } else if (pcm.id != activeId_) {
            return;
        }
        if (lastSeq_ != 0 && pcm.seq <= lastSeq_) return;
        lastSeq_ = pcm.seq;
    }
    if (adopted) sink->Open(kMicSampleRate);

    std::string pcm16;
    if (!UlawToPcm16(pcm.ulaw.data(), pcm.ulaw.size(), &pcm16)) return;
    if (!pcm16.empty()) sink->WritePcm(pcm16.data(), pcm16.size());
}

void MicBridge::OnMicOff(const std::string& id, const std::string&)
{
    {
        std::lock_guard<std::mutex> lock(stateMu_);
        if (id != activeId_) return;
        receiving_ = false;
        activeId_.clear();
    }

    IMicSink* sink = nullptr;
    {
        std::lock_guard<std::mutex> lock(sinkMu_);
        sink = sink_;
    }
    if (sink) sink->Close();
}

bool MicBridge::BeginStream()
{
    if (sending_) return false;
    if (transfers_ == nullptr) return false;

    MicOnMessage on;
    on.id = MakeMicStreamId();
    on.sampleRate = kMicSampleRate;
    transfers_->BroadcastMicOn(on);
    {
        std::lock_guard<std::mutex> lock(stateMu_);
        sendId_ = on.id;
        sendSeq_ = 0;
    }
    sending_ = true;
    return true;
}

void MicBridge::PushFrame(const char* pcm16le, std::size_t bytes)
{
    if (!sending_ || !pcm16le || bytes < kMicPcmBytesPerFrame || transfers_ == nullptr) return;

    std::string id;
    std::uint32_t seq = 0;
    {
        std::lock_guard<std::mutex> lock(stateMu_);
        if (sendId_.empty()) return;
        id = sendId_;
        seq = ++sendSeq_;
    }

    std::string ulaw;
    Pcm16ToUlaw(reinterpret_cast<const std::int16_t*>(pcm16le), kMicSamplesPerFrame, &ulaw);
    MicPcmMessage message;
    message.id = id;
    message.seq = seq;
    message.ulaw = ulaw;
    transfers_->BroadcastMicPcm(message);
}

void MicBridge::EndStream()
{
    if (!sending_) return;
    sending_ = false;

    std::string id;
    {
        std::lock_guard<std::mutex> lock(stateMu_);
        id = sendId_;
        sendId_.clear();
    }
    if (!id.empty() && transfers_) transfers_->BroadcastMicOff(id);
}

}  // namespace transport
}  // namespace lopperelay
