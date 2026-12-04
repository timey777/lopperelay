#pragma once
// ═══════════════════════════════════════════════════════════════════
// context_menu.h — 收件行的右键菜单（删除 / 打开文件所在位置）
//
// 目标有两种，菜单只有两行：文件删除可回收站撤销，目录删除是整棵子树，
// 所以目录那一下要**就地转成确认态**（同一块面板换字，不弹第二个框，高度不变）：
//
//   文件      删除              / 打开文件所在位置
//   目录      删除文件夹…       / 打开文件夹所在位置
//   目录确认  确认删除整个文件夹 / 取消
//
// 照着编辑器（loppe/editor/ui/PopupController）那套做，但只留一个面板、两行，够用即可：
//   · 面板是 main.lui 里的**静态节点** `#ctxMenu`（overlay + 默认 .none），
//     不参与任何动态块重建 —— 放进行列表里会被重挂一起拆掉；
//   · 尺寸先算再落位：overlay 弹层默认 display:none，打开前布局不测量它，
//     getBounds() 是 0，所以行高在 .lui 里写死 28px，这里用同一组常量算高度；
//   · 位置交给引擎的 PlacePopup（贴边自动上翻 / 收边），落位结果写进
//     node->finalStyle().offsetX/offsetY —— 和编辑器一致，不自己写翻转规则；
//   · 打开期注册 Scene 的 DismissManager：点面板外 / 窗口失焦 → 自动收起。
//     回调返回 false = **不吞**这次按下，否则右键点另一行就弹不出新菜单了。
//
// 本类只管开合与落位；删除/定位这些动作由宿主注入，它不碰文件系统。
// ═══════════════════════════════════════════════════════════════════

#include <functional>
#include <memory>
#include <string>

#include "loppe.h"

namespace loppe {

// 弹层尺寸：与 ui/main.lui 的 .ctx-pop / .ctx-row / .ctx-sep **一一对应**。
// 改样式要同步改这里（反之亦然），否则贴边翻转会算错。
namespace ctx_metrics {
constexpr float kWidth = 176.0f;   // .ctx-pop width
constexpr int   kRows  = 2;        // 删除 / 打开文件所在位置（三种状态都是两行，高度不变）
constexpr int   kSeps  = 1;        // 两行之间那条分隔线
constexpr float kRowH  = 28.0f;    // .ctx-row height
constexpr float kSepH  = 13.0f;    // .ctx-sep：height 1 + margin 6 + 6
constexpr float kChrome = 10.0f;   // .ctx-pop：border 1+1 + padding 4+4
constexpr float kGap    = 0.0f;    // 以光标为锚：菜单左上角就落在光标上

inline float Height()
{
    return kChrome + static_cast<float>(kRows) * kRowH + static_cast<float>(kSeps) * kSepH;
}
} // namespace ctx_metrics

// 菜单指向的目标：文件（删除 = 进回收站，能撤销）/ 目录（删除 = 连同里面全部内容）
enum class ContextTarget {
    File,
    Directory,
};

class InboxContextMenu {
public:
    using Action = std::function<void(const std::string& path)>;

    void setScene(Scene* scene) { scene_ = scene; }

    // 动作：参数都是那一行的绝对路径（UTF-8）。目录的删除只在确认态之后才发出来。
    void setOnDelete(Action handler) { onDelete_ = std::move(handler); }
    void setOnReveal(Action handler) { onReveal_ = std::move(handler); }

    // 绑定两行。面板是静态节点，重复调用是幂等的（引擎 bind 默认 Replace）。
    void attach();

    // 在客户区坐标 (x, y) 弹出，path = 这一行；已经开着就先收起再按新位置弹。
    void openAt(float x, float y, const std::string& path,
                ContextTarget target = ContextTarget::File);

    void close();

    bool isOpen() const;

    // 当前菜单指向的路径（空 = 没开）
    const std::string& path() const { return path_; }

private:
    // 三种状态共用两行，只换字与配色 —— 高度恒定，确认时不用重新落位
    enum class Mode {
        FileDelete,   // 文件：删除 / 打开文件所在位置
        DirDelete,    // 目录：删除文件夹… / 打开文件夹所在位置
        DirConfirm,   // 目录等确认：确认删除整个文件夹 / 取消
    };

    void applyMode(Mode mode);

    std::shared_ptr<AbstractControl> panel() const;
    static ResolvedNode* nodeOf(const std::shared_ptr<AbstractControl>& control);
    static void setRowText(Scene* scene, const char* id, const std::string& value);
    static void setRowDanger(Scene* scene, const char* id, bool danger);
    // 屏幕视口 = 最顶层祖先的矩形（控件自己的 getViewportWidth 是 padding box，不能当屏幕用）
    static ui::Rect viewport(const AbstractControl* any);

    void registerDismiss();
    void unregisterDismiss();

    Scene*        scene_ = nullptr;
    std::string   path_;
    Mode          mode_ = Mode::FileDelete;
    Action        onDelete_;
    Action        onReveal_;
};

} // namespace loppe
