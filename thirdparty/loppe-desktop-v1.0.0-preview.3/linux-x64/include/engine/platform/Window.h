/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// Window.h
#pragma once

#include <functional>
#include <string>
#include "loppe_export.h"
#include "engine/core/input_source.h"

struct GLFWwindow;

class LOPPE_API Window {
public:
    Window(int width, int height, const std::string& title, bool isFullScreen = false,
           bool visible = true, bool maximized = false);
    ~Window();

    // 建窗前的平台准备（DPI 感知 + GLFW 初始化；可重复调用）。
    // 需要在建窗**之前**查询显示器/工作区的宿主先调它一次（`glfwGetPrimaryMonitor` 等）。
    static void preparePlatform();
    void quit();

    GLFWwindow* get() const;
    // 原生窗口句柄（Windows: HWND；其它平台/未建窗: nullptr）。纯 CPU 后端用它贴位图。
    void* getNativeWindowHandle() const;
    bool shouldClose() const;
    void swapBuffers();
    // 设置垂直同步间隔
    void setSwapInterval(int interval);
    void pollEvents();
    // 显示 / 隐藏窗口（隐藏期间照常渲染）。
    void setVisible(bool visible);

    void setFramebufferSizeCallback(void (*cb)(GLFWwindow*, int, int));
    void setMouseButtonCallback(void (*cb)(GLFWwindow*, int, int, int));
    void setCursorPosCallback(void (*cb)(GLFWwindow*, double, double));
    void setCursorEnterCallback(void (*cb)(GLFWwindow*, int));
    void setScrollCallback(void (*cb)(GLFWwindow*, double, double));
    void setKeyCallback(void (*cb)(GLFWwindow*, int, int, int, int));
    void setCharCallback(void (*cb)(GLFWwindow*, unsigned int));
    // 输入法插入点（窗口客户区 DIP，x/y = 插入点左上角，height = 行高）。每帧调用：
    // active=true 并给坐标 —— 候选窗贴到这里，组字串由文字控件自己画（系统组字窗收起）；
    // active=false —— 焦点不在文字控件上，系统组字窗恢复由输入法自己显示（坐标忽略）。
    void setImeCaretRect(bool active, float x = 0.0f, float y = 0.0f, float height = 0.0f);
    // 输入法组字（preedit）串变化回调：utf8 为空 = 组字结束/取消，caretCp = 组字串内光标码点（-1 = 末尾）。
    void setImePreeditCallback(void (*cb)(GLFWwindow*, const char* utf8, int caretCp));
    void setWindowFocusCallback(void (*cb)(GLFWwindow*, int));
    void setDropCallback(void (*cb)(GLFWwindow*, int, const char**));
    void setWindowContentScaleCallback(void (*cb)(GLFWwindow*, float, float));

    // 原生指针（Windows: WM_POINTER；Linux X11: XI2 触摸）：坐标是客户区像素。
    // 设置回调后由 Window 平台层接管并注入；Windows 同时吞掉触摸合成鼠标。
    enum class PointerAction { Down, Move, Up, Cancel };
    using PointerCallback = std::function<void(int pointerId, PointerAction action,
                                               double x, double y, loppe::InputSource source)>;
    void setPointerCallback(PointerCallback cb);

    // GLFW 光标坐标（窗口像素）→ 窗口逻辑坐标（DIP）。
    static void toLogical(GLFWwindow* window, double px, double py,
                          float logicalW, float logicalH, float& outX, float& outY);
    void getFramebufferSize(int* width, int* height) const;
    void getWindowContentScale(float* xscale, float* yscale) const;
    void getWindowSize(int* width, int* height) const;

    static void getCursorPos(GLFWwindow* win, double* x, double* y);
    static void updateMouseCapture(GLFWwindow* win, int button, int action);
    static bool isMouseCaptured();
    static void forceReleaseMouseCapture();

    // 当前按住的主键位掩码（bit0=左 / bit1=右 / bit2=中）。mouse_button_callback 维护，全平台有效。
    static unsigned int pressedButtonsMask();

    // 查询真实指针状态：x/y = 相对窗口客户区（像素，可与 toLogical 配套换算），
    // heldButtons = 实际按住的键位（位定义同 pressedButtonsMask）。仅按住期间逐帧调用。
    // 返回 false = 当前平台查不到（Windows 走 OS 捕获不需要查询；指针在其它屏幕）。
    static bool queryPointerState(GLFWwindow* win, double* x, double* y, unsigned int* heldButtons);

private:
    GLFWwindow* m_window;
};