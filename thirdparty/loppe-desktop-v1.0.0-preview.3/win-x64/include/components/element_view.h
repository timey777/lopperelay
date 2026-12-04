/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once
// element_view.h — 元素视图句柄（类 DOM 的通用操作入口）
//
// 一个句柄 = 一批节点（同一次挂载可能挂出多个顶层节点）。
// 没有"主节点"概念：读、写、摘除都对整批生效。
// 单节点视图（fromControl / 查询返回）只是 size()==1 的特例。

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "loppe_export.h"

namespace loppe {

class AbstractControl;

class LOPPE_API ElementView {
public:
    ElementView() = default;
    explicit ElementView(std::vector<std::shared_ptr<AbstractControl>> controls);

    // 由 UIEvent::target（裸控件指针）取句柄；拿不到 shared_ptr 的控件（如尚未挂载）返回空句柄。
    static ElementView fromControl(AbstractControl* c);

    // 任一节点还活着就算有效；size() 返回当前活着的节点数。
    bool valid() const;
    explicit operator bool() const;
    std::size_t size() const;

    // ── 整批读取 ──
    // 返回所有活着节点的控件/标识；空句柄返回空 vector。
    std::vector<std::shared_ptr<AbstractControl>> controls() const;
    std::vector<std::string> ids() const;
    std::vector<std::string> uids() const;

    // ── 样式类（CSS class，通用）—— 对整批生效 ──
    ElementView& addClass(const std::string& cls);
    ElementView& removeClass(const std::string& cls);
    bool hasClass(const std::string& cls) const;   // 任一节点带这个 class 即为 true

    // ── 结构 / 查询 ──
    // 从父容器摘除整批节点；当帧起布局/命中不再包含它们。
    void remove();
    // 祖先/后代查询（按 class）。ancestorByClass 含自身。
    // 对每个节点分别查询，结果去重后合并成一个多节点句柄。
    // 例：ElementView::fromControl(e.target).ancestorByClass("row")
    ElementView ancestorByClass(const std::string& cls) const;
    ElementView descendantByClass(const std::string& cls) const;

private:
    std::vector<std::weak_ptr<AbstractControl>> nodes_;
};

} // namespace loppe
