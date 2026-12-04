#pragma once
// 设备唯一标识与本机昵称的持久化（落在收件根目录的 device.cfg）。
//
// uid：优先从 MAC 地址派生（SHA-256，不可逆）；取不到 MAC 就随机生成。
// 首次确定后落盘，之后一直用盘上这份——重启不变、改名不影响。
// 身份 tag + uid 才是设备的 id；名字只是昵称，怎么改都不换 id。

#include <string>

namespace lopperelay {
namespace util {

// 读 device.cfg 里的 uid；没有就生成（MAC 派生优先）并写回。
std::string LoadOrCreateDeviceUid(const std::string& storePath);

// 昵称的读写；没存过返回空串。
std::string LoadDeviceName(const std::string& storePath);
void StoreDeviceName(const std::string& storePath, const std::string& name);

}  // namespace util
}  // namespace lopperelay
