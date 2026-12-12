/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include "components/abstract_control.h"
#include "components/cursor_intent.h"
#include "components/input/input_event.h"
#include "components/container_control.h"
#include <algorithm>
#include <array>
#include "render/display_list.h"
#include "components/overlay_event_root.h"
#include <memory>
#include <vector>
#include <functional>
#include "engine/document_runtime.h"
#include "engine/event/ui_event_system.h"
#include <unordered_map>
#include <unordered_set>
#include <engine/core/resolved_tree.h>
#include "engine/core/resolved_node.h"
#include "engine/core/coordinate_types.h"
#include "engine/core/input_source.h"
#include "engine/core/pointer_registry.h"
#include "components/interaction/touch_focus_gate.h"
#include <engine/capability/drag_manager.h>
#include <engine/capability/gesture_manager.h>
#include <engine/capability/dismiss_manager.h>
#include <engine/core/resolved_tree_view.h>
class UpdateScheduler;
namespace loppe {

class ControlManager;
class IInputCaptureTarget;
class ITextInput;
class InteractionScope;
class InteractionScopeRegistry;
class SoftKeyboard;

/**
 * @brief 场景类 - 管理所有UI控件
 */
class LOPPE_API Scene {
    friend class ControlManager;
public:
    Scene();
    explicit Scene(::DocumentRuntime& runtime);
    virtual ~Scene();

    // 显式绑定/解绑文档（纸↔黑板关联）：attach 后场景引用文档的树/引擎；
    // detach 清空一切指向文档的引用，场景可独立存活。文档析构时也会通知关联场景 detach。
    void attach(::DocumentRuntime& runtime);
    void detach();
    bool isAttachedToDocument() const;


    // 装载本场景的界面 —— 宿主在「场景成为当前场景」时调用一次
    // （桌面 / Android：Stage::replaceScene；嵌入式：EmbeddedHost::init）。
    // 在这里取界面文本（文件 / assets / 固件内嵌）→ 解析 → getDocumentRuntime()->notifyASTUpdated()。
    // 控件要等下一次 apply（下一帧）才建出来，所以这里拿不到控件对象；要按控件改东西去
    // onControlsSynced()。返回 false = 本场景自认不可用（宿主可据此提示/退出）。
    virtual bool setup();

    /**
     * @brief 控件树与解析树同步完成后的回调（**每趟都来**，不是一次性事件；一帧内可能多次）。
     *
     * @param subtreeRoot 本次同步的范围：nullptr = 整个场景（AST 重建趟）；
     *                    非空 = 只同步了这棵子树（预览槽等局部挂载）。
     *
     * 回调里对控件的修改（setText / setEnabled / 绑事件）会在**本帧**画面生效
     * （ViewCoordinator 把挂起请求当趟补掉，最多 4 轮）。
     *
     * 一次性初始化（订阅、读配置、分配资源）放 setup()；**不要**在这里加 `bool done_` 守卫：
     * 控件重建后这里是唯一能重新对模型的地方，守成「只做一次」会让新控件停在 DSL 初值，
     * 且症状是静默的（文本自己变回去）。
     */
    virtual void onControlsSynced(ResolvedNode* subtreeRoot);

    ::DocumentRuntime* getDocumentRuntime() const;

    // ResolvedTree管理（Scene不拥有ResolvedTree，仅持有引用）
    ResolvedTreeView* getResolvedTreeView();
    ResolvedTreeView* getResolvedTree();

    // 便捷获取文本测量器（可能为空）
    ITextMeasurer* getTextMeasurer() const;

    /**
     * @brief 渲染场景中的所有控件
     */
    virtual void render(DisplayList& displayList);

    /**
     * @brief 只渲染主控件树（不含覆盖层与软键盘）
     */
    virtual void renderContent(DisplayList& displayList);

    /**
     * @brief 只渲染覆盖层（菜单/下拉/浮窗）与软键盘；窗口级最后一层的绘制内容
     */
    virtual void renderOverlay(DisplayList& displayList);

    /**
     * @brief 本场景的覆盖层是否盖住该点（场景坐标，与鼠标派发同一口径）
     */
    bool overlayHitTest(const LogicalPointDp& point) const;

    /**
     * @brief 屏幕指定点命中的最深可见控件（与鼠标派发同一命中判定，含祖先滚动裁剪）。
     *
     * 坐标为场景坐标（与 onMouseButton 的点同一口径）。被滚动移出可视区、隐藏或
     * display:none 的控件不会被命中；无控件命中返回 nullptr。不含 overlay。
     */
    AbstractControl* hitTestControl(const LogicalPointDp& point) const;

    /**
     * @brief 同上，直接返回命中控件的 id；无命中返回空串。
     */
    std::string hitTestId(const LogicalPointDp& point) const;

