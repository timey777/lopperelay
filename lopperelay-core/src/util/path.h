#pragma once
// 路径与 UTF-8 之间的转换。
//
// 为什么必须有这一层：Windows 上 `std::filesystem::path(std::string)` 会按
// **当前 ANSI 代码页**（中文系统上是 GBK）解释字节，传 UTF-8 进去直接抛
//   filesystem_error: in __char_to_wide: Illegal byte sequence
// 程序在中文目录下（`D:/video/demo3/05_新项目/...`）启动就崩，而且崩在
// 第一次 create_directory 上，看起来像"随机崩溃"。
//
// 所有把 UTF-8 字符串变成路径的地方都走 PathFromUtf8；
// 所有把路径交回给界面 / 日志的地方都走 PathToUtf8。

#include <filesystem>
#include <string>

namespace lopperelay {
namespace util {

std::filesystem::path PathFromUtf8(const std::string& utf8);
std::string           PathToUtf8(const std::filesystem::path& path);

}  // namespace util
}  // namespace lopperelay
