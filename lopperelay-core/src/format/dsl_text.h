#pragma once
// 拼 .lui 行 DSL 时用的两个小工具。
//
// 放在 core 里而不是各端各写一份：桌面和安卓会用同一段拼装逻辑，
// 分开写迟早漂移（一边修了转义、另一边没修，就变成"安卓上名字带引号会崩"）。

#include <string>

namespace lopperelay {

// 值转义：引号和反斜杠前面加反斜杠，否则会把整段 DSL 拼坏
std::string EscapeDsl(const std::string& value);

// 取第一个字符，用于头像里的那个字。
// 注意不能只取一个字节：中文 UTF-8 是 3 字节，切一半会出乱码。
std::string FirstGlyph(const std::string& value);

}  // namespace lopperelay
