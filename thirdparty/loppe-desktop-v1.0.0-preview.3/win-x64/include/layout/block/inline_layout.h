/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// 行内 / inline-block 布局。两个入口按 measureInline → layoutInline 顺序调用。
// block 容器的连续 inline 子项段（block_layout.cpp）也走 layoutInlineRun。
#pragma once

#include <vector>
#include "engine/core/node_flags.h"

namespace loppe { class ResolvedNode; }
class BoxModelEngine;

// 行内项度量（layoutInlineRun 的输入）：由 makeInlineRunItem 从子节点取值。
struct InlineRunItem {
    loppe::ResolvedNode* ch = nullptr;    float w = 0.0f, h = 0.0f;      // margin 盒尺寸
    float baselineOff = 0.0f;      // 自盒顶到基线：文字 = margin+border+padding+ascent；替换元素 = 盒高（底边，同 CSS）
    loppe::VerticalAlign va = loppe::VerticalAlign::Default;
    bool isText = false;           // 文字项（其字体度量作行盒 strut 候选）
    float textAscent = 0.0f;       // isText 时有效；0 = 无真实度量
    float textDescent = 0.0f;
};

class InlineLayout {
public:
    // 量子项内在尺寸并定容器尺寸（inline / inline-block 子项按行排布）。
    //   availableForChildrenW/H : 给子项测量的可用尺寸
    //   requestedW/H            : 已确定的内容尺寸，AUTO_SENTINEL 表示未定（此时取内在尺寸）
    static void measureInline(BoxModelEngine* engine, loppe::ResolvedNode* node,
                              float availableForChildrenW, float availableForChildrenH,
                              float requestedW, float requestedH);

    // 定位子项（内容盒左上角 contentAbsoluteX / contentAbsoluteY）并递归。
    static void layoutInline(BoxModelEngine* engine, loppe::ResolvedNode* node,
                             float contentAbsoluteX, float contentAbsoluteY);

    // 由子节点取行内项度量（宽高 / vertical-align / 基线偏移）。
    static InlineRunItem makeInlineRunItem(loppe::ResolvedNode* ch);

    // 把一段连续 inline 项按行落位：从 (contentAbsoluteX, contentAbsoluteY) 起排
    //（调用方保证段从行首开始——block 子项与折行都会重置行首）；超宽折行的条件与
    // 测量口径完全一致。返回消耗的总高度（= 各行行高之和；行高 = 行内最高项，与测量同口径）。
    // vertical-align 语义见 node_flags.h：Default = 旧顶对齐（逐位不变），显式值才走行盒基线。
    static float layoutInlineRun(BoxModelEngine* engine,
                                 const std::vector<InlineRunItem>& run,
                                 float containerW, float contentAbsoluteX, float contentAbsoluteY);
};
