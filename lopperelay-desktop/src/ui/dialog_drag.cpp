// ═══════════════════════════════════════════════════════════════════
// editor/dialog_drag.cpp — 弹窗拖动接线实现（见 dialog_drag.h）
// ═══════════════════════════════════════════════════════════════════

#include "dialog_drag.h"

#include "components/control_factory.h"
#include "components/control_manager.h"
#include "components/scene.h"
#include "engine/capability/capability.h"
#include "engine/core/resolved_node.h"

namespace loppe {
namespace app {

namespace {

// 控件 → 它绑定的解析树节点（拖拽能力挂在节点上，不在控件上）
ResolvedNode* NodeOfId(Scene* scene, const std::string& id)
{
    if (!scene || id.empty()) return nullptr;
    auto* mgr = scene->getControlManager();
    if (!mgr) return nullptr;
    auto c = mgr->findControlById(id);
    if (!c) return nullptr;
    const std::string& uid = c->getUid();
    if (uid.empty()) return nullptr;
    return ControlFactory::getInstance()->FindNodeByUid(uid);
}

} // namespace

bool EnableDialogDrag(Scene* scene, const std::string& panelId, const std::string& handleId)
{
    ResolvedNode* panel = NodeOfId(scene, panelId);
    ResolvedNode* handle = NodeOfId(scene, handleId);
    if (!panel || !handle) return false;

    panel->caps().emplace<DraggableCap>();
    handle->caps().emplace<DragHandleCap>(panel);
    return true;
}

bool BlockDialogDrag(Scene* scene, const std::string& controlId)
{
    ResolvedNode* node = NodeOfId(scene, controlId);
    if (!node) return false;
    node->caps().emplace<BlockDragCap>();
    return true;
}

bool BlockDialogDrag(Scene* scene, const std::vector<std::string>& controlIds)
{
    if (controlIds.empty()) return false;
    bool all = true;
    for (const std::string& id : controlIds) all = BlockDialogDrag(scene, id) && all;
    return all;
}

} // namespace app
} // namespace loppe
