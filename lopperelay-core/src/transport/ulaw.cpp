#include "transport/ulaw.h"

namespace lopperelay {
namespace transport {
namespace {

constexpr std::int32_t kBias = 132;
constexpr std::int32_t kMaxMagnitude = 32635;

}  // namespace

std::uint8_t Pcm16ToUlaw(std::int16_t sample)
{
    const std::int32_t sign = sample >= 0 ? 0x80 : 0;
    std::int32_t magnitude = sample >= 0
        ? static_cast<std::int32_t>(sample)
        : -static_cast<std::int32_t>(sample);
    if (magnitude > kMaxMagnitude) magnitude = kMaxMagnitude;

    const std::int32_t biased = magnitude + kBias;
    int exponent = 0;
    for (std::int32_t t = biased; t > 1; t >>= 1) ++exponent;
    const int segment = exponent - 7;
    const std::int32_t mantissa = (biased >> (exponent - 4)) & 0x0F;

    return static_cast<std::uint8_t>(~(sign | (segment << 4) | mantissa));
}

std::int16_t UlawToPcm16(std::uint8_t byte)
{
    const std::uint8_t raw = static_cast<std::uint8_t>(~byte);
    const bool positive = (raw & 0x80) != 0;
    const int segment = (raw >> 4) & 0x07;
    const int mantissa = raw & 0x0F;
    const int exponent = segment + 7;

    std::int32_t magnitude = ((mantissa | 0x10) << (exponent - 4)) - kBias;
    if (magnitude < 0) magnitude = 0;

    std::int32_t value = positive ? magnitude : -magnitude;
    if (value > 32767) value = 32767;
    if (value < -32768) value = -32768;
    return static_cast<std::int16_t>(value);
}

void Pcm16ToUlaw(const std::int16_t* pcm, std::size_t count, std::string* out)
{
    if (out == nullptr) return;
    out->clear();
    out->reserve(count);
    for (std::size_t i = 0; i < count; ++i) out->push_back(static_cast<char>(Pcm16ToUlaw(pcm[i])));
}

bool UlawToPcm16(const char* ulaw, std::size_t count, std::string* out)
{
    if (out == nullptr || (ulaw == nullptr && count > 0)) return false;
    out->clear();
    out->reserve(count * 2);
    for (std::size_t i = 0; i < count; ++i) {
        const std::int16_t sample = UlawToPcm16(static_cast<std::uint8_t>(ulaw[i]));
        out->append(reinterpret_cast<const char*>(&sample), 2);
    }
    return true;
}

}  // namespace transport
}  // namespace lopperelay
