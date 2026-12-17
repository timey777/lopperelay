#pragma once

#include <memory>
#include "checkbox.h"
#include "components/control_factory.h"

namespace lopperelay_installer {

class CheckboxFactory : public loppe::ControlFactory {
protected:
    std::shared_ptr<loppe::AbstractControl>
    doMakeControlFromResolvedNodeHook(loppe::ResolvedNode* rn) override {
        if (!rn || !rn->astNode || rn->astNode->type != "checkbox") return nullptr;
        auto box = std::make_shared<Checkbox>();
        if (rn->astNode->hasAttribute("checked")) {
            const auto* v = rn->astNode->getAttribute("checked");
            if (v && v->isBool()) box->setChecked(v->as<bool>());
        }
        return box;
    }
};

}  // namespace lopperelay_installer