    /**
     * @brief 这一点是否被本场景的 overlay（弹层 / 容器滚动条）独占。纯查询，无副作用。
     *
     * true = 应交给控件处理；false = 可当作窗口边缘。
     */
    bool claimsOverlayPointerAt(const LogicalPointDp& point);

    ControlManager* getControlManager() const;

    // 事件分发与焦点管理（高层 API）
    // 返回是否被处理
    // 指针事件按 e.pointerId 分账；单点宿主不用填 pointerId（默认 0）。
    bool onMouseButton(MouseButtonEvent e);
    void onMouseMove(MouseMoveEvent e);
    void onScroll(const ScrollEvent& e);
    virtual void onKey(const KeyEvent& e);
    void onChar(const CharEvent& e);
    // 输入法预编辑（组字串）变化：text 为空 = 组字结束/取消。默认不处理；
    // 焦点控件是 ITextInput 时转给它。见 components/text_input.h。
    virtual bool onPreedit(const PreeditEvent& e);

    // 当前焦点控件的输入法插入点（窗口客户区 DIP）。没有焦点控件 / 它不是 ITextInput → false。
    bool imeCaretRect(float& x, float& y, float& height) const;

    // 懒创建的内置软键盘；焦点进出输入框时自动弹出/收起。
    SoftKeyboard* softKeyboard();
    void setSoftKeyboardViewport(float w, float h);

    // 最近一次已知视口尺寸（dp）：setSoftKeyboardViewport 同步进来的同一份，
    // 供弹层落位（PlacePopup 收边）等消费；宿主没同步过时为 0（落位不收边）。
    float sceneViewportWidth() const { return kbViewportW_; }
    float sceneViewportHeight() const { return kbViewportH_; }

    // 内置软键盘总开关（默认开）：关掉后本场景不显示、也不自动弹出；可随时再开。
    // 宿主用系统输入法（如安卓）时，建好场景后设为 false。
    void setSoftKeyboardEnabled(bool on);
    bool softKeyboardEnabled() const;

    // 绑定便捷 API。policy 语义见 UIEventSystem::BindPolicy：默认 Replace（重复绑定幂等），
    // 需要同一 selector 上挂多个处理器时传 Append。
    void onClick(const std::string& selector, UIEventSystem::EventCallback cb,
                 UIEventSystem::BindPolicy policy = UIEventSystem::BindPolicy::Replace);
    void onInput(const std::string& selector, UIEventSystem::EventCallback cb,
                 UIEventSystem::BindPolicy policy = UIEventSystem::BindPolicy::Replace);
    // 滚轮事件绑定（指针事件 onScroll 的便捷绑定重载）。
    void onScroll(const std::string& selector, UIEventSystem::EventCallback cb,
                  UIEventSystem::BindPolicy policy = UIEventSystem::BindPolicy::Replace);
    // 控件内值变化（如 ComboBox 选中项变化 → Change）。
    void onChange(const std::string& selector, UIEventSystem::EventCallback cb,
                  UIEventSystem::BindPolicy policy = UIEventSystem::BindPolicy::Replace);

    // 本场景所属文档的调度器（经 runtime 反查）。未 attach 到 DocumentRuntime 时返回 nullptr
    // —— 调用方需判空；此时更新请求不会被任何一帧消费。
    UpdateScheduler* scheduler() const;

    // 访问 Scene 中的 UIEventSystem
    UIEventSystem* getUIEventSystem();

    // 节点被移除时的清理工作
    void notifyNodeRemoved(ResolvedNode* node);

    // Debug accessor: return last hit-test path (ResolvedNode* path)
    const std::vector<ResolvedNode*>& getDebugHitPath() const;


    /**
     * @brief 将 Scene 中运行时可持久化的数据（例如 Input 的 value）写回到 AST
     * @param root 全局 AST 的根节点（用于按 id 查找并写回）
     * @param overwrite 如果为 true 则强制覆盖 AST 中已存在的 value，否则仅在 AST 中不存在 value 时写回
     */
    void syncToAST(std::shared_ptr<ASTNode> root, bool overwrite = false);

    // 清除与指针相关的运行时状态（悬停/激活），例如当窗口失去焦点或鼠标在窗外释放时调用
    void clearPointerState();

    // 收回全部指针态（悬停/按下/捕获/拖拽），焦点与光标不动；单根用 pointers().release(id)。
    void releasePointerState();

    // 指针账本（engine/core/pointer_registry.h）：Scene 不转发，直接用 `pointers().xxx()`。
    PointerRegistry&       pointers()       { return pointers_; }
    const PointerRegistry& pointers() const { return pointers_; }

    // 双指手势层（engine/capability/gesture_manager.h）；宿主在这里注册手势回调
    GestureManager& gestures() { return gestureManager_; }

    // 重新评估一次 hover（不依赖鼠标移动）：控件 setEnabled(true) 之后调用。
    void reapplyHover();

