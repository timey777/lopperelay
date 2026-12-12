/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// X11 指针采样（Window::pointerState 的 X11 后端）。
#pragma once

struct GLFWwindow;

// 查当前指针状态：x/y = 相对窗口客户区（像素），heldButtons = 实际按住的键位
// （bit0=左 / bit1=右 / bit2=中，与 loppe::PointerState::held 同一口径）。
// 返回 false = 查不到（指针在其它屏幕 / 该平台无实现）。
bool loppeQueryX11PointerState(GLFWwindow* win, double* x, double* y, unsigned int* heldButtons);
