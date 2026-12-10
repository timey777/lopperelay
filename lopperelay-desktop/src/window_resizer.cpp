/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// window_resizer.cpp — 见头文件说明
#include "window_resizer.h"

#include <GLFW/glfw3.h>

#include <cmath>

namespace lopperelay {

WindowResizer::WindowResizer(GLFWwindow* window)
    : window_(window)
{
    clearCursors();
}

WindowResizer::~WindowResizer()
{
    // 光标对象由本类持有，必须在本类析构时销毁。宿主得保证窗口与 GLFW 还活着
    // （正常顺序：窗口先关、AppDelegate 后析构，那时 glfwTerminate 还没跑）。
    for (GLFWcursor*& c : cursors_) {
        if (c != nullptr) {
            glfwDestroyCursor(c);
            c = nullptr;
        }
    }
}

void WindowResizer::attach(GLFWwindow* window)
{
    if (window_ == window) return;
    end();
    window_ = window;
    clearCursors();
}

void WindowResizer::setMinSize(int width, int height)
{
    minW_ = width > 0 ? width : 0;
    minH_ = height > 0 ? height : 0;
}

void WindowResizer::begin(unsigned edges)
{
    if (window_ == nullptr || edges == 0u) {
        end();
        return;
    }

    int w = 0, h = 0;
    glfwGetWindowSize(window_, &w, &h);
    if (w <= 0 || h <= 0) {
        end();
        return;
    }

    glfwGetWindowPos(window_, &startX_, &startY_);
    startW_ = w;
    startH_ = h;

    // 光标转成屏幕坐标（窗口位置 + 客户区内偏移）。必须存绝对坐标：窗口在缩放过程中
    // 一直在动，存相对坐标的话它会跟着窗口漂，差值就不再是鼠标的位移。
    double relX = 0.0, relY = 0.0;
    glfwGetCursorPos(window_, &relX, &relY);
    startCursorX_ = static_cast<double>(startX_) + relX;
    startCursorY_ = static_cast<double>(startY_) + relY;

    edges_ = edges;
}

void WindowResizer::update()
{
    if (!active()) return;

    int curX = 0, curY = 0;
    glfwGetWindowPos(window_, &curX, &curY);
    int curW = 0, curH = 0;
    glfwGetWindowSize(window_, &curW, &curH);
    if (curW <= 0 || curH <= 0) {
        end();
        return;
    }

    double relX = 0.0, relY = 0.0;
    glfwGetCursorPos(window_, &relX, &relY);
    const double mouseX = static_cast<double>(curX) + relX;
    const double mouseY = static_cast<double>(curY) + relY;

    const int dx = static_cast<int>(std::lround(mouseX - startCursorX_));
    const int dy = static_cast<int>(std::lround(mouseY - startCursorY_));

    // 从**起点**重算，不累加：丢一帧只是这一帧没动，下一帧自己会对上。
    int left   = startX_;
    int top    = startY_;
    int right  = startX_ + startW_;
    int bottom = startY_ + startH_;
    if (edges_ & kEdgeLeft)   left   += dx;
    if (edges_ & kEdgeRight)  right  += dx;
    if (edges_ & kEdgeTop)    top    += dy;
    if (edges_ & kEdgeBottom) bottom += dy;

    // 最小尺寸：钳住正在被拖的那条边，另一边不动。
    if (minW_ > 0 && right - left < minW_) {
        if (edges_ & kEdgeLeft) left = right - minW_;
        else                    right = left + minW_;
    }
    if (minH_ > 0 && bottom - top < minH_) {
        if (edges_ & kEdgeTop) top = bottom - minH_;
        else                   bottom = top + minH_;
    }

    const int newW = right - left;
    const int newH = bottom - top;
    if (newW <= 0 || newH <= 0) return;

    // GLFW 没有"一次改整个矩形"的接口，所以分两步：先尺寸、后位置。
    // 顺序不能反 —— glfwSetWindowSize 保持左上角不动，先按旧左上角把宽度算出来，
    // 再落到新左上角，右/下边界才停在它该在的地方（拖左边时尤其是这样）。
    // 两步都在同一次事件处理里，中间不出图。
    if (newW != curW || newH != curH) glfwSetWindowSize(window_, newW, newH);
    if (left != curX || top != curY)  glfwSetWindowPos(window_, left, top);
}

void WindowResizer::end()
{
    edges_ = 0u;
}

void WindowResizer::applyCursor(unsigned edges)
{
    if (window_ == nullptr) return;
    if (cursorReady_ && edges == cursorEdges_) return;   // 形状没变，别重复设
    cursorReady_ = true;
    cursorEdges_ = edges;

    const bool left   = (edges & kEdgeLeft) != 0u;
    const bool right  = (edges & kEdgeRight) != 0u;
    const bool top    = (edges & kEdgeTop) != 0u;
    const bool bottom = (edges & kEdgeBottom) != 0u;

    GLFWcursor* cursor = nullptr;   // nullptr = 系统默认箭头
    if ((left && top) || (right && bottom))      cursor = ensureCursor(0, GLFW_RESIZE_NWSE_CURSOR);
    else if ((right && top) || (left && bottom)) cursor = ensureCursor(1, GLFW_RESIZE_NESW_CURSOR);
    else if (left || right)                      cursor = ensureCursor(2, GLFW_RESIZE_EW_CURSOR);
    else if (top || bottom)                      cursor = ensureCursor(3, GLFW_RESIZE_NS_CURSOR);

    glfwSetCursor(window_, cursor);
}

GLFWcursor* WindowResizer::ensureCursor(int slot, int shape)
{
    GLFWcursor*& c = cursors_[slot];
    if (c == nullptr) c = glfwCreateStandardCursor(shape);
    return c;
}

void WindowResizer::clearCursors()
{
    cursorReady_ = false;
    cursorEdges_ = 0u;
}

}  // namespace lopperelay
