#pragma once
// G.711 μ-law：16-bit PCM（有符号，小端）与 8-bit μ-law 互转。
// 每段输入必须正好 2 字节 PCM → 1 字节 μ-law，逆向亦然。

#include <cstdint>
#include <string>

namespace lopperelay {
namespace transport {

std::uint8_t Pcm16ToUlaw(std::int16_t sample);
std::int16_t UlawToPcm16(std::uint8_t byte);

void Pcm16ToUlaw(const std::int16_t* pcm, std::size_t count, std::string* out);
bool UlawToPcm16(const char* ulaw, std::size_t count, std::string* out);

}  // namespace transport
}  // namespace lopperelay
