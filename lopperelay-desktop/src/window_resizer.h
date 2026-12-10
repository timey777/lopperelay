/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// window_resizer.h — 无边框窗口的边缘缩放（引擎替宿主做的平台细节）
//
// 为什么这段在引擎里：无边框窗口（GLFW_DECORATED=FALSE）没有 WS_THICKFRAME，
// DefWindowProc 收到 WM_NCLBUTTONDOWN(HTLEFT/…) 只换光标、不改尺寸（实测：压着右边缘
// 往外拖 130px，1120×720 的窗口一动不动）。所以边缘缩放只能自己算矩形。这活儿跟业务
// 无关，但每个宿主都要写一遍 —— 放在这里，宿主只回答"哪个像素算边缘"。
//
// 只依赖 GLFW 的跨平台接口（getWindowPos / getCursorPos / setWindowPos / setWindowSize /
// createStandardCursor），Windows 与 Linux 通用；Android 不编这个 TU（见 build.lpj）。
#pragma once


struct GLFWwindow;
struct GLFWcursor;

namespace lopperelay {

/**
 * @brief 窗口边缘缩放：矩形算术、系统调用、光标形状都在这里，宿主只管几何判定。
 *
 * 用法（宿主）：
 *
 *     resizer_.setMinSize(720, 480);
 *
 *     // 按下：edges 由宿主自己的热区判定给出，可以同时含两条边（四角）
 *     if (edges != 0) resizer_.begin(edges);
 *
 *     // 移动：缩放中每来一次移动就调一次
 *     if (resizer_.active()) resizer_.update();
 *
 *     // 抬起（或捕获丢失）
 *     resizer_.end();
 *
 *     // 悬停：给出"可拉"的提示（不在边缘就传 0，恢复默认箭头）
 *     resizer_.applyCursor(edges);
 *
 * 起点语义：begin() 钉住此刻的屏幕光标与窗口矩形，之后每次 update() 都从**起点**重算。
 * 不做增量累加 —— 累加在一次丢帧后就永久偏移了（窗口和光标之间差一截，再也对不上）。
 */
class WindowResizer {
public:
    // 边缘位掩码，可组合：左上角 = kEdgeLeft | kEdgeTop
    static constexpr unsigned kEdgeNone   = 0u;
    static constexpr unsigned kEdgeLeft   = 1u << 0;
    static constexpr unsigned kEdgeRight  = 1u << 1;
    static constexpr unsigned kEdgeTop    = 1u << 2;
    static constexpr unsigned kEdgeBottom = 1u << 3;

    explicit WindowResizer(GLFWwindow* window = nullptr);
    ~WindowResizer();

    WindowResizer(const WindowResizer&) = delete;
    WindowResizer& operator=(const WindowResizer&) = delete;

    // 绑定/更换窗口（窗口重建时用）。会结束进行中的缩放并重置光标缓存。
    // 不接管窗口生命周期：光标在析构时销毁，所以本对象必须活得比 glfwTerminate 短。
    void attach(GLFWwindow* window);

    // 最小尺寸（窗口矩形单位，即 GLFW 的窗口尺寸）。<= 0 表示该轴不限制。
    void setMinSize(int width, int height);

    // 开始缩放。edges 为 0（或窗口还没绑定）时等同 end()。
    void begin(unsigned edges);

    // 按当前光标重算窗口矩形并应用。未在缩放中时什么也不做。
    void update();

    // 结束缩放。正常抬起、捕获被系统收走、窗口销毁前都要调。
    void end();

    bool active() const { return window_ != nullptr && edges_ != 0u; }
    unsigned edges() const { return edges_; }

    // 按边缘位掩码切光标形状（0 = 系统默认箭头）。形状没变时不会重复调 glfwSetCursor。
    void applyCursor(unsigned edges);

private:
    GLFWcursor* ensureCursor(int slot, int shape);
    void clearCursors();

    GLFWwindow* window_ = nullptr;
    unsigned    edges_  = 0u;

    // 起点：屏幕光标 + 窗口矩形（窗口位置 + 窗口尺寸）
    double startCursorX_ = 0.0;
    double startCursorY_ = 0.0;
    int    startX_ = 0;
    int    startY_ = 0;
    int    startW_ = 0;
    int    startH_ = 0;

    int minW_ = 0;
    int minH_ = 0;

    // 光标缓存：当前已应用的边掩码 + 四个方向的标准光标（首次用到才创建）。
    // 记录已应用的掩码是为了避免每帧重复 glfwSetCursor —— 那个调用会立刻重设光标。
    bool     cursorReady_ = false;
    unsigned cursorEdges_ = 0u;
    GLFWcursor* cursors_[4] = { nullptr, nullptr, nullptr, nullptr };
};

}  // namespace lopperelay
