#include "mic_output.h"

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <objbase.h>
#include <cstring>
#include <string>

#include "misc/logger.h"

static const PROPERTYKEY kFriendlyName = {
    { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14
};

static const CLSID kClsMmDeviceEnumerator = {
    0xbcde0395, 0xe52f, 0x467c, { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e }
};
static const IID kIidMmDeviceEnumerator = {
    0xa95664d2, 0x9614, 0x4f35, { 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6 }
};
static const IID kIidAudioClient = {
    0x1cb9ad4c, 0xdbfa, 0x4c32, { 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2 }
};
static const IID kIidAudioRenderClient = {
    0xf294acfc, 0x3146, 0x4483, { 0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2 }
};

namespace lopperelay {
namespace {

bool IsCableInputName(const std::wstring& name)
{
    std::wstring lower(name);
    for (wchar_t& c : lower) if (c >= L'A' && c <= L'Z') c += 32;
    return lower.find(L"cable input") != std::wstring::npos;
}

bool IsVoicemeeterInputName(const std::wstring& name)
{
    std::wstring lower(name);
    for (wchar_t& c : lower) if (c >= L'A' && c <= L'Z') c += 32;
    return lower.find(L"voicemeeter input") != std::wstring::npos;
}

class WasapiMicSink : public transport::IMicSink {
public:
    ~WasapiMicSink() override { Close(); }

    bool Open(std::uint32_t sampleRate) override
    {
        Close();
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        comInitialized_ = SUCCEEDED(hr);
        if (!comInitialized_ && hr != RPC_E_CHANGED_MODE) return false;

        IMMDeviceEnumerator* enumerator = nullptr;
        hr = CoCreateInstance(kClsMmDeviceEnumerator, nullptr, CLSCTX_ALL,
                              kIidMmDeviceEnumerator, reinterpret_cast<void**>(&enumerator));
        if (FAILED(hr) || !enumerator) return false;

        IMMDeviceCollection* devices = nullptr;
        hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices);
        if (FAILED(hr) || !devices) {
            enumerator->Release();
            return false;
        }

        // 选输出端点：优先 VB-CABLE 的 "CABLE Input"（专用虚拟麦克风，录 "LoppeRelay Output" 就是它）；
        // 没有才退回 VoiceMeeter 的输入（要求 Voicemeeter 混音台正在运行且路由到 B1，
        // 单纯装了驱动但没开混音台是收不到声音的——所以驱动检测只认 CABLE Input）。
        IMMDevice* chosen = nullptr;
        UINT count = 0;
        devices->GetCount(&count);
        for (int pass = 0; pass < 2 && !chosen; ++pass) {
            for (UINT i = 0; i < count; ++i) {
                IMMDevice* device = nullptr;
                if (FAILED(devices->Item(i, &device)) || !device) continue;
                bool match = false;
                IPropertyStore* props = nullptr;
                if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) && props) {
                    PROPVARIANT name;
                    PropVariantInit(&name);
                    if (SUCCEEDED(props->GetValue(kFriendlyName, &name)) && name.pwszVal) {
                        match = (pass == 0) ? IsCableInputName(name.pwszVal)
                                            : IsVoicemeeterInputName(name.pwszVal);
                    }
                    PropVariantClear(&name);
                    props->Release();
                }
                if (match) chosen = device;
                else device->Release();
            }
        }
        devices->Release();
        enumerator->Release();
        if (!chosen) {
            LOPPE_WARN("[mic] 没找到虚拟音频输出端点（CABLE Input / VoiceMeeter Input），"
                       "请安装随包驱动或确认驱动已启用");
            return false;
        }

        hr = chosen->Activate(kIidAudioClient, CLSCTX_ALL, nullptr,
                              reinterpret_cast<void**>(&client_));
        chosen->Release();
        if (FAILED(hr) || !client_) { Close(); return false; }

        WAVEFORMATEX format = {};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 1;
        format.nSamplesPerSec = sampleRate;
        format.wBitsPerSample = 16;
        format.nBlockAlign = 2;
        format.nAvgBytesPerSec = sampleRate * 2;
        format.cbSize = 0;
        // 共享模式必须带 AUTOCONVERTPCM：设备混音格式通常是 48 kHz/立体声/float，
        // 直接给 8 kHz 单声道 16-bit 会被拒（AUDCLNT_E_UNSUPPORTED_FORMAT），
        // 加上这两个标志由音频引擎自动重采样/转声道（Win7+）。
        hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                 AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
                                     | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                 10000000, 0, &format, nullptr);
        if (FAILED(hr)) {
            LOPPE_WARN("[mic] 打开虚拟麦克风输出失败：hr=0x" << std::hex
                       << static_cast<unsigned long>(hr) << std::dec
                       << " rate=" << sampleRate);
            Close();
            return false;
        }

        hr = client_->GetBufferSize(&bufferFrames_);
        if (FAILED(hr)) { Close(); return false; }
        hr = client_->GetService(kIidAudioRenderClient, reinterpret_cast<void**>(&render_));
        if (FAILED(hr) || !render_) { Close(); return false; }
        hr = client_->Start();
        if (FAILED(hr)) { Close(); return false; }
        LOPPE_INFO("[mic] 虚拟麦克风输出已打开，输入 " << sampleRate << " Hz");
        return true;
    }

    void WritePcm(const char* pcm16le, std::size_t bytes) override
    {
        if (!client_ || !render_ || !pcm16le) return;
        UINT32 padding = 0;
        if (FAILED(client_->GetCurrentPadding(&padding))) return;
        const UINT32 available = bufferFrames_ > padding ? bufferFrames_ - padding : 0;
        UINT32 frames = static_cast<UINT32>(bytes / 2);
        if (frames > available) frames = available;   // 缓冲不够就丢这一帧，音频流能容忍
        if (frames == 0) return;

        BYTE* data = nullptr;
        if (FAILED(render_->GetBuffer(frames, &data)) || !data) return;
        std::memcpy(data, pcm16le, frames * 2);
        render_->ReleaseBuffer(frames, 0);
    }

    void Close() override
    {
        if (client_ && render_) client_->Stop();
        if (render_) { render_->Release(); render_ = nullptr; }
        if (client_) { client_->Release(); client_ = nullptr; }
        if (comInitialized_) { CoUninitialize(); comInitialized_ = false; }
    }

private:
    IAudioClient*       client_ = nullptr;
    IAudioRenderClient* render_ = nullptr;
    UINT32              bufferFrames_ = 0;
    bool                comInitialized_ = false;
};

}  // namespace

std::unique_ptr<transport::IMicSink> CreateMicOutput()
{
    return std::unique_ptr<transport::IMicSink>(new WasapiMicSink());
}

}  // namespace lopperelay

#endif  // _WIN32
