#include "mic_output.h"

#if defined(__linux__)

#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>

namespace lopperelay {
namespace {

constexpr const char* kNullSinkName = "lopperelay_mic";

struct PaSampleSpec {
    std::uint32_t format;
    std::uint32_t rate;
    std::uint8_t  channels;
};

using PaSimpleNewFn = void* (*)(const char*, const char*, int, const char*, const char*,
                                const PaSampleSpec*, const void*, const void*, int*);
using PaWriteFn = int (*)(void*, const void*, std::size_t, int*);
using PaDrainFn = int (*)(void*, int*);
using PaCloseFn = void (*)(void*);

class PulseMicSink : public transport::IMicSink {
public:
    ~PulseMicSink() override { Close(); }

    bool Open(std::uint32_t sampleRate) override
    {
        Close();

        // null sink 让手机的声音成为一个录音源： Zoom 等选 <sink>.monitor 当麦克风。
        // pactl 只是建 sink，音频本身走 dlopen 的 libpulse，编译期不依赖任何 pulse 库。
        std::string command = std::string("pactl load-module module-null-sink sink_name=") +
                              kNullSinkName + " sink_properties=device.description=LoppeRelayMic";
        std::system((command + " >/dev/null 2>&1").c_str());

        lib_ = dlopen("libpulse-simple.so.0", RTLD_NOW);
        if (!lib_) return false;

        new_   = reinterpret_cast<PaSimpleNewFn>(dlsym(lib_, "pa_simple_new"));
        write_ = reinterpret_cast<PaWriteFn>(dlsym(lib_, "pa_simple_write"));
        drain_ = reinterpret_cast<PaDrainFn>(dlsym(lib_, "pa_simple_drain"));
        close_ = reinterpret_cast<PaCloseFn>(dlsym(lib_, "pa_simple_free"));
        if (!new_ || !write_ || !close_) { Close(); return false; }

        PaSampleSpec spec;
        spec.format = 3;   // PA_SAMPLE_S16LE
        spec.rate = sampleRate;
        spec.channels = 1;

        int error = 0;
        pa_ = new_(nullptr, "lopperelay-mic", 1 /* PA_STREAM_PLAYBACK */, kNullSinkName,
                   "LoppeRelay Mic", &spec, nullptr, nullptr, &error);
        if (!pa_) { Close(); return false; }
        return true;
    }

    void WritePcm(const char* pcm16le, std::size_t bytes) override
    {
        if (!pa_ || !write_ || !pcm16le || bytes == 0) return;
        int error = 0;
        if (write_(pa_, pcm16le, bytes, &error) < 0) { /* 暂时写不进就丢这一帧 */ }
    }

    void Close() override
    {
        if (pa_ && drain_) drain_(pa_, nullptr);
        if (pa_ && close_) close_(pa_);
        pa_ = nullptr;
        new_ = nullptr; write_ = nullptr; drain_ = nullptr; close_ = nullptr;
        if (lib_) { dlclose(lib_); lib_ = nullptr; }
    }

private:
    void* lib_ = nullptr;
    void* pa_ = nullptr;
    PaSimpleNewFn new_ = nullptr;
    PaWriteFn write_ = nullptr;
    PaDrainFn drain_ = nullptr;
    PaCloseFn close_ = nullptr;
};

}  // namespace

std::unique_ptr<transport::IMicSink> CreateMicOutput()
{
    return std::unique_ptr<transport::IMicSink>(new PulseMicSink());
}

}  // namespace lopperelay

#endif  // __linux__
