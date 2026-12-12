/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

namespace loppe {

// ── 指针身份 ───────────────────────────────────────────────────────────────
// 0 = 鼠标（也用于单点触摸与笔）；1..kMaxPointers-1 = 其余手指。
// 事件结构体（MouseButtonEventT / MouseMoveEventT）都带 pointerId。
constexpr int kPrimaryPointer = 0;

// 同时按住的指针上限。越界的 id 归到 kPrimaryPointer。
constexpr int kMaxPointers = 10;

inline bool IsValidPointerId(int id) { return id >= 0 && id < kMaxPointers; }

// 任意 id → 合法下标（越界归主指针）。按 pointerId 索引状态前先过它。
inline int PointerSlotOf(int id) { return IsValidPointerId(id) ? id : kPrimaryPointer; }

// 指针事件阶段。控件一般不直接看：鼠标类事件用 `action`（1 按下 / 0 抬起），取消看 `cancelled`。
enum class PointerPhase {
    Down,
    Move,
    Up,
    Cancel,
};

} // namespace loppe
