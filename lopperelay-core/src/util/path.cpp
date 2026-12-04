#include "util/path.h"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

namespace lopperelay {
namespace util {

#if defined(_WIN32)

std::filesystem::path PathFromUtf8(const std::string& utf8)
{
    if (utf8.empty()) return std::filesystem::path();
    const int need = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                                           static_cast<int>(utf8.size()), nullptr, 0);
    if (need <= 0) return std::filesystem::path();
    std::wstring wide(static_cast<std::size_t>(need), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                          &wide[0], need);
    return std::filesystem::path(wide);
}

std::string PathToUtf8(const std::filesystem::path& path)
{
    const std::wstring& wide = path.native();
    if (wide.empty()) return std::string();
    const int need = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(),
                                           static_cast<int>(wide.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (need <= 0) return std::string();
    std::string out(static_cast<std::size_t>(need), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                          &out[0], need, nullptr, nullptr);
    return out;
}

#else

std::filesystem::path PathFromUtf8(const std::string& utf8)
{
    return std::filesystem::path(utf8);  // POSIX 上字节串就是路径
}

std::string PathToUtf8(const std::filesystem::path& path)
{
    return path.string();
}

#endif

}  // namespace util
}  // namespace lopperelay
