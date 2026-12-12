/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// long_press.h — 指针长按手势判定状态机
//
// 只做判定（按住多久、有没有挪出容差），不碰文本模型/选区/浮层：
// 触发后要弹什么由宿主控件（Input 的选区工具条）决定。
#pragma once

namespace loppe {
namespace textsel {

class LongPressDetector {
public:
    struct Policy {
        double longPressMs = 450.0;  // 触发阈值（毫秒）
        float  slopDp = 12.0f;       // 位移容差（dp）：按住期间挪出即取消（交给拖选）
    };

    void setPolicy(const Policy& p);
    const Policy& policy() const;

    // 按下：从 nowMs 开始计时，判定基准点为 (x, y)
    void press(double nowMs, float x, float y);
    // 按住期间移动：超出容差即取消挂起判定（正常拖选接管）
    void move(float x, float y);
    // 抬起：取消挂起判定，清触发态
    void release();
    // 不经抬起直接作废（失焦、弹出别的东西等）
    void cancel();

    // 按住且尚未触发/取消
    bool pending() const;
    // 已触发（release()/cancel() 之前一直为真）
    bool fired() const;

    // 每帧推进；nowMs 为单调时钟毫秒。返回 true = 本次刚好触发（只返回一次）。
    bool update(double nowMs);

    // 判定基准点（按下的位置）
    float startX() const;
    float startY() const;

private:
    bool held_ = false;    // 按下..抬起之间
    bool fired_ = false;
    double startMs_ = 0.0;
    float startX_ = 0.0f;
    float startY_ = 0.0f;
    Policy policy_;
};

} // namespace textsel
} // namespace loppe
