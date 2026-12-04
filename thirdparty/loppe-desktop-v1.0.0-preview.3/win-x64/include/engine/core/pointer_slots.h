/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include <array>

#include "engine/core/pointer.h"

namespace loppe {

/** @brief 每根指针一份的槽位表（下标 = pointerId）；越界 id 归 kPrimaryPointer。
 *
 * T 需可默认构造、可移动赋值。
 */
template <typename T>
class PointerSlots {
public:
    using Value = T;

    static constexpr int capacity() { return kMaxPointers; }

    // 任意 pointerId → 槽下标（越界归主指针），转发 PointerSlotOf
    static int slotOf(int pointerId) { return PointerSlotOf(pointerId); }

    // 按 pointerId 取槽（越界归主指针）
    T&       operator[](int pointerId)       { return slots_[slotOf(pointerId)]; }
    const T& operator[](int pointerId) const { return slots_[slotOf(pointerId)]; }

    // 按下标取槽：index 必须已合法
    T&       atIndex(int index)       { return slots_[index]; }
    const T& atIndex(int index) const { return slots_[index]; }

    // 复位一根 / 全部（槽里的 unique_ptr 等会一起释放）
    void reset(int pointerId) {
        slots_[slotOf(pointerId)] = T{};
    }
    void resetAll() {
        for (T& s : slots_) s = T{};
    }

    // 遍历所有槽（含空槽）
    template <typename F> void forEach(F&& f) {
        for (T& s : slots_) f(s);
    }
    template <typename F> void forEach(F&& f) const {
        for (const T& s : slots_) f(s);
    }
    // 带下标遍历：需要 pointerId（发事件 / 记日志）时用
    template <typename F> void forEachIndexed(F&& f) {
        for (int i = 0; i < kMaxPointers; ++i) f(i, slots_[i]);
    }

    // 有没有槽满足条件
    template <typename Pred> bool any(Pred&& pred) const {
        for (const T& s : slots_)
            if (pred(s)) return true;
        return false;
    }

    // 没有任何槽满足（表空为真）
    template <typename Pred> bool none(Pred&& pred) const { return !any(pred); }

    // 满足条件的槽数
    template <typename Pred> int countIf(Pred&& pred) const {
        int n = 0;
        for (const T& s : slots_)
            if (pred(s)) ++n;
        return n;
    }

    // 第一个满足条件的 pointerId；没有 → fallback
    template <typename Pred>
    int firstWhere(Pred&& pred, int fallback = kPrimaryPointer) const {
        for (int i = 0; i < kMaxPointers; ++i)
            if (pred(slots_[i])) return i;
        return fallback;
    }

private:
    std::array<T, kMaxPointers> slots_{};
};

} // namespace loppe
