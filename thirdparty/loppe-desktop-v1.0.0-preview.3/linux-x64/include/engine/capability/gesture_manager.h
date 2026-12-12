/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include <cmath>
#include <functional>
#include <utility>

#include "engine/core/coordinate_types.h"
#include "engine/core/input_source.h"
#include "engine/core/pointer_slots.h"

namespace loppe {

struct GestureEvent {
    enum class Type { Pan, Zoom, Rotate };
    Type type = Type::Pan;
    LogicalPointDp center{};
    float dx = 0.0f;          // Pan 增量（dp）
    float dy = 0.0f;
    float scaleDelta = 0.0f;  // Zoom：距离比 - 1
    float angleDelta = 0.0f;  // Rotate：弧度增量
};

/** @brief 双指手势识别：平移 / 缩放 / 旋转；接管时对已认领的指针发 Cancel。 */
class GestureManager {
public:
    using Handler = std::function<void(const GestureEvent&)>;
    using CancelHandler = std::function<void(int pointerId)>;

    void setHandler(Handler handler) { handler_ = std::move(handler); }
    void setCancelHandler(CancelHandler handler) { cancel_ = std::move(handler); }

    // 返回 true = 这根指针已被手势接管，调用方不要再派发给控件
    bool onPointerDown(int pointerId, const LogicalPointDp& point, InputSource source);
    bool onPointerMove(int pointerId, const LogicalPointDp& point, InputSource source);
    void onPointerUp(int pointerId);

private:
    struct Finger {
        bool down = false;
        LogicalPointDp point{};
    };

    void baseline();
    void emit(const GestureEvent& e);

    PointerSlots<Finger> fingers_;
    int first_ = kPrimaryPointer;
    int second_ = kPrimaryPointer;
    bool armed_ = false;    // 恰好两根手指按着，才允许进入手势判定
    bool active_ = false;
    GestureEvent::Type mode_ = GestureEvent::Type::Pan;
    LogicalPointDp lastCenter_{};
    float lastDist_ = 0.0f;
    float lastAngle_ = 0.0f;
    LogicalPointDp baseCenter_{};   // 手势起手基线：判定类型用累计变化，不用相邻帧增量
    float baseDist_ = 0.0f;
    float baseAngle_ = 0.0f;
    Handler handler_;
    CancelHandler cancel_;
};

} // namespace loppe
