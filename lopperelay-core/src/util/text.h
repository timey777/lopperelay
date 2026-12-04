#pragma once
// 文本清洗：往"一行一个包"的协议里塞用户输入之前，先过一遍这里。
//
// 广播包和握手包都是 tab 分隔的单行文本，名字里的 tab / 换行会把包解析打乱，
// 所以这两个出口共用同一套清洗规则（原来这两份代码是各写一遍的）。

#include <cstddef>
#include <string>

namespace lopperelay {
namespace util {

// 剔掉控制字符（含 tab / 换行），截到 maxLen 字节
std::string SanitizeField(const std::string& in, std::size_t maxLen);

// 按字节截断之后，把尾巴上不完整的 UTF-8 字符去掉（否则界面会出半个字）
void TrimTrailingPartialUtf8(std::string* s);

}  // namespace util
}  // namespace lopperelay
