/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include "engine/core/coordinate_types.h"
#include "engine/core/pointer.h"

namespace loppe {

class UIEventSystem;
struct ResolvedNode;

// 触摸「点按 ↔ 拖动」的分界（逻辑像素，任一轴）：位移没到它算点按。
// 与容器拖内容滚动共用同一口径。
inline constexpr float kTouchDragSlopDp = 4.0f;

/** @brief 触摸「候补焦点」：按下只记账，短按抬起才真正聚焦（与控件类型无关）。
 *
 * 用途：触摸按下不立刻把焦点移进目标控件，让「按下 → 往下拖」先被滚动容器接走；
 * 没拖走（短按）才聚焦，此时宿主才会弹软键盘。当前调用方是文本输入框（会弹键盘），
 * 但对任何可聚焦控件语义都成立。
 *
 * 用法：begin() 记候补 → 移动时 movedBeyond() 判是否已算拖动 → 抬起 finalize()。
 * 同一时刻只保留一根指针，重复 begin() 覆盖前一次。非线程安全，只在指针派发路径上调用。
 */
class TouchFocusGate {
public:
    // 记一次候补：pointerId 抬起时若没拖走、也没被取消，就把焦点交给 node。
    void begin(int pointerId, ResolvedNode* node, UIEventSystem* stateSystem,
               const LogicalPointDp& start);

    // 作废当前候补（不聚焦）。
    void clear();

    // 当前候补是不是这根指针的。
    bool matches(int pointerId) const;

    // 相对 begin() 的按下点，位移是否已达 kTouchDragSlopDp。
    bool movedBeyond(const LogicalPointDp& point) const;

    // 抬起收尾：没拖走且 !cancelled → 聚焦 node 并返回 true；无论结果都会清空。
    bool finalize(int pointerId, const LogicalPointDp& point, bool cancelled);

    // 候补节点（移除节点时比对用）；没有候补时为 nullptr。
    ResolvedNode* node() const { return active_ ? node_ : nullptr; }

    // begin() 记下的按下点（补发合成事件时要用起手位置）；没有候补时是全零。
    const LogicalPointDp& start() const { return start_; }

    bool active() const { return active_; }

private:
    int pointerId_ = kPrimaryPointer;
    ResolvedNode* node_ = nullptr;
    UIEventSystem* stateSystem_ = nullptr;
    LogicalPointDp start_{};
    bool active_ = false;
};

} // namespace loppe
