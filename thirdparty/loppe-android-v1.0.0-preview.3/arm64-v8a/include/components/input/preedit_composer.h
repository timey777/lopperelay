/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// preedit_composer.h — 输入法组字状态机（组字串的测量 / 光标偏移 / 临时排版）
//
// 组字串不进文本缓冲区：以「临时插在插入点」的形态参与渲染与候选窗定位。
// 以组合方式放进文本控件：构造后接线钩子，调用 setText / clear / rebuild，
// 渲染路径经查询接口读几何。wrap（多行 + 自动换行）时额外提供「组字串已插入」
// 的整篇排版（layout()，下划线/组字光标/IME 插入点从它取矩形）；no-wrap 时
// layout() 恒空，控件把组字串拼进所在行渲染。
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "components/uitypes.h"
#include "render/graphics_types.h"   // Font
#include "render/text_layout.h"      // ITextLayout（全局 namespace；组字排版查询）

namespace loppe {

class ITextMeasurer;

class LOPPE_API PreeditComposer {
public:
    PreeditComposer() = default;

    // ── 接线钩子（宿主控件构造时装好）──
    // 文本测量器（有 Scene 走 Scene，无 Scene 用宿主直连；空 = 量不出几何不画）
    std::function<ITextMeasurer*()> measurer;
    // 当前生效字体（字号/字族解析后）
    std::function<Font()> activeFont;
    // 当前行高（排版 lineHeight 参数）
    std::function<float()> resolvedLineHeight;
    // 是否处于「多行 + 自动换行」（决定要不要建整篇临时排版）
    std::function<bool()> wrapEffective;
    // 应显示的整篇文本（密码模式传遮罩后的文本）
    std::function<std::string()> displayText;
    // 组字插入点（码点；有选区 = 选区起点，同上屏 insertText 语义）
    std::function<int()> insertCp;
    // 插入点被顶掉的长度（码点；有选区 = 选区长度，否则 0）
    std::function<int()> deleteLenCp;
    // 文字区宽度（整篇排版的 maxWidth；仅 wrap 路径用）
    std::function<float()> innerWidth;

    // 组字串变化（空串 = 组字结束/取消）。量不出几何时不画（text 保持空）。
    void setText(const std::string& s, int caretCp);
    // 组字结束/取消/失焦：清空状态并同步清临时排版
    void clear();
    // 整篇排版重建（宿主排版重建后调用；非组字状态为空操作）
    void rebuild();

    // ── 查询（渲染路径与 imeCaretRect 读）──
    bool composing() const { return !text_.empty(); }
    const std::string& text() const { return text_; }
    float width() const { return width_; }          // 组字串总宽（px）
    float caretX() const { return caretX_; }        // 组字光标在组字串内的偏移（px）
    int caretCp() const { return caretCp_; }        // 组字光标位置（组字串内码点序号）
    int startCp() const { return startCp_; }        // 组字串在整篇排版里的起始码点
    int lenCp() const { return lenCp_; }            // 组字串码点数
    // 「组字串已插入」的整篇排版（仅 wrap 路径；no-wrap 恒空）
    const std::shared_ptr<ITextLayout>& layout() const { return layout_; }

private:
    // 量组字串宽度与组字光标偏移（caretCp = 组字光标，码点）
    bool measure(int caretCp);

    std::string text_;            // 当前组字串（空 = 没在组字）
    float width_ = 0.0f;          // 组字串总宽（px）
    float caretX_ = 0.0f;         // 组字光标在组字串内的偏移（px）
    int caretCp_ = 0;             // 组字光标位置（组字串内码点序号）
    std::shared_ptr<ITextLayout> layout_;   // 组字串已插入的整篇排版（换行模式）
    int startCp_ = 0;             // 组字串在 layout_ 里的起始码点
    int lenCp_ = 0;               // 组字串码点数
};

} // namespace loppe
