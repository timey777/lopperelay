#pragma once

#include "components/radio_button.h"

namespace lopperelay_installer {

class Checkbox : public loppe::RadioButton {
public:
    std::string getTypeName() const override;
    void onRender(loppe::DisplayList& dl, const loppe::ui::Rect& clip) const override;

protected:
    bool handleLocalMouseButton(const loppe::ControlLocalMouseButtonEvent& e) override;
};

}  // namespace lopperelay_installer
