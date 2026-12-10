/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// borderless_window_chrome.h — 无边框窗口的装饰层（标题栏 + 边缘缩放）
//
// 用法（宿主，全平台同一套）：
//
//     chrome_.attach(window);
//     chrome_.setMinSize(720, 480);
//     chrome_.setCaption(52.0, [this](std::vector<lopperelay::WindowChromeRect>& out) {
//         for (const auto& span : scene_->TitlebarButtonSpans())
//             out.push_back({ span.first, 0.0, span.second, 52.0 });
//     });
//     // 在 Application 的输入钩子里先问它；返回 true 就是被吃掉了
//     bool onMouseButton(const loppe::MouseButtonEvent& e) override {
//         if (chrome_.onMouseButton(e)) return true;
//         return Application::onMouseButton(e);
//     }
//
// 宿主往这里报的全是**数据**：最小尺寸、顶栏高度、哪几个矩形让给按钮。
//
// 这是**宿主自定制的窗口装饰**，不属于引擎：引擎只负责输入链本身（按下必抓捕获、
// 抬起只放自己的、物理状态可查、丢事件能自愈），不负责「这一点该归窗口还是归控件」。
// 那一层是每个宿主按自己的设计稿决定的。
#pragma once

#include <functional>
#include <vector>

#include "components/input/input_event.h"
#include "window_resizer.h"

struct GLFWwindow;

namespace lopperelay {

/** 标题栏上要排除的矩形（客户区逻辑 dp，原点左上）。只是数据，不含行为。 */
struct WindowChromeRect
{
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

/**
 * @brief 无边框窗口的装饰层：标题栏拖动/双击 + 边缘缩放。
 *
 * 两块的优先级是固定的：**边缘优先于标题栏**（贴到窗口最外那一圈时，缩放比拖动更
 * 具体，和原生窗口一致），而边缘那圈又要先让给 overlay（贴边的滚动条与窗口最外缘
 * 是同一块像素）。
 *
 * 不接管窗口生命周期：必须在 glfwTerminate 之前析构（光标缓存要在 GLFW 还活着时
 * 销毁）。
 */
class BorderlessWindowChrome {
public:
    /** 标题栏上要排除的矩形（客户区 dp）。 */
    using CaptionExclusionProvider = std::function<void(std::vector<WindowChromeRect>& out)>;

    /** 「这个像素被场景里的 overlay 独占了吗」—— 由宿主接回自己的场景。 */
    using PointerClaimer = std::function<bool(float x, float y)>;

    explicit BorderlessWindowChrome(GLFWwindow* window = nullptr);
    ~BorderlessWindowChrome();

    BorderlessWindowChrome(const BorderlessWindowChrome&) = delete;
    BorderlessWindowChrome& operator=(const BorderlessWindowChrome&) = delete;

    // 绑定 / 更换窗口。会结束进行中的缩放与拖动并重置光标缓存。
    void attach(GLFWwindow* window);

    // 边缘热区宽度（dp）。默认 5。<= 0 表示不要边缘缩放。
    void setResizeBorder(double dp);
    double resizeBorder() const { return border_; }

    // 最小窗口尺寸（窗口单位，与 GLFW 的窗口尺寸同口径）。
    void setMinSize(int width, int height);

    // 标题栏：高度（dp，<= 0 = 不启用）+ 「这些矩形里的按下归控件」的取数回调。
    // 取数是**每次判定现拉**，所以布局挪动后按钮位置变了也不用宿主重新推一遍。
    void setCaption(double heightDp, CaptionExclusionProvider exclusions = nullptr);

    // ── IWindowChrome ──
    void bindPointerClaimer(PointerClaimer claimer);
    bool onMouseButton(const loppe::MouseButtonEvent& e);
    bool onMouseMove(const loppe::MouseMoveEvent& e);
    void cancel();

    bool resizing() const { return resizer_.active(); }
    bool draggingWindow() const { return captionDragging_; }

private:
    // 该点命中的边位掩码（0 = 不在边缘 / 最大化 / 窗口不可见）。
    unsigned edgesAt(double x, double y) const;
    bool claimedByUi(double x, double y) const;
    // 该点是否落在标题栏的拖动区（顶栏内、且不在任何按钮矩形里）。
    bool captionAt(double x, double y) const;
    // 按该点刷新光标形状（边缘且未被认领 → 拉伸光标；否则默认箭头）。
    void refreshCursor(double x, double y);

    // 双击标题栏 = 最大化/还原。必须在**按下**这一下判：拖动会把后续事件接管走，
    // 等抬起再判永远判不到。
    bool isCaptionDoubleClick(double x, double y);
    void toggleMaximize();

    // 标题栏拖动。Windows 交给系统（原生拖拽，带贴边吸附 / 跨屏搬运）；
    // Linux 没有 WM 标题栏可点，自己按光标偏移搬窗口。
    // 返回 true = 这次按下归装饰层。
    bool beginCaptionDrag(double x, double y);
    void updateCaptionDrag(double x, double y);

    // 窗口尺寸换算成 dp：GLFW 的窗口尺寸与鼠标坐标都是屏幕坐标，事件里的点是 dp。
    void windowSizeDp(double& w, double& h) const;

    GLFWwindow*   window_ = nullptr;
    WindowResizer resizer_;
    PointerClaimer claimer_;
    double        border_ = 5.0;
    // 主键是否按着。按住期间不换光标：手里握着滚动条滑块拖到窗口外时，边缘热区会命中
    // 窗口下缘，把光标改成上下拉伸 —— 那是在告诉用户"你在拉窗口"，而实际在拖列表。
    bool          pressed_ = false;

    double        captionHeight_ = 0.0;
    CaptionExclusionProvider captionExclusions_;

    // Linux 手动拖动：按下时光标在客户区里的偏移。用它当锚点（而不是累加位移），
    // 窗口动了本地坐标自己会变，不会漂。
    bool          captionDragging_ = false;
    double        captionGrabX_ = 0.0;
    double        captionGrabY_ = 0.0;

    // 双击判定（0.35s / 6dp 内算同一次双击）。
    double        lastClickTime_ = -10.0;
    double        lastClickX_ = 0.0;
    double        lastClickY_ = 0.0;
};

}  // namespace lopperelay
