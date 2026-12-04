#pragma once
// ═══════════════════════════════════════════════════════════════════
// editor/dialog_drag.h — 让弹窗卡片能用鼠标拖走（引擎拖拽能力的 app 侧接线）
//
// 引擎里现成的机制（engine/capability/）：DragManager 在鼠标按下时按命中路径找
// DragHandleCap，拿到它 owner 上的 DraggableCap 就开拖；拖拽期间只改**视觉偏移**
// （不触发重排），松手时把偏移并进节点样式（anchor:center 会在起拖时自动换算成
// top-left + 绝对偏移，所以卡片不会跳）。app 侧要做的只是把两个 cap 挂到节点上 ——
// 本文件就是这一步，别各自手写。
//
// 用法（卡片挂载后调一次；弹窗卡片必须是 overlay 卡片）：
// **拖动区 = 顶栏那一块**（用户 2026-10-14 定：卡片分 head/body 两块，只有 head 能拖）——
// 把手挂顶栏，主体里的输入框/按钮天然不受影响，不用进 block 列表：
//
//     app::EnableDialogDrag(scene, "npd", "npd_head");   // 把手 = 顶栏
//     app::BlockDialogDrag(scene, "npd_close");          // 顶栏里的按钮（✕）要排除
//
// ⚠ 顶栏盒子必须**铺满卡片上沿整条宽**（含那圈留白）：卡片的 padding 要挪到两块自己身上 ——
//   `.xx-head { padding:16px 16px 18px; }` + `.xx-body { padding:0 16px 16px; }`。卡片自己带
//   padding 时，那圈留白属于**卡片盒子**、不属于任何子节点 → 按上去命中卡片、路径上没有把手
//   → 拖动死区且**不报错**（用户 2026-10-14 报的「顶栏能拖、顶栏外一圈拖不动」就是它）。
//   ⚠ 别想用负 margin 把顶栏撑到卡片边：引擎把负 margin clamp 成 0（`box_model_engine.cpp`
//     算外框尺寸那段 `(v < 0) ? 0 : v`），撑不出去。
// ⚠ **把手范围内的**输入框/按钮/图标按钮都必须进 block 列表：漏掉的那个控件按下会被 DragManager
//   接管，界面上看着就是「点不动」（✕ 曾踩过这个坑）。主体里的控件不用管。
// ⚠ 顶栏里若有「字段框」这种图标+输入框的组合，要 block **外层容器**（`.xx-field`）：框里的图标
//   是输入框的兄弟节点，只 block 输入框的话按在图标上照样拖走卡片。
// ═══════════════════════════════════════════════════════════════════

#include <string>
#include <vector>

namespace loppe {

class Scene;

namespace app {

// 把 panelId 卡片做成可拖动、handleId 当把手；控件不存在 → 返回 false（静默降级为不可拖）
bool EnableDialogDrag(Scene* scene, const std::string& panelId, const std::string& handleId);

// 把 controlId 标成「按它不开拖」（引擎 BlockDragCap）。**把手范围内的输入框/按钮/图标按钮
// 必须挂**：引擎命中路径上只要出现 BlockDragCap 就不开拖（drag_capability_lookup.cpp）——
// 不挂的话按下被 DragManager 接管，按钮的 Click 永远等不到（弹窗里看着就是「× 点不动」）。
// 控件不存在 → 返回 false（静默降级：该处照旧能拖，不影响其它功能）
bool BlockDialogDrag(Scene* scene, const std::string& controlId);

// 一次标一批（卡片里的交互控件都写在一行里，接卡片的写法见文件头）；**全部**找到才返回 true
// （漏一个 id 大概率是拼错/控件被删 —— 返回值让护栏用例能抓到）
bool BlockDialogDrag(Scene* scene, const std::vector<std::string>& controlIds);

} // namespace app
} // namespace loppe
