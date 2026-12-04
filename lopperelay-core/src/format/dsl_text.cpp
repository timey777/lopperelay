#include "format/dsl_text.h"

#include <cstddef>

namespace lopperelay {

std::string EscapeDsl(const std::string& value)
{
    std::string out;
    out.reserve(value.size() + 4);
    for (std::size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

std::string FirstGlyph(const std::string& value)
{
    if (value.empty()) return "?";

    const unsigned char lead = static_cast<unsigned char>(value[0]);
    std::size_t n = 1;
    if (lead >= 0xF0)      n = 4;
    else if (lead >= 0xE0) n = 3;
    else if (lead >= 0xC0) n = 2;

    if (value.size() < n) n = value.size();
    return value.substr(0, n);
}

}  // namespace lopperelay
