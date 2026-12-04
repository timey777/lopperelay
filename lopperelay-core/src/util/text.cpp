#include "util/text.h"

namespace lopperelay {
namespace util {

std::string SanitizeField(const std::string& in, std::size_t maxLen)
{
    std::string out;
    out.reserve(in.size() < maxLen ? in.size() : maxLen);
    for (char c : in) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f) continue;  // 控制字符一律不要（含 \t \n \r）
        out.push_back(c);
        if (out.size() >= maxLen) break;
    }
    TrimTrailingPartialUtf8(&out);  // 截断可能切在多字节中间
    return out;
}

void TrimTrailingPartialUtf8(std::string* s)
{
    if (s == nullptr) return;
    while (!s->empty()) {
        std::size_t i = s->size();
        // 往回找最近的首字节
        while (i > 0 && (static_cast<unsigned char>((*s)[i - 1]) & 0xC0) == 0x80) --i;
        if (i == 0) {
            s->clear();
            return;
        }
        const unsigned char lead = static_cast<unsigned char>((*s)[i - 1]);
        std::size_t need = 1;
        if ((lead & 0xE0) == 0xC0) need = 2;
        else if ((lead & 0xF0) == 0xE0) need = 3;
        else if ((lead & 0xF8) == 0xF0) need = 4;
        if (s->size() - (i - 1) >= need) return;  // 完整字符，收工
        s->resize(i - 1);                         // 残缺，砍掉再看前一个
    }
}

}  // namespace util
}  // namespace lopperelay
