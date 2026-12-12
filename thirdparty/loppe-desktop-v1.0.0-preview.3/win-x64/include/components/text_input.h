/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// text_input.h — 文本输入能力接口。
#pragma once

#include "loppe_export.h"
#include "components/input/input_event.h"

namespace loppe {

/**
 * @brief 文本输入能力：控件能接输入法组字串、并报告文字插入点在哪。
 *
 * 用作能力查询：`dynamic_cast<ITextInput*>(control)` 成功 = 这个控件是文字输入目标，
 * 输入法（候选窗、预编辑窗）该跟随它的插入点。非文本控件不要继承。
 *
 * 字符上屏仍走 `AbstractControl::onChar`；本接口只补输入法需要的两件事。
 */
class LOPPE_API ITextInput {
public:
    virtual ~ITextInput() = default;

    /**
     * @brief 插入点在窗口客户区的位置（DIP）：x/y = 插入点左上角，height = 行高。
     *
     * 输入法据此把候选窗 / 预编辑窗贴到光标处。返回 false = 此刻没有插入点
     * （失焦、还没排版…），引擎保持上一次上报的位置。
     */
    virtual bool imeCaretRect(float& x, float& y, float& height) const = 0;

    /**
     * @brief 组字串变化：@p e.text 为空表示组字结束 / 取消。
     *
     * 组字串不进文档；要显示就画在插入点处（带下划线）。默认不处理。
     */
    virtual bool onPreedit(const PreeditEvent& /*e*/) { return false; }
};

} // namespace loppe
