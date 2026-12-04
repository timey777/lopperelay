/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// selection_toolbar.h — 文本选区工具条（全选 / 剪切 / 复制 / 粘贴 浮层按钮条）
//
// 由 Input 在触摸选中/长按时弹到 overlay 层（ControlManager::addOverlayControl），
// bounds 用屏幕坐标直接落位（PlacePopup 的产物）；动作执行通过 onAction 回调交回
// 宿主控件，本控件不碰文本模型。
#pragma once

#include <functional>
#include <vector>

#include "abstract_control.h"

namespace loppe {

class Scene;

class LOPPE_API SelectionToolbar : public AbstractControl {
public:
    enum class Action {
        SelectAll,   // 全选
        Cut,         // 剪切
        Copy,        // 复制
        Paste,       // 粘贴
    };

    // ── overlay 层挂载/摘除（ControlManager 的薄封装）────────────────
    // attach 成功 = 已挂到 scene 的 overlay 层（重复挂同一份返回 false）；
    // 无场景/无控制管理器返回 false。detach 幂等，顺带请求一次重绘。
    // 独立成静态接口是给 input_min 这类不编 ControlManager 的最小宿主一个
    // 可打桩的稳定接缝（Input 只经这里碰 overlay，不直接 include control_manager.h）。
    static bool attachToOverlay(Scene* scene, const std::shared_ptr<SelectionToolbar>& toolbar);
    static void detachFromOverlay(Scene* scene, const std::shared_ptr<SelectionToolbar>& toolbar);

    // 按钮从左到右的排布（重复项按出现顺序各画一个）
    void setActions(const std::vector<Action>& actions);
    const std::vector<Action>& actions() const;

    // 按钮被点下（按下+抬起都落在同一颗上）时回调一次
    std::function<void(Action)> onAction;

    // 整条尺寸（按钮数 × 固定键宽；落位与命中同一口径）
    float toolbarWidth() const;
    float toolbarHeight() const;

    // 第 index 颗按钮的矩形（控件本地坐标，dp；index 越界返回空矩形）
    ui::Rect buttonRect(int index) const;
    // 点落在哪颗按钮上；-1 = 不在任何按钮上（含整条之外）
    int buttonIndexAt(float localX, float localY) const;

    // ---- AbstractControl ----
    void onRender(DisplayList& displayList, const ui::Rect& clip) const override;
    std::string getTypeName() const override;

protected:
    // overlay 层会把每条鼠标事件喂给每个弹层（不做命中预筛），所以框外必须放行；
    // 框内整条吃掉（按下/抬起都收，不穿透到输入框）
    bool handleLocalMouseButton(const ControlLocalMouseButtonEvent& e) override;

private:
    static constexpr float kButtonWidth = 56.0f;
    static constexpr float kButtonHeight = 36.0f;

    std::vector<Action> actions_;
    int pressedIndex_ = -1;   // 按住中的按钮（-1 = 无）
};

} // namespace loppe
