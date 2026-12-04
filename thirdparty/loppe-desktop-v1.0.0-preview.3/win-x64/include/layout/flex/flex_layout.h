/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// Flex 布局。
#pragma once

#include "engine/core/node_flags.h"

namespace loppe {
    class ResolvedNode;

// 主轴是否水平（row / row-reverse）。
bool isRowDirection(FlexDirection direction);
}

class BoxModelEngine;

class FlexLayout {
public:
    // 量子项内在尺寸并定容器尺寸（换行后取各行主轴最大 / 交叉之和）。
    //   availableForChildrenW/H : 给子项测量的可用尺寸
    //   requestedW/H            : 已确定的内容尺寸，AUTO_SENTINEL 表示未定
    static void measureFlex(BoxModelEngine* engine, loppe::ResolvedNode* node,
                            float availableForChildrenW, float availableForChildrenH,
                            float requestedW, float requestedH);

    // 按 node 已定的内容尺寸解析子项最终尺寸（grow / shrink / stretch、交叉轴压缩），并递归。不定位。
    static void resolveFlex(BoxModelEngine* engine, loppe::ResolvedNode* node);

    // 定位子项（内容盒左上角 contentAbsoluteX / contentAbsoluteY）并递归，不改尺寸。
    static void positionFlex(BoxModelEngine* engine, loppe::ResolvedNode* node,
                             float contentAbsoluteX, float contentAbsoluteY);

    // 按子项当前尺寸算内容需多大（换行后取各行主轴最大 / 交叉之和）；只读，不改尺寸。
    static void contentSizeOf(loppe::ResolvedNode* node, float& outW, float& outH);

    // 该轴尺寸是否由父级 flex 分配（stretch / grow / shrink）。为 true 时不要按内容回写尺寸。
    static bool axisAllocatedByParent(const loppe::ResolvedNode* node, bool axisIsHeight);
};
