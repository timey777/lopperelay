/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#include "borderless_window_chrome.h"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#endif

#include <GLFW/glfw3.h>

#if defined(_WIN32)
#  define GLFW_EXPOSE_NATIVE_WIN32
#  include <GLFW/glfw3native.h>
#endif

#include <cmath>

#include "engine/core/pointer.h"

namespace lopperelay {

namespace {

// 双击标题栏的判定窗口：0.35s 内、两次落点相距 6dp 以内算同一次双击。
// 与系统默认值同量级（Windows SM_CXDOUBLECLK 默认 4px，GetDoubleClickTime 500ms），
// 取中间值，触摸板轻点两下也不会漏。
constexpr double kDoubleClickSeconds = 0.35;
constexpr double kDoubleClickSlop = 6.0;

}  // namespace

BorderlessWindowChrome::BorderlessWindowChrome(GLFWwindow* window)
{
    if (window) attach(window);
}

BorderlessWindowChrome::~BorderlessWindowChrome()
{
    // 光标缓存要在 GLFW 还活着时销毁，所以这里不等宿主显式 cancel。
    cancel();
    resizer_.attach(nullptr);
}

void BorderlessWindowChrome::attach(GLFWwindow* window)
{
    cancel();
    window_ = window;
    resizer_.attach(window);
}

void BorderlessWindowChrome::setResizeBorder(double dp)
{
    border_ = dp > 0.0 ? dp : 0.0;
}

void BorderlessWindowChrome::setMinSize(int width, int height)
{
    resizer_.setMinSize(width, height);
}

void BorderlessWindowChrome::setCaption(double heightDp, CaptionExclusionProvider exclusions)
{
    captionHeight_ = heightDp > 0.0 ? heightDp : 0.0;
    captionExclusions_ = std::move(exclusions);
}

void BorderlessWindowChrome::bindPointerClaimer(PointerClaimer claimer)
{
    claimer_ = std::move(claimer);
}

// GLFW 的窗口尺寸与鼠标坐标都是屏幕坐标（像素），而事件里的点是逻辑 dp。不换算的话
// 高 DPI 下「5dp 边缘」会缩成 3dp，摸起来像没反应。
void BorderlessWindowChrome::windowSizeDp(double& w, double& h) const
{
    w = 0.0;
    h = 0.0;
    if (!window_) return;

    int pw = 0;
    int ph = 0;
    glfwGetWindowSize(window_, &pw, &ph);
    float sx = 1.0f;
    float sy = 1.0f;
    glfwGetWindowContentScale(window_, &sx, &sy);
    if (sx <= 0.0f) sx = 1.0f;
    if (sy <= 0.0f) sy = 1.0f;
    w = static_cast<double>(pw) / sx;
    h = static_cast<double>(ph) / sy;
}

unsigned BorderlessWindowChrome::edgesAt(double x, double y) const
{
    if (!window_ || border_ <= 0.0) return WindowResizer::kEdgeNone;
    // 最大化时不缩放：贴着屏幕边缘拉会把窗口从最大化状态拽出来，那不是用户要的。
    if (glfwGetWindowAttrib(window_, GLFW_MAXIMIZED) != 0) return WindowResizer::kEdgeNone;

    double w = 0.0;
    double h = 0.0;
    windowSizeDp(w, h);
    if (w <= 0.0 || h <= 0.0) return WindowResizer::kEdgeNone;

    unsigned edges = WindowResizer::kEdgeNone;
    if (x < border_)                    edges |= WindowResizer::kEdgeLeft;
    else if (x > w - border_)           edges |= WindowResizer::kEdgeRight;
    if (y < border_)                    edges |= WindowResizer::kEdgeTop;
    else if (y > h - border_)           edges |= WindowResizer::kEdgeBottom;
    return edges;
}

bool BorderlessWindowChrome::claimedByUi(double x, double y) const
{
    return claimer_ ? claimer_(static_cast<float>(x), static_cast<float>(y)) : false;
}

bool BorderlessWindowChrome::captionAt(double x, double y) const
{
    if (!window_ || captionHeight_ <= 0.0) return false;
    if (y < 0.0 || y >= captionHeight_) return false;

    double w = 0.0;
    double h = 0.0;
    windowSizeDp(w, h);
    if (w <= 0.0 || h <= 0.0) return false;
    if (x < 0.0 || x > w) return false;

    if (captionExclusions_)
    {
        // 顶栏上的按钮（最小化 / 最大化 / 关闭 / 设置）位置随布局变，所以每次现拉，
        // 宿主不必关心何时重推。这里只回答"落在按钮上吗"，不猜哪个按钮、也不管点击。
        std::vector<WindowChromeRect> rects;
        captionExclusions_(rects);
        for (const auto& r : rects)
        {
            if (x >= r.x && x <= r.x + r.width && y >= r.y && y <= r.y + r.height)
                return false;
        }
    }
    return true;
}

void BorderlessWindowChrome::refreshCursor(double x, double y)
{
    unsigned edges = edgesAt(x, y);
    // 边缘被 overlay 认领（贴边滚动条）：给箭头。滑块上出现拉伸光标是错的。
    if (edges != WindowResizer::kEdgeNone && claimedByUi(x, y))
        edges = WindowResizer::kEdgeNone;
    resizer_.applyCursor(edges);
}

bool BorderlessWindowChrome::isCaptionDoubleClick(double x, double y)
{
    const double now = glfwGetTime();
    const bool same = (now - lastClickTime_) < kDoubleClickSeconds
                      && std::fabs(x - lastClickX_) < kDoubleClickSlop
                      && std::fabs(y - lastClickY_) < kDoubleClickSlop;
    lastClickTime_ = now;
    lastClickX_ = x;
    lastClickY_ = y;
    return same;
}

void BorderlessWindowChrome::toggleMaximize()
{
    if (!window_) return;
    if (glfwGetWindowAttrib(window_, GLFW_MAXIMIZED) != 0) glfwRestoreWindow(window_);
    else                                                  glfwMaximizeWindow(window_);
}

bool BorderlessWindowChrome::beginCaptionDrag(double x, double y)
{
    if (!window_) return false;

#if defined(_WIN32)
    // 交给系统：贴边吸附、双击最大化、跨屏搬运这些自己实现不来，而且这条路走的是
    // 原生拖拽循环，比手算矩形稳。
    HWND hwnd = glfwGetWin32Window(window_);
    if (!hwnd) return false;
    // 捕获要先还回去 —— 系统拖拽循环自己接管指针，我们手里握着它反而收不到消息。
    ReleaseCapture();
    // 这一次按下之后的事件（移动、抬起）全被系统接管，不会再回到本类，所以"按住"
    // 这个信念要当场清掉：留着它会一直压着光标不刷新，直到下一次点击。
    pressed_ = false;
    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
    (void)x;
    (void)y;
    return true;
#else
    // Linux 没有 WM 提供的标题栏可点，拖动只能自己做（不走 _NET_WM_MOVERESIZE：
    // 要多引一份 Xlib）。光标一直压在窗口上，边动边挪，效果和系统拖拽一样（少了吸附）。
    // 最大化时不给拖：像 Windows 那样"一拖就还原"要额外算还原后的落点，先不做。
    if (glfwGetWindowAttrib(window_, GLFW_MAXIMIZED) != 0) return false;
    captionDragging_ = true;
    captionGrabX_ = x;
    captionGrabY_ = y;
    return true;
#endif
}

void BorderlessWindowChrome::updateCaptionDrag(double x, double y)
{
    if (!window_ || !captionDragging_) return;
    int wx = 0;
    int wy = 0;
    glfwGetWindowPos(window_, &wx, &wy);
    // 锚点法：窗口位置 + (当前客户区坐标 - 按下时的客户区坐标)。窗口动了本地坐标
    // 自己会变，所以每次都是绝对重算，不累加，也就不会漂。
    glfwSetWindowPos(window_,
                     wx + static_cast<int>(std::lround(x - captionGrabX_)),
                     wy + static_cast<int>(std::lround(y - captionGrabY_)));
}

bool BorderlessWindowChrome::onMouseButton(const loppe::MouseButtonEvent& e)
{
    if (!window_) return false;
    if (e.pointerId != loppe::kPrimaryPointer) return false;   // 多指触摸不归窗口装饰
    if (e.button != loppe::mouse_button::kLeft) return false;

    const double x = static_cast<double>(e.point.x.value);
    const double y = static_cast<double>(e.point.y.value);

    if (e.action == 1)
    {
        pressed_ = true;
        // 缩放已经开始：后续按下（包括逐帧对账补投的那一条）一律归缩放。
        // 窗口尺寸在变，按下时的热区判定已经不代表现在这个点。
        if (resizer_.active()) return true;

        // ① 边缘（最外那一圈）优先：贴边时"缩放"比"拖动标题栏"更具体，和原生一致。
        //    但边缘要先让给 overlay —— 贴边的滚动条滑块和窗口最外缘是同一块像素。
        const unsigned edges = edgesAt(x, y);
        if (edges != WindowResizer::kEdgeNone)
        {
            if (claimedByUi(x, y))
            {
                refreshCursor(x, y);
                return false;
            }
            resizer_.begin(edges);
            return true;
        }

        // ② 标题栏：拖动 / 双击最大化。
        if (!captionAt(x, y))
        {
            refreshCursor(x, y);
            return false;
        }
        if (isCaptionDoubleClick(x, y))
        {
            toggleMaximize();
            return true;
        }
        return beginCaptionDrag(x, y);
    }

    if (e.action == 0)
    {
        pressed_ = false;
        bool handled = false;
        if (resizer_.active())
        {
            resizer_.end();
            handled = true;
        }
        if (captionDragging_)
        {
            captionDragging_ = false;
            handled = true;
        }
        refreshCursor(x, y);   // 松手这一下按当前落点定形（落在边缘上就给拉伸光标）
        return handled;
    }
    return false;
}

bool BorderlessWindowChrome::onMouseMove(const loppe::MouseMoveEvent& e)
{
    if (!window_) return false;
    if (e.pointerId != loppe::kPrimaryPointer) return false;

    const double x = static_cast<double>(e.point.x.value);
    const double y = static_cast<double>(e.point.y.value);

    if (resizer_.active())
    {
        resizer_.update();
        return true;
    }
    if (captionDragging_)
    {
        updateCaptionDrag(x, y);
        return true;
    }
    // 按住别的东西（滚动条 / 滑块 / 列表行）时不换光标：拖出窗口后光标会停在窗口外面
    // 那一圈"边缘"上，换成拉伸形状等于骗人。
    if (!pressed_)
        refreshCursor(x, y);
    return false;
}

void BorderlessWindowChrome::cancel()
{
    pressed_ = false;
    captionDragging_ = false;
    if (resizer_.active()) resizer_.end();
}

}  // namespace lopperelay
