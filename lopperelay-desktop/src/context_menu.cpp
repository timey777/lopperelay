#include "context_menu.h"

#include <string>

namespace loppe {
namespace {

constexpr const char* kPanelId  = "ctxMenu";
constexpr const char* kDeleteId = "ctxDelete";
constexpr const char* kRevealId = "ctxReveal";

// 三态共用的两行文字。改这里要顺手看一眼 .ctx-pop 的宽度够不够放。
constexpr const char* kLabelFileDelete   = "删除";
constexpr const char* kLabelDirDelete    = "删除文件夹…";
constexpr const char* kLabelDirConfirm   = "确认删除整个文件夹";
constexpr const char* kLabelRevealFile   = "打开文件所在位置";
constexpr const char* kLabelRevealDir    = "打开文件夹所在位置";
constexpr const char* kLabelCancel       = "取消";

std::shared_ptr<AbstractControl> FindById(Scene* scene, const char* id)
{
    if (scene == nullptr) return nullptr;
    auto* manager = scene->getControlManager();
    return manager ? manager->findControlById(id) : nullptr;
}

} // namespace

std::shared_ptr<AbstractControl> InboxContextMenu::panel() const
{
    return FindById(scene_, kPanelId);
}

ResolvedNode* InboxContextMenu::nodeOf(const std::shared_ptr<AbstractControl>& control)
{
    if (!control) return nullptr;
    return ControlFactory::getInstance()->FindNodeByUid(control->getUid());
}

void InboxContextMenu::setRowText(Scene* scene, const char* id, const std::string& value)
{
    auto control = FindById(scene, id);
    if (!control) return;
    if (auto* text = dynamic_cast<Text*>(control.get())) text->setText(value);
}

// 危险配色只加一层类，基础类（ctx-row）不动 —— setClass 会把两行都洗掉
void InboxContextMenu::setRowDanger(Scene* scene, const char* id, bool danger)
{
    auto control = FindById(scene, id);
    if (!control) return;
    if (danger) {
        control->addClass("ctx-danger", true);
    } else {
        control->removeClass("ctx-danger", true);
    }
}

ui::Rect InboxContextMenu::viewport(const AbstractControl* any)
{
    const AbstractControl* top = any;
    if (!top) return ui::Rect();
    while (top->getParent()) top = top->getParent();
    const ui::Rect b = top->getBounds();
    return ui::Rect(b.x, b.y, b.width, b.height);
}

void InboxContextMenu::attach()
{
    if (!scene_) return;
    // 面板是静态节点，只绑一次；重复调用由 Replace 策略保证不叠加。
    scene_->onClick(std::string("#") + kDeleteId, [this](UIEventSystem::UIEvent&) {
        // 目录：第一次点只是把面板就地换成"确认"，不关、不动位置（高度没变）
        if (mode_ == Mode::DirDelete) {
            applyMode(Mode::DirConfirm);
            return;
        }
        const std::string path = path_;
        close();
        if (onDelete_ && !path.empty()) onDelete_(path);
    });
    scene_->onClick(std::string("#") + kRevealId, [this](UIEventSystem::UIEvent&) {
        // 确认态里这一行是"取消"：收起来就好
        if (mode_ == Mode::DirConfirm) {
            close();
            return;
        }
        const std::string path = path_;
        close();
        if (onReveal_ && !path.empty()) onReveal_(path);
    });
}

bool InboxContextMenu::isOpen() const
{
    const auto c = panel();
    // 看 .none 类而不是 isVisible()：类表现立刻生效，后者要等一帧控件同步
    return c != nullptr && !c->hasClass("none");
}

void InboxContextMenu::applyMode(Mode mode)
{
    mode_ = mode;
    switch (mode) {
        case Mode::FileDelete:
            setRowText(scene_, kDeleteId, kLabelFileDelete);
            setRowText(scene_, kRevealId, kLabelRevealFile);
            setRowDanger(scene_, kDeleteId, false);
            break;
        case Mode::DirDelete:
            setRowText(scene_, kDeleteId, kLabelDirDelete);
            setRowText(scene_, kRevealId, kLabelRevealDir);
            setRowDanger(scene_, kDeleteId, false);
            break;
        case Mode::DirConfirm:
            setRowText(scene_, kDeleteId, kLabelDirConfirm);
            setRowText(scene_, kRevealId, kLabelCancel);
            setRowDanger(scene_, kDeleteId, true);
            break;
    }
}

void InboxContextMenu::openAt(float x, float y, const std::string& path,
                              ContextTarget target)
{
    auto c = panel();
    if (!c) return;

    // 已经开着（点了另一行）：先收掉，免得 offset 还留着上一份
    if (isOpen()) close();

    path_ = path;
    applyMode(target == ContextTarget::Directory ? Mode::DirDelete : Mode::FileDelete);
    c->removeClass("none", true);   // ① 先显示：样式重编译会清掉 offset，顺序不能反

    if (auto* node = nodeOf(c)) {   // ② 再落位
        PopupPlacementRequest req;
        req.anchor        = ui::Rect(x, y, 0.0f, 0.0f);   // 以光标为锚点，没有尺寸
        req.popupWidth    = ctx_metrics::kWidth;
        req.popupHeight   = ctx_metrics::Height();
        req.viewport      = viewport(c.get());
        req.gap           = ctx_metrics::kGap;
        req.margin        = 2.0f;
        req.preferred     = PopupSide::Below;             // 默认往下，放不下自己上翻
        const ui::Rect placed = PlacePopup(req);
        node->finalStyle().offsetX = placed.x;
        node->finalStyle().offsetY = placed.y;
        node->markDirty(DirtyFlag::Layout);
    }

    registerDismiss();              // ③ 打开期：点外面 / 失焦 → 自动收起
}

void InboxContextMenu::close()
{
    if (auto c = panel()) {
        if (!c->hasClass("none")) c->addClass("none", true);
    }
    unregisterDismiss();
    path_.clear();
    mode_ = Mode::FileDelete;
}

void InboxContextMenu::registerDismiss()
{
    if (!scene_) return;
    auto* node = nodeOf(panel());
    if (!node) return;
    scene_->getDismissManager().add(node, [this](ResolvedNode*, int) {
        close();
        // 不吞这次按下：右键点另一行要能立刻弹出新菜单（吞了就只有"先收起"这一半）
        return false;
    });
}

void InboxContextMenu::unregisterDismiss()
{
    if (!scene_) return;
    if (auto* node = nodeOf(panel())) scene_->getDismissManager().remove(node);
}

} // namespace loppe
