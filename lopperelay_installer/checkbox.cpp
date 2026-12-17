#include "checkbox.h"

namespace lopperelay_installer {

std::string Checkbox::getTypeName() const {
    return "checkbox";
}

bool Checkbox::handleLocalMouseButton(const loppe::ControlLocalMouseButtonEvent& e) {
    if (!isVisible()) return false;
    if (e.button != loppe::mouse_button::kLeft) return false;
    const bool inside = hitTestLocal(e.point);
    if (inside && e.action == 1) {
        state_ = State::Pressed;
        return true;
    }
    if (inside && e.action == 0) {
        state_ = State::Hover;
        setChecked(!isChecked());
        invalidate();
        return true;
    }
    return false;
}

void Checkbox::onRender(loppe::DisplayList& dl, const loppe::ui::Rect& /*clip*/) const {
    loppe::ui::Color boxStroke = strokeColor_.a > 0.0f ? strokeColor_ : loppe::ui::Color(0.5f, 0.5f, 0.5f, 1.0f);
    loppe::ui::Color checkColor = fillColor_.a > 0.0f ? fillColor_ : loppe::ui::Color(0.16f, 0.48f, 0.71f, 1.0f);
    if (state_ == State::Hover) {
        boxStroke = loppe::ui::Color(0.3f, 0.7f, 1.0f, 1.0f);
    }

    const float side = 16.0f;
    const float padding = 4.0f;
    const float x = bounds_.x + padding;
    const float y = bounds_.y + (bounds_.height - side) / 2.0f;
    const loppe::ui::Edges stroke(2.0f, 2.0f, 2.0f, 2.0f);

    dl.addRect(loppe::ui::Rect(x, y, side, side),
               loppe::ui::Color(0, 0, 0, 0), boxStroke, stroke, 3.0f);

    if (checked_) {
        const loppe::ui::Edges checkStroke(2.5f, 2.5f, 2.5f, 2.5f);
        dl.addRect(loppe::ui::Rect(x + 3.0f, y + 7.0f, 5.0f, 5.0f),
                   loppe::ui::Color(0, 0, 0, 0), checkColor, checkStroke, 0.0f);
        dl.addRect(loppe::ui::Rect(x + 6.0f, y + 4.0f, 7.0f, 7.0f),
                   loppe::ui::Color(0, 0, 0, 0), checkColor, checkStroke, 0.0f);
    }
}

}  // namespace lopperelay_installer
