/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// 块级布局：子项垂直堆叠，叶子文本按可用宽换行。两个入口按 measureBlock → layoutBlock 顺序调用。
#pragma once

#include <memory>
namespace loppe { class ResolvedNode; }
class BoxModelEngine;

class BlockLayout {
public:
    // 量子项内在尺寸并定容器尺寸（子项垂直堆叠，叶子文本按可用宽换行）。
    //   availableForChildrenW/H : 给子项测量的可用尺寸
    //   requestedW/H            : 已确定的内容尺寸，AUTO_SENTINEL 表示未定（此时取内在尺寸）
    static void measureBlock(BoxModelEngine* engine, loppe::ResolvedNode* node,
                             float availableForChildrenW, float availableForChildrenH,
                             float requestedW, float requestedH);

    // 定位子项（内容盒左上角 contentAbsoluteX / contentAbsoluteY）并递归。
    static void layoutBlock(BoxModelEngine* engine, loppe::ResolvedNode* node,
                            float contentAbsoluteX, float contentAbsoluteY);

    // 按子项当前尺寸算内容尺寸（block 子项各占一行，其余并排、超宽换行）；只读，不改尺寸。
    //   availContentW : 可用内容宽（文本换行用）
    static void contentSizeOf(loppe::ResolvedNode* node, float availContentW,
                              float& outW, float& outH);
};
