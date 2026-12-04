/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// clipboard_ops.h — 文本控件的剪贴板动作（复制/剪切/粘贴/可粘贴）
//
// 以组合方式放进文本控件：控件构造后接线钩子，再直接调用动作。
// 剪贴板双通道：平台宿主（IPlatformHost）优先，宿主没有或返回空时回落
// 引擎内进程级剪贴板。
#pragma once

#include <functional>
#include <string>

namespace loppe {

class ClipboardOps {
public:
    ClipboardOps() = default;

    // ── 接线钩子（宿主控件构造时装好；未接线的钩子按「无」处理）──
    // 当前选区文本（无选区返回空串）
    std::function<std::string()> getSelectedText;
    // 全文（无选区时复制用）
    std::function<std::string()> getAllText;
    // 读平台宿主剪贴板（宿主没有返回空串）
    std::function<std::string()> readHostClipboard;
    // 写平台宿主剪贴板（不接线 = 宿主剪贴板不可写）
    std::function<void(const std::string&)> writeHostClipboard;
    // 在光标处插入文本（有选区先替换选区）；返回是否发生了编辑
    std::function<bool(const std::string&)> insertText;
    // 删除当前选区；无选区（未删）返回 false
    std::function<bool()> deleteSelected;

    // 复制：有选区复制选区，无选区复制全文；两者皆空时为空操作。
    // 总是同时写引擎内剪贴板；宿主剪贴板可写时再写一份。
    void copy();
    // 剪切：复制选区后删除它；无选区返回 false
    bool cut();
    // 粘贴：写入光标处（有选区先替换选区）；剪贴板为空 = 空操作，返回 false
    bool paste();
    // 剪贴板是否可粘贴（平台宿主与引擎内剪贴板任一有内容即真）
    bool canPaste() const;
};

} // namespace loppe
