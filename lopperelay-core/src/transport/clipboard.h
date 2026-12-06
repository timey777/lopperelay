#pragma once
// 系统剪贴板（策略接口）。
//
// 只做文本，这是有意的：图片要走 CF_DIB → PNG 的转换，还得处理各种 DPI 变体，
// 而"复制一段代码/一条链接"占了实际使用的绝大多数。图片以后再补一个实现即可，
// 上面的 ClipboardSync 不用改。
//
// 平台差异全关在 clipboard.cpp 里：Windows 用 Win32 API，其它平台先给一个
// Available() = false 的空实现（Linux 需要 X11/Wayland 会话，安卓要走 JNI）。

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace lopperelay {
namespace transport {

class IClipboard {
public:
    virtual ~IClipboard() {}

    virtual bool Available() const = 0;

    // 剪贴板的版本号：系统里内容一变它就变。
    // 轮询这个数字比每 400 ms 读一遍全文便宜得多。
    virtual std::uint64_t Sequence() = 0;

    virtual bool ReadText(std::string* text) = 0;
    virtual bool WriteText(const std::string& text) = 0;

    // 剪贴板里是"文件列表"时返回 true（资源管理器里 Ctrl+C 出来的那些）。
    // 返回的是绝对路径；不支持文件剪贴板的平台直接返回 false。
    virtual bool ReadFiles(std::vector<std::string>* paths) = 0;
};

// 返回当前平台的实现；不可用时返回一个 Available() = false 的对象（不返回 nullptr，
// 上层就不用到处判空）
std::unique_ptr<IClipboard> CreateClipboard();

// 工厂注入：core 刻意不依赖 loppe 引擎，平台实现由宿主在启动时换进来
//（桌面端 = 引擎的 loppe::Clipboard，三端统一；不注入时用本文件自带的实现）。
// 传 nullptr = 恢复内置实现。必须在第一次 CreateClipboard() 之前调。
using ClipboardFactory = std::unique_ptr<IClipboard> (*)();
void SetClipboardFactory(ClipboardFactory factory);

}  // namespace transport
}  // namespace lopperelay
