/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include "../container_control.h"
#include "../scrollbar_control.h"
#include "combo_box_item.h"
#include <memory>

namespace loppe {

class ComboBox;

/**
 * @brief 下拉框弹出菜单容器
 */
class ComboBoxPopup : public ContainerControl {
public:
    explicit ComboBoxPopup(ComboBox* owner);

    void onRender(DisplayList& displayList, const ui::Rect& clip) const override;

    std::string getTypeName() const override { return "ComboBoxPopup"; }

    // ── 几何（由 ComboBox 在落位时写入）──
    // 条目高（dp）
    void setItemHeight(float h);
    float getItemHeight() const;

    // 全部条目总高（dp）；大于视口高时需要滚动
    void setContentHeight(float h);
    float getContentHeight() const;

    // 把某个条目滚进可视区
    void ensureItemVisible(int index);

    // 是否需要滚动条
    bool needsScrollbar() const;

protected:
    bool handleLocalMouseMove(const ControlLocalMouseMoveEvent& e) override;
    bool handleLocalMouseButton(const ControlLocalMouseButtonEvent& e) override;
    bool handleLocalScroll(const ControlLocalScrollEvent& e) override;

public:
    std::string getItemText(int idx) const;

    const std::vector<std::shared_ptr<ComboBoxItem>>& getItems() const { return items_; }

    void addItem(std::shared_ptr<ComboBoxItem> item);

    // 清空全部条目（setOptions 替换列表时用；只清内容，不动弹层自身）
    void clearItems();

private:
    // 命中测试：视口局部点 → 条目下标（-1 = 不在任何条目上）
    int itemIndexAt(const ControlLocalPointDp& point) const;
    // 选中一项（派发 Change 并关闭弹层）
    void selectItem(int index);
    // 按需创建内置滚动条
    void syncScrollbar() const;

    ComboBox* owner_ = nullptr;
    std::vector<std::shared_ptr<ComboBoxItem>> items_;
    float itemHeight_ = 30.0f;
    float contentHeight_ = 0.0f;
    // 按下时命中的条目（-1 = 无）；松开须同项才选中
    int pressedItem_ = -1;
};

} // namespace loppe
