/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// pointer_ledger.h
#pragma once

namespace loppe {

// 指针投递账本：记录哪些输入已经投递到场景。
//   记账：buttonDelivered / touchDelivered / moveDelivered（投递出口调用）
//   查询：heldButtons / anyHeld / movePending
//   对账：missingReleases / missingPresses（与平台采样到的物理状态求差集）
// 只记账，不派发、不改场景。
class PointerLedger {
public:
    // 参与对账的按键数：左 / 右 / 中（位序同 GLFW 按钮号）。更多键不入账。
    static constexpr int kButtonCount = 3;

    // 记一次按键投递。button 为 GLFW 按钮号；前三键之外不入账。
    void buttonDelivered(int button, bool pressed);

    // 记一次触摸投递。action：1 按下 / 0 抬起 / 2 取消。
    void touchDelivered(int action);

    // 记一次移动投递（窗口坐标，像素）。
    void moveDelivered(double x, double y);

    // 丢弃账面，不派发。窗口失焦时用。
    void forgetButtons();
    void forgetTouches();

    // 已投递按下、还没投递释放的键位。
    unsigned int heldButtons() const;

    // 按键或触摸任一按着。
    bool anyHeld() const;

    // 这个位置还要不要投一次移动（没投过 / 换位置了）。
    bool movePending(double x, double y) const;

    // 账面按着、物理已松开 —— 该补的抬起。
    unsigned int missingReleases(unsigned int physicalHeld) const;

    // 物理按着、账面没记 —— 该补的按下。
    unsigned int missingPresses(unsigned int physicalHeld) const;

private:
    unsigned int held_{ 0u };   // 位定义同 PointerState::held（bit0 左 / bit1 右 / bit2 中）
    int touches_{ 0 };          // 已按下、未抬起的触摸点数
    double lastX_{ 0.0 };       // 最近一次投递的窗口坐标（像素）
    double lastY_{ 0.0 };
    bool moved_{ false };       // 是否投过移动（false 时 lastX/Y 无意义）
};

} // namespace loppe