    // 简单的鼠标捕获（仅在窗口内生效）：当一个控件需要接收全局鼠标事件时，调用 setMouseCapture。
    // 捕获按指针记：控件在自己的事件回调里调用时，抓的是「正在派发的那根指针」。
    void setMouseCapture(ResolvedNode* node, ResolvedNode* relativeTo = nullptr);
    void setMouseCaptureControl(AbstractControl* ctrl, AbstractControl* relativeTo = nullptr);
    // 只放开当前派发指针的捕获（全部放开见 releasePointerState()）。
    void clearMouseCapture();
    ResolvedNode* getMouseCapture() const;

    // 弹层「外部点击/失焦 dismiss」（菜单/下拉/浮窗）：组件打开时 add、关闭时 remove；
    // Scene 在鼠标按下与窗口失焦时自动调用。
    DismissManager& getDismissManager();

    // Cursor types（数值与平台宿主的 setCursor 入参一致）。
    enum CursorType {
        Cursor_Arrow = 0,
        Cursor_Hand = 1,
        Cursor_IBeam = 2,
        Cursor_ResizeHorizontal = 3,
        Cursor_ResizeVertical = 4
    };

    /**
     * @brief 登记一个光标意愿，本次鼠标移动末尾统一裁决、只下发一次
     *
     * 每次 onMouseMove 开始时清空所有意愿，控件在 cursorIntent() 或事件回调里按
     * @p priority 登记（取 cursor_prio::kXxx）；同优先级后登记者胜。不要在移动回调之外
     * 调用 —— 下次移动就会按新的命中结果重算。需要「一直保持」的手势请在 cursorIntent()
     * 里按当前点表态。
     */
    void requestCursor(int cursorType, int priority = cursor_prio::kArrow);

    // 本次移动的光标裁决结果（供宿主/诊断查询）；未裁决时为 Cursor_Arrow。
    int getPendingCursor() const;
    // 当前已下发给平台的光标类型。
    int getActiveCursor() const;

    // Apply the pending cursor state to the engine context if it differs from the active state.
    void flushCursor();

    // 进程级平台能力宿主（可能为空）。
    IPlatformHost* getPlatformHost() const;

private:
    void resetPressedControls();
    bool onMouseButtonImpl(const MouseButtonEvent& e, int pointerId);
    bool applyHover(ResolvedNode* hitNode);

    // 触摸短按候补焦点：按下不切焦点，抬起且没拖走才真正聚焦（避免弹键盘抢滚动手势）。
    TouchFocusGate touchFocus_;
    bool takeOverTouchScroll(int pointerId, const LogicalPointDp& point);

    std::unique_ptr<ControlManager> controlManager_;
    // 鼠标位置缓存
    LogicalPointDp lastMousePoint_;
    // 最近一次指针事件的来源：只供无事件上下文的回调（焦点变化 / reapplyHover）用
    InputSource lastPointerSource_ = InputSource::Mouse;
    std::unique_ptr<SoftKeyboard> softKeyboard_;   // 懒创建（触摸屏文本输入）
    bool softKeyboardEnabled_ = true;              // 宿主可关（用系统输入法时）
    float kbViewportW_ = 0.f, kbViewportH_ = 0.f;  // 最近一次已知的 viewport（建键盘时用）
    ResolvedNode* lastHitNode_ = nullptr;

    InteractionScope* lastInteractionScope_ = nullptr;
    const InteractionScopeRegistry* interactionScopes() const;
    UIEventSystem* focusEventSystem();
    // 当前焦点控件若具备文本输入能力则返回它，否则 nullptr。见 components/text_input.h。
    ITextInput* focusedTextInput() const;
    // 焦点变化（UIEventSystem 的观察者）：焦点进出输入框时驱动软键盘自动弹出/收起
    void onFocusChanged(ResolvedNode* focusNode);
    // 每根指针的状态 + 主指针 + 正在派发的那根（engine/core/pointer_registry.h）
    PointerRegistry pointers_;
    ::DocumentRuntime* runtime_ = nullptr;
    // 文档销毁通知订阅 ID（0=未订阅；attach 时订阅，detach 时取消）
    int destroySubId_ = 0;

    // 解析树（非拥有，仅引用）
    ResolvedTreeView resolvedTree_;

    // Scene 自持有 UIEventSystem
    UIEventSystem uiEventSystem_; 
    DragManager   dragManager_;
    GestureManager gestureManager_;
    // 弹层「外部点击/失焦 dismiss」管理器（菜单等浮层）
    DismissManager dismissManager_;

    // 保存最近一次命中的控件路径（用于调试绘制），以 ResolvedNode* 表示
    std::vector<ResolvedNode*> debugHitPath_;

    int pendingCursor_ = Cursor_Arrow;
    // 本次移动已登记的最高优先级；-1 = 还没有任何控件表态
    int pendingCursorPri_ = -1;
    int activeCursor_ = Cursor_Arrow;
};

} // namespace loppe