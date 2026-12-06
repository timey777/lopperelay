/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once
// 窗口图标（任务栏 / Alt-Tab / 窗口左上角）。传 PNG 字节即可，解码和平台适配都在引擎里。

#include <cstddef>

struct GLFWwindow;

namespace loppe {

// 用 PNG 字节设置窗口图标。失败（不是 PNG、窗口还没建、平台不支持）返回 false，窗口保持原图标。
bool SetWindowIconFromPng(GLFWwindow* window, const unsigned char* png, std::size_t size);

// 自动兜底：Windows 用 exe 资源段里的 ICON，其它平台用资源根下的 assets/icon.png；没有就跳过。
// Application::run 已经调用过，通常不用管。
void ApplyAutomaticWindowIcon(GLFWwindow* window);

} // namespace loppe
