/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include "engine/core/pointer_slots.h"

namespace loppe {

/** @brief 触摸拖动的记账，每根指针一份；组合进 ContainerControl，读写走 drags_.of(id)。 */
class DragSessions {
public:
    struct Session {
        bool  pending = false;       // 已按下，还没超过阈值
        bool  panning = false;       // 已超过阈值，正在拖
        float startX = 0.0f;         // 按下点（控件本地坐标）
        float startY = 0.0f;
        float startScrollX = 0.0f;   // 按下时的滚动偏移
        float startScrollY = 0.0f;

        bool active() const { return pending || panning; }
    };

    Session&       of(int pointerId)       { return slots_[pointerId]; }
    const Session& of(int pointerId) const { return slots_[pointerId]; }

    // 只复位**这一根**指针的记账（按下时初始化、抬起时清空都走它）
    void reset(int pointerId) { slots_.reset(pointerId); }

    // 还有没有哪根指针正在拖/预备拖
    bool anyActive() const {
        return slots_.any([](const Session& s) { return s.active(); });
    }

private:
    PointerSlots<Session> slots_;
};

} // namespace loppe
