#pragma once

#include <string>

namespace lopperelay {
namespace mic_driver {

bool EnsureInstalled(std::string* error);

// 强制安装/确认（忽略"已忽略"记忆）：true = 已就绪。
// needsReboot：刚装完驱动、要重启才注册音频端点（Windows）。
// quiet：不弹"请重启电脑"提示框——安装向导收尾调用时用，重启提示交给向导完成页。
bool InstallNow(std::string* error, bool quiet = false, bool* needsReboot = nullptr);

}  // namespace mic_driver
}  // namespace lopperelay
