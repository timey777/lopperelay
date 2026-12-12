/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include <unordered_map>

#include "engine/core/pointer.h"

namespace loppe {

class AbstractControl;

/** @brief 「本次手势里哪个控件被按住」：控件 → 指针位掩码，抬起只消自己那一位。
 *
 * 每个事件域一份，组合进 UIEventSystem。
 */
class PressRegistry {
public:
    // 记一次按下（同一控件同一指针重复记账是幂等的）
    void press(AbstractControl* ctrl, int pointerId) {
        if (!ctrl) return;
        presses_[ctrl] |= bitOf(pointerId);
    }

    // 这个控件是不是被**这一根**指针按住
    bool contains(AbstractControl* ctrl, int pointerId) const {
        if (!ctrl) return false;
        const auto it = presses_.find(ctrl);
        return it != presses_.end() && (it->second & bitOf(pointerId)) != 0;
    }

    // 这个控件是不是被**任意**指针按住（不关心是谁时用）
    bool contains(AbstractControl* ctrl) const {
        if (!ctrl) return false;
        const auto it = presses_.find(ctrl);
        return it != presses_.end() && it->second != 0;
    }

    bool empty() const { return presses_.empty(); }

    void clear() { presses_.clear(); }

    // 摘掉某控件的全部记录（节点移除时用）
    void forget(AbstractControl* ctrl) {
        if (ctrl) presses_.erase(ctrl);
    }

    // 只消掉某根指针的位，其它指针的记录保留（该指针抬起 / 被取消时用）
    void release(int pointerId) {
        const unsigned bit = bitOf(pointerId);
        for (auto it = presses_.begin(); it != presses_.end();) {
            it->second &= ~bit;
            if (it->second == 0) it = presses_.erase(it);
            else ++it;
        }
    }

private:
    static unsigned bitOf(int pointerId) {
        return 1u << static_cast<unsigned>(PointerSlotOf(pointerId));
    }

    std::unordered_map<AbstractControl*, unsigned> presses_;
};

} // namespace loppe
