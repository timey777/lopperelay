#pragma once

#include <functional>

struct GLFWwindow;

namespace lopperelay {

// 系统级托盘图标。宿主在 build() 里 attach，析构时自动摘除。
// 回调在 UI 线程触发；onOpen = 左键单击，onExit = 菜单“退出”。
class TrayIcon {
public:
    using Callback = std::function<void()>;

    explicit TrayIcon(GLFWwindow* window = nullptr);
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    void attach(GLFWwindow* window, Callback onOpen, Callback onExit);
    void show();
    void hide();

    // 供窗口子类化过程触发（耳语回调，不做任何窗口动作）
    void fireOpen() { if (onOpen_) onOpen_(); }
    void fireExit() { if (onExit_) onExit_(); }

private:
    GLFWwindow* window_ = nullptr;
    void*       hwnd_ = nullptr;   // attach 时缓存：析构时 GLFW 可能已终止
    Callback    onOpen_;
    Callback    onExit_;
    bool        installed_ = false;
};

}  // namespace lopperelay
