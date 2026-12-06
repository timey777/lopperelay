#include "engine_clipboard.h"

#include <memory>
#include <string>
#include <vector>

#include "engine/platform/clipboard.h"
#include "transport/clipboard.h"

namespace {

// 薄适配：IClipboard 的五个方法全部转发给引擎。引擎那边自己管线程与平台细节
//（Windows = OpenClipboard/CF_HDROP，Linux = 独立 X11 连接 + selection owner）。
class EngineClipboard : public lopperelay::transport::IClipboard {
public:
    bool Available() const override
    {
        return loppe::Clipboard::instance().available();
    }

    std::uint64_t Sequence() override
    {
        return loppe::Clipboard::instance().sequence();
    }

    bool ReadText(std::string* out) override
    {
        if (out == nullptr) return false;
        *out = loppe::Clipboard::instance().readText();
        return !out->empty();
    }

    bool WriteText(const std::string& text) override
    {
        return loppe::Clipboard::instance().writeText(text);
    }

    bool ReadFiles(std::vector<std::string>* paths) override
    {
        if (paths == nullptr) return false;
        *paths = loppe::Clipboard::instance().readFiles();
        return !paths->empty();
    }
};

}  // namespace

void InstallEngineClipboard()
{
    lopperelay::transport::SetClipboardFactory([] {
        return std::unique_ptr<lopperelay::transport::IClipboard>(new EngineClipboard());
    });
}
