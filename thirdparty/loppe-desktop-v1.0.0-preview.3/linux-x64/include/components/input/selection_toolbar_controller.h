/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// selection_toolbar_controller.h — 触摸选区工具条控制器（何时弹 / 收 / 按钮编排）
//
// 以组合方式放进文本控件：构造后接线钩子再使用。视觉控件 SelectionToolbar
// 挂在 Scene 的 overlay 层。输入源门槛（触摸才弹、桌面鼠标不弹）由宿主控件
// 在调用点判断，本类不感知输入源。
#pragma once

#include <functional>
#include <memory>

#include "components/uitypes.h"
#include "components/input/long_press.h"

namespace loppe {

class Scene;
class SelectionToolbar;

class LOPPE_API SelectionToolbarController {
public:
    SelectionToolbarController();
    // 析构自动摘条
    ~SelectionToolbarController();

    SelectionToolbarController(const SelectionToolbarController&) = delete;
    SelectionToolbarController& operator=(const SelectionToolbarController&) = delete;

    // ── 接线钩子（宿主控件构造时装好；未接线的按「无」处理）──
    std::function<bool()> hasText;         // 文本非空（长按条要不要「全选」钮）
    std::function<bool()> hasSelection;    // 当前是否有选区
    std::function<bool()> isAllSelected;   // 全文已选（选区条不再放「全选」钮）
    std::function<bool()> canPaste;        // 剪贴板可粘贴（决定「粘贴」钮）
    std::function<bool()> hostActive;      // 宿主仍持有焦点（false = 自动收条）
    std::function<ui::Rect()> anchorRect;  // 选区/光标锚点矩形（屏幕坐标，落位用）
    std::function<Scene*()> hostScene;     // overlay 层所在 Scene；无 Scene 不弹
    // 工具条按钮动作：剪切/粘贴由控制器先收条再回调；复制不动选区（条保留并重排）；
    // 全选后仍是选中态（条保留并重排，补上剪切/复制钮）
    std::function<void()> doSelectAll;
    std::function<void()> doCut;
    std::function<void()> doCopy;
    std::function<void()> doPaste;

    // ── 弹/收 ──
    // 弹条：withSelection=true = 选区条（剪切/复制/粘贴…），false = 长按条（全选/粘贴…）
    void show(bool withSelection);
    // 收条（未弹时为空操作）
    void hide();
    bool visible() const;

    // ── 长按手势（宿主在按下/移动/抬起/失焦时转发；仅触摸源需要调）──
    // 按下：从 nowMs 开始计时，判定基准点 (x, y)
    void longPressStart(double nowMs, float x, float y);
    // 挂起中的指针移动：挪出容差取消长按（正常拖选接管）；未挂起时为空操作
    void longPressMoveIfPending(float x, float y);
    // 抬起：取消挂起判定，清触发态
    void longPressRelease();
    // 不经抬起直接作废（失焦等）
    void longPressCancel();
    // 长按已触发（触发后拖选冻结，直到抬起）
    bool longPressFired() const;

    // 每帧推进：长按到时弹长按条；条开着时失焦 / 选区条对应选区已消失 → 自动收条。
    // 返回 true = 下帧仍需 tick（长按挂起中或条开着）。
    bool tick(double nowMs);

private:
    void ensureCreated();

    textsel::LongPressDetector longPress_;   // 按住判定（时钟由宿主在调用点注入）
    std::shared_ptr<SelectionToolbar> toolbar_;   // 懒创建（挂在 Scene overlay 层）
    bool open_ = false;                      // 工具条当前已挂到 overlay 层
    bool forSelection_ = false;              // true=选区条（选区消失即收）false=长按条
};

} // namespace loppe
