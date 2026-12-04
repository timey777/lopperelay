/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// ime.h — 输入法（IME）接线：把「文字插入点在哪」告诉系统，并把组字串转给宿主。
//
// 内部头（不对外导出）：宿主的入口是 Window::setImeCaretRect / setImePreeditCallback。
#pragma once

struct GLFWwindow;

namespace loppe {
namespace ime {

// 组字串变化回调：utf8 为空 = 组字结束/取消；caretCp = 组字串内光标（码点，-1 = 末尾）。
using PreeditFn = void (*)(GLFWwindow*, const char* utf8, int caretCp);

// 建窗之后调用一次（装上平台钩子）；销毁窗口前 Detach。
void Attach(GLFWwindow* window);
void Detach(GLFWwindow* window);

// 插入点位置（窗口客户区 DIP）。active=false 表示插入点消失（焦点不在文字输入目标上），
// 此时坐标忽略。同一状态/位置重复调用不产生系统开销。
// active=true：系统的候选窗/组字窗贴到这里；active=false：停止报位置（输入法按默认位置显示）。
void SetCaretRect(GLFWwindow* window, bool active, float x, float y, float height);

// 全局唯一（引擎同一进程只有一个主窗口参与输入法）。
void SetPreeditCallback(PreeditFn fn);

} // namespace ime
} // namespace loppe
