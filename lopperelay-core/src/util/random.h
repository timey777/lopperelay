#pragma once
// 时间与随机数：两个最小、但到处要用的东西。
//
// 随机数单独成文件的原因：握手用的 nonce 必须是密码学随机的。
// `std::random_device` 在 MinGW 上会退化成一个固定的引擎，不能用来防重放，
// 所以这里直接向操作系统要熵，拿不到才退回 random_device。

#include <cstddef>
#include <cstdint>

namespace lopperelay {
namespace util {

// 单调时钟（毫秒）。只用来算超时和间隔，不表示墙上时间。
long long NowMs();

// 用操作系统的熵源填 buf。成功返回 true。
//   Windows        BCryptGenRandom（要链 bcrypt）
//   Linux / Android getrandom，失败退 /dev/urandom
// 都失败才退回 random_device 混入时间戳——此时返回 false，调用方应当中止握手。
bool FillRandom(void* buf, std::size_t len);

// 随手取一个 64 位随机数（组 id、临时名之类，不用于密钥）
std::uint64_t RandomU64();

}  // namespace util
}  // namespace lopperelay
