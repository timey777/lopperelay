/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// input_scrollbars.h — 文本控件的 overlay 滚动条宿主
//
// 持有纵/横两条 overlay 滚动条的生命周期与可见性规则：
// · 仅多行（textarea）才有——单行输入恒无（超宽文本靠光标跟随内部平移）；
// · 纵向 = 内容高于视口；横向 = 不自动换行且内容宽于文字区。
// 以组合方式放进文本控件；构造后接线钩子再使用。
#pragma once

#include <functional>
#include <memory>

#include "loppe_export.h"

namespace loppe {

class AbstractControl;
class ScrollbarControl;
class Scene;

class LOPPE_API InputScrollbars {
public:
    InputScrollbars() = default;
    ~InputScrollbars() = default;

    // ── 接线钩子（宿主控件构造时装好）──
    std::function<AbstractControl*()> host;        // 滚动条挂的宿主控件（setParent）
    std::function<Scene*()> hostScene;             // Scene（setScene 同步给滚动条）
    std::function<bool()> multiline;               // 多行（单行恒无条）
    std::function<bool()> wrap;                    // 多行时是否自动换行
    std::function<float()> totalContentHeight;     // 内容总高（含 padding）
    std::function<float()> totalContentWidth;      // 内容总宽（含 padding）
    std::function<float()> viewportHeight;         // 视口高（控件 bounds 高）
    std::function<float()> innerWidth;             // 文字区宽（去左右 padding）

    // 懒创建（无 ControlFactory 的最小宿主不建，宿主照常可用）
    void ensureCreated();
    // 按内容/视口尺寸刷新可见性（宿主排版更新后调用）
    void updateVisibility();
    // Scene 变化时同步给两条滚动条
    void syncScene();
    // 是否可显示（宿主渲染时按 maxScroll 再判）
    bool hasV() const;
    bool hasH() const;

    // 条本体（宿主渲染/事件命中用；可能为空——最小宿主不创建）
    std::shared_ptr<ScrollbarControl> v;
    std::shared_ptr<ScrollbarControl> h;
};

} // namespace loppe
