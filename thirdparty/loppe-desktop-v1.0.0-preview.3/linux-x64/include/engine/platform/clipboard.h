/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// clipboard.h — 进程级系统剪贴板（文本 + 文件列表）
//
// 用法：
//   auto& cb = loppe::Clipboard::instance();
//   std::string text = cb.readText();                     // 不是文本返回空串
//   cb.writeText("hello");
//   auto files = cb.readFiles();                          // 资源管理器里 Ctrl+C 的那些
//
// 说明：
//   · 线程安全，任何线程可调；内部有自己的连接/工作线程（不碰 GLFW 的 X11 连接）
//   · readText / readFiles 会阻塞到对端应答或超时（约 2 秒），别在渲染线程里对超大内容狂调
//   · 平台：
//       Windows → OpenClipboard / CF_UNICODETEXT / CF_HDROP
//       Linux   → 独立 X11 连接 + selection owner（文本走 UTF8_STRING，文件走 text/uri-list）
//       其它    → 只有宿主注入 Backend 时可用（Android / 嵌入式）
//   · 宿主注入（setBackend）优先于内置实现；三个回调都可以单独给，缺的那个返回空/false
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace loppe {

class Clipboard {
public:
    struct Backend {
        std::function<std::string()> readText;
        std::function<bool(const std::string&)> writeText;
        std::function<std::vector<std::string>()> readFiles;
    };

    static Clipboard& instance();

    // 宿主接管（Android 走 ClipboardManager / 嵌入式走自己的实现）。传空 Backend = 交回内置。
    static void setBackend(Backend backend);

    // 这个平台有没有可用的剪贴板（没有时上层不用反复试）
    bool available();

    std::string readText();
    bool writeText(const std::string& text);

    // 内容版本号：变了才值得重读。Windows = GetClipboardSequenceNumber（真版本号）；
    // Linux 的 X11 没有版本号，这里每次调用都递增 —— 调用方按"读出来的内容"自己做去重
    //（轮询型同步本来就是这么做的）。没有剪贴板时返回 0。
    std::uint64_t sequence();

    // 剪贴板里是文件列表时返回绝对路径；不是（或平台不支持）返回空
    std::vector<std::string> readFiles();

private:
    Clipboard();
    ~Clipboard();
    Clipboard(const Clipboard&) = delete;
    Clipboard& operator=(const Clipboard&) = delete;

    struct Impl;
    Impl* impl_;
};

}  // namespace loppe
