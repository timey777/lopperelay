/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include "engine/core/input_source.h"

struct GLFWwindow;

namespace loppe {

// action: 1 = 按下，0 = 抬起，-1 = 移动，2 = 取消。
using XIInject = void (*)(int pointerId, int action, double x, double y,
                          InputSource source);

// Window 平台层内部调用；非 Linux X11 平台是空实现。
bool installX11Touch(GLFWwindow* window, XIInject inject);

// Window::pollEvents() 内调用，处理 XI2 触摸队列。
void pollX11Touch();

// 窗口销毁前调用；重复调用安全。
void shutdownX11Touch();

} // namespace loppe
