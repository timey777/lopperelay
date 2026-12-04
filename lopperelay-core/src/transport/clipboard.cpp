#include "transport/clipboard.h"

#include <cstring>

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
namespace transport {
namespace {

#if defined(_WIN32)

std::wstring Utf8ToWide(const std::string& text)
{
    if (text.empty()) return std::wstring();
    const int need = ::MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (need <= 0) return std::wstring();
    std::wstring wide(static_cast<std::size_t>(need), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                          &wide[0], need);
    return wide;
}

std::string WideToUtf8(const wchar_t* text, int length)
{
    if (text == nullptr || length <= 0) return std::string();
    const int need = ::WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);
    if (need <= 0) return std::string();
    std::string out(static_cast<std::size_t>(need), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text, length, &out[0], need, nullptr, nullptr);
    return out;
}

class Win32Clipboard : public IClipboard {
public:
    bool Available() const override { return true; }

    std::uint64_t Sequence() override { return ::GetClipboardSequenceNumber(); }

    bool ReadText(std::string* out) override
    {
        if (out == nullptr) return false;
        if (!::OpenClipboard(nullptr)) return false;

        bool ok = false;
        if (HANDLE handle = ::GetClipboardData(CF_UNICODETEXT)) {
            if (auto* text = static_cast<const wchar_t*>(::GlobalLock(handle))) {
                *out = WideToUtf8(text, static_cast<int>(wcslen(text)));
                ::GlobalUnlock(handle);
                ok = true;
            }
        }
        ::CloseClipboard();
        return ok;
    }

    bool WriteText(const std::string& text) override
    {
        const std::wstring wide = Utf8ToWide(text);
        // 空文本也要能写：用一个空串清掉剪贴板里的旧内容
        const std::size_t chars = wide.size() + 1;
        const std::size_t bytes = chars * sizeof(wchar_t);

        if (!::OpenClipboard(nullptr)) return false;
        if (!::EmptyClipboard()) {
            ::CloseClipboard();
            return false;
        }

        HGLOBAL handle = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (handle == nullptr) {
            ::CloseClipboard();
            return false;
        }
        if (void* dst = ::GlobalLock(handle)) {
            std::memcpy(dst, wide.c_str(), bytes);
            ::GlobalUnlock(handle);
        }
        if (::SetClipboardData(CF_UNICODETEXT, handle) == nullptr) {
            ::GlobalFree(handle);  // 交出所有权失败，得自己释放
            ::CloseClipboard();
            return false;
        }
        ::CloseClipboard();
        return true;
    }
};

#else

// 没有剪贴板API 的平台：功能关掉，但对象存在（上层不用到处判空）
class NullClipboard : public IClipboard {
public:
    bool Available() const override { return false; }
    std::uint64_t Sequence() override { return 0; }
    bool ReadText(std::string*) override { return false; }
    bool WriteText(const std::string&) override { return false; }
};

#endif

}  // namespace

std::unique_ptr<IClipboard> CreateClipboard()
{
#if defined(_WIN32)
    return std::unique_ptr<IClipboard>(new Win32Clipboard());
#else
    return std::unique_ptr<IClipboard>(new NullClipboard());
#endif
}

}  // namespace transport
}  // namespace lopperelay
