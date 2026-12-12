/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// 一条 flex line 的几何：方向判定、主轴/交叉轴取值、换行分段、主轴剩余空间的分配偏移。
#pragma once

#include "engine/core/node_flags.h"
#include <cstddef>
#include <vector>

namespace loppe {
    class ResolvedNode;

// 一条 flex line 的数据：flex-wrap 换行分段后的子项索引（flow 序号）+ 主/交叉尺寸。
struct FlexLine {
    std::vector<size_t> childIndices;
    float mainSize = 0.0f;
    float crossSize = 0.0f;
};

// 是否反向（row-reverse / column-reverse）
bool isReverseDirection(FlexDirection direction);

// 子项 margin box 在主 / 交叉轴上的尺寸
float mainAxisSize(const ResolvedNode* node, bool isRow);
float crossAxisSize(const ResolvedNode* node, bool isRow);

// 按容器主轴可用尺寸把子项分组成行；isWrap 为 false 时只有一行。
// availableMain <= 0 视为不限制（不换行）。
void collectFlexLines(ResolvedNode* node, float availableMain, bool isRow, bool isWrap, float gap,
                      std::vector<FlexLine>& outLines);

// 主轴剩余空间按 justify-content 分配的偏移：整行起点 + 子项间额外间距。
// freeMain 为负时不产生负间距（start 可能为负）。
struct JustifyOffsets {
    float start = 0.0f;
    float gapStep = 0.0f;
};
JustifyOffsets justifyOffsets(JustifyContent justify, float freeMain, size_t childCount);

} // namespace loppe
