/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include <string>

#include "engine/core/coordinate_types.h"
#include "engine/core/input_source.h"
#include "engine/core/pointer.h"

namespace loppe {

// 指针按键编号（取值与 GLFW 一致）。判键就写 mouse_button::kLeft 这类名字，别写裸 0/1/2。
namespace mouse_button
{
    constexpr int kLeft = 0;     // 主键：只有它会派发 Click
    constexpr int kRight = 1;    // 次键：上下文菜单
    constexpr int kMiddle = 2;
}

// 指针按键事件。坐标空间由模板参数决定（点位用哪个空间，就取哪个别名）。
template <typename PointT>
struct MouseButtonEventT {
    PointT point{};
    int button = mouse_button::kLeft;   // 按键编号，见 mouse_button::kXxx
    int action = 0;   // GLFW：1 = 按下，0 = 抬起
    int mods = 0;     // GLFW 修饰键位（SHIFT / CONTROL / ALT / SUPER）
    // 这次事件的来源（触摸/鼠标）：宿主逐事件填，Unspecified = 沿用最近一次指针来源。
    InputSource source = InputSource::Unspecified;
    // 哪根指针产生的事件：默认主指针，单点宿主不用填，多点宿主逐事件透传。
    int pointerId = kPrimaryPointer;
    // 抬起被取消（手势接管 / 掌压 / 设备拔出）：不产生 Click。见 pointers().cancel(id)。
    bool cancelled = false;
};

// 指针移动事件。
template <typename PointT>
struct MouseMoveEventT {
    PointT point{};
    InputSource source = InputSource::Unspecified;   // 同上
    int pointerId = kPrimaryPointer;                 // 同上（哪根指针在动）
};

// 滚轮事件：滚动增量（逻辑 DIP）。
template <typename DeltaT>
struct ScrollEventT {
    DeltaT delta{};
};

// 键盘按键事件（key / scancode / action / mods 均为 GLFW 原生编码）。
struct KeyEvent {
    int key = 0;
    int scancode = 0;
    int action = 0;   // GLFW：1 = 按下，0 = 抬起，2 = 重复
    int mods = 0;
};

// 文本输入事件：一个 UTF-32 码点。
struct CharEvent {
    unsigned int codepoint = 0;
};

// 输入法预编辑（组字）事件：text = 组字串（UTF-8，可为空 = 组字结束/取消），
// caret = 组字串内的光标位置（码点，-1 = 末尾）。组字串不进文档，只用于临时显示。
struct PreeditEvent {
    std::string text;
    int         caret = -1;
};

// 窗口/场景逻辑坐标（LogicalPointDp）
using MouseButtonEvent = MouseButtonEventT<LogicalPointDp>;
using MouseMoveEvent = MouseMoveEventT<LogicalPointDp>;
using ScrollEvent = ScrollEventT<LogicalScrollDeltaDp>;

// 控件本地坐标（ControlLocalPointDp）
using ControlLocalMouseButtonEvent = MouseButtonEventT<ControlLocalPointDp>;
using ControlLocalMouseMoveEvent = MouseMoveEventT<ControlLocalPointDp>;
using ControlLocalScrollEvent = ScrollEventT<ControlLocalScrollDeltaDp>;

// 父控件本地坐标（ParentLocalPointDp）
using ParentLocalMouseButtonEvent = MouseButtonEventT<ParentLocalPointDp>;
using ParentLocalMouseMoveEvent = MouseMoveEventT<ParentLocalPointDp>;

// 指针词汇别名：同一结构体，多点场景下按「指针事件」来读。两个名字等价。
using PointerEvent = MouseButtonEvent;
using ControlLocalPointerEvent = ControlLocalMouseButtonEvent;

} // namespace loppe
