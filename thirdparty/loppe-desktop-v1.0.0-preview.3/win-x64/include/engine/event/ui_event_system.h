/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once
#include <vector>
#include <functional>
#include <string>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include "engine/core/resolved_tree.h"
#include "engine/core/resolved_node.h"
#include "engine/core/input_source.h"
#include "engine/event/press_registry.h"
#include "components/input/input_event.h"   // mouse_button::kXxx（UIEvent::button 的取值）
namespace loppe {
class AbstractControl;

class LOPPE_API UIEventSystem {
public:
    UIEventSystem() = default;
    ~UIEventSystem() = default;

    // 焦点变化观察者（可选）：每次焦点真正切换后调用一次（含清空焦点、焦点节点被移除）。
    using FocusObserver = std::function<void(ResolvedNode* newFocus)>;
    void setFocusObserver(FocusObserver cb);

    bool updateHover(ResolvedNode* newHover, InputSource source = InputSource::Mouse);
    void updateActive(ResolvedNode* newActive);
    void updateFocus(ResolvedNode* newFocus);
    ResolvedNode* getFocusNode();
    // 移除节点时清空相关引用
    void notifyNodeRemoved(ResolvedNode* node);
    // 清空 hover/active/focus/pressed 全部状态（解除文档关联时调用）
    void clearAllStates();
    // 清空指针相关状态（hover/active/pressed），**保留焦点**。
    // 指针离开窗口 / 窗外释放时用；与 clearAllStates() 的区别就是不碰 focus。
    void clearPointerStates();
    // 返回当前 hover 路径的最深节点（如果没有 hover 则返回 nullptr）
    ResolvedNode* getHoverNode() const;

    // 按下记录（engine/event/press_registry.h）：不转发，直接用 `presses().xxx()`。
    PressRegistry&       presses()       { return presses_; }
    const PressRegistry& presses() const { return presses_; }

    // ----------------- Event binding API -----------------
    // Click = **主键（左键）**按下后在同一个控件上抬起；右键 / 中键不产生 Click
    // （要处理它们就绑 MouseDown/MouseUp，按 UIEvent::button 判键）。
    enum class UIEventType {
        Click,
        MouseDown,
        MouseUp,
        Input,
        Change,
        Scroll,
        Focus,
        Blur,
        KeyDown,
        KeyUp
    };

    struct UIEvent {
        UIEventType type;
        // 当前派发到的控件（= DOM 的 event.currentTarget）
        loppe::AbstractControl* target = nullptr;
        // 命中的**最深**控件（= DOM 的 event.target）：子控件被点击时，祖先处理器也能看出「点的是谁」。
        loppe::AbstractControl* deepestTarget = nullptr;
        // 处理器置 true → 不再向祖先传播（= DOM 的 stopPropagation；同一节点上排在后面的处理器
        // 也不再执行，即 stopImmediatePropagation 语义）。
        bool stopPropagation = false;

        // optional payload
        std::string text;
        int key = 0;
        // 修饰键（GLFW 掩码：1=Shift 2=Ctrl 4=Alt 8=Super）。键盘/指针事件都如实带上；
        // 焦点类与文本类事件恒为 0。
        int mods = 0;
        // 产生本次事件的指针按键（mouse_button::kXxx）。MouseDown / MouseUp 如实带上按键 ——
        // 要区分左右键就在这两类处理器里看它；Click 只会是左键（右键不产生 Click）。
        // 键盘 / 文本 / 焦点类事件与指针无关，恒为默认值。
        int button = mouse_button::kLeft;
        // 产生本次事件的指针（多点触控，见 engine/core/pointer.h）。单点宿主恒为 kPrimaryPointer。
        int pointerId = kPrimaryPointer;
        // true = 这次 MouseUp 是「被取消」的（手势接管 / 掌压 / 设备拔出），不产生 Click。
        bool cancelled = false;
    };

    // Selector (supports #id and .class)
    struct Selector {
        enum class Type { Id, Class };
        Type type;
        std::string value;
    };

    // parse simple selector string (#id or .class)
    static Selector parseSelector(const std::string& s);

    // 处理器签名用 `UIEvent&`，可在处理器内置 ev.stopPropagation（DOM 语义）；
    // `const UIEvent&` 签名也可绑定。
    using EventCallback = std::function<void(UIEvent&)>;

    // 重复绑定的处理策略。判等键是 **(selector, 事件类型)** —— 回调是 std::function，
    // 比不了身份，所以同一 selector 上的同一类事件算「同一个槽位」。
    enum class BindPolicy {
        Replace,   // 默认：同槽位只保留一条（后绑的生效，先绑的被摘掉）
        Append     // 强制追加：同槽位允许挂多条，派发时按注册顺序全部执行
    };

    // 绑定处理器。默认 Replace ⇒ **重复调用是幂等的**：界面重建、回调重跑都不会叠加触发，
    // 同槽位以最后一次绑定为准。要在同一 selector 上挂多个互不相干的处理器（记日志 + 改状态），
    // 显式传 BindPolicy::Append。
    void bind(const std::string& selector, UIEventType type, EventCallback cb,
              BindPolicy policy = BindPolicy::Replace);

    // 注销处理器：移除**所有**匹配 (selector, type) 的绑定，返回是否移除了至少一个。
    // 同一趟派发里调用**立即生效**：本趟排在后面的同 selector 处理器不再执行
    // （= DOM removeEventListener 语义）；容器压缩推到派发结束，回调里注销是安全的。
    bool unbind(const std::string& selector, UIEventType type);

    // 注销全部处理器（换界面 / 场景即将销毁时用）。派发中调用同样安全：本趟剩余处理器不再执行。
    void clearHandlers();

    // dispatch an event；`e` 非 const：处理器可以直接改 stopPropagation
    void dispatch(UIEvent& e);
    void flushPendingHandlers();
private:

    struct Handler {
        Selector selector;
        UIEventType type;
        EventCallback cb;
    };

    std::vector<Handler> handlers_;
    std::vector<Handler> pendingHandlers_;
    int dispatchDepth_ = 0;

    // 派发中用「置空 cb」表达注销（不动容器结构 ⇒ 迭代安全），派发结束再真正摘掉。
    void compactHandlers();

    FocusObserver focusObserver_;


    // store ancestor paths (root -> node) for hover/active so we can add/remove state along the path
    std::vector<ResolvedNode*> hoverPath_;
    std::vector<ResolvedNode*> activePath_;
    ResolvedNode* focusNode_ = nullptr;
    // 按下记录：控件 → 按下它的指针（engine/event/press_registry.h）
    PressRegistry presses_;
};

} // namespace loppe