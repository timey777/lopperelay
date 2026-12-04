/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "engine/core/coordinate_types.h"
#include "engine/core/pointer_slots.h"

namespace loppe {

class IInputCaptureTarget;
class ResolvedNode;

/** @brief Scene 的指针账本：每根指针一份状态 + 主指针 + 正在派发的那根；组合进 Scene。
 *
 * 控件 captureMouse() 写的是「正在派发的那根」的槽；越界 id 归主指针。
 */
class PointerRegistry {
public:
    // 每根指针一份的运行时状态
    struct Slot {
        // 按下时的命中路径：抬起 / 取消按它派发
        std::vector<ResolvedNode*> hitPath;
        // 这根指针的捕获（拖拽 / 拖选）。控件回调里的 captureMouse() 写它。
        std::unique_ptr<IInputCaptureTarget> capture;
        // 这根指针最后已知的位置：取消时用它把 cancelled 抬起发回原处
        LogicalPointDp lastPoint{};
        bool down = false;
    };

    PointerRegistry();
    ~PointerRegistry();
    PointerRegistry(const PointerRegistry&) = delete;
    PointerRegistry& operator=(const PointerRegistry&) = delete;

    // 任意 id → 合法 pointerId（越界归主指针），同 PointerSlots::slotOf
    static int normalize(int pointerId) { return PointerSlots<Slot>::slotOf(pointerId); }

    // ── 按下 / 抬起 ────────────────────────────────────────────────────────
    // 记下这根指针按下：置 down、记按下点；表里原本没有指针按着时它成为主指针
    void press(int pointerId, const LogicalPointDp& at);

    // 记下这根指针抬起：只清它自己的 down / 命中路径 / 捕获，主指针让给下一根还按着的
    void lift(int pointerId);

    // 全部收回（换场景 / 失焦 / 换文档）
    void releaseAll();

    // 取消 / 只收回一根时通知控件的出口（持有者注入，在状态被清之前调用；cancelled = 发取消抬起）
    using ReleaseHandler = std::function<void(int pointerId, Slot& slot, bool cancelled)>;
    void setReleaseHandler(ReleaseHandler handler) { releaseHandler_ = std::move(handler); }

    // 取消一根指针（手势接管 / 掌压 / 设备拔出）：发 cancelled 抬起后只清这一根
    void cancel(int pointerId);

    // 只收回一根指针的指针态（cancel 的「不发事件」版）
    void release(int pointerId);

    // 主指针：第一根按下的那根，独占 Active / Focus / hover。没有指针按着时残留最后的值。
    int primary() const { return primary_; }

    bool isDown(int pointerId) const { return slots_[pointerId].down; }
    int  count() const { return slots_.countIf([](const Slot& s) { return s.down; }); }
    bool anyDown() const { return slots_.any([](const Slot& s) { return s.down; }); }
    // 下一根还按着的指针；一根都没有 → kPrimaryPointer
    int  firstDown() const {
        return slots_.firstWhere([](const Slot& s) { return s.down; });
    }

    // ── 槽位 ──────────────────────────────────────────────────────────────
    Slot&       slot(int pointerId)       { return slots_[pointerId]; }
    const Slot& slot(int pointerId) const { return slots_[pointerId]; }

    // 「正在派发哪根指针」的作用域（RAII，可嵌套）：构造进入，析构还原上一层
    class DispatchScope {
    public:
        DispatchScope(PointerRegistry& table, int pointerId)
            : table_(table), prev_(table.dispatching_) {
            table_.dispatching_ = PointerSlots<Slot>::slotOf(pointerId);
        }
        ~DispatchScope() { table_.dispatching_ = prev_; }
        DispatchScope(const DispatchScope&) = delete;
        DispatchScope& operator=(const DispatchScope&) = delete;

    private:
        PointerRegistry& table_;
        int prev_;
    };

    int dispatchingId() const { return dispatching_; }
    // 正在派发的那根指针的槽（captureMouse / clearMouseCapture / getMouseCapture 用）
    Slot&       dispatchingSlot()       { return slots_[dispatching_]; }
    const Slot& dispatchingSlot() const { return slots_[dispatching_]; }

    // 节点被移除：放掉指向它的捕获、把它从所有指针的命中路径里摘掉
    void forgetNode(ResolvedNode* node);

private:
    // 先通知（handler），再清这一根
    void notifyAndLift(int pointerId, bool cancelled);

    PointerSlots<Slot> slots_;
    ReleaseHandler releaseHandler_;
    int primary_ = kPrimaryPointer;
    int dispatching_ = kPrimaryPointer;
};

} // namespace loppe
