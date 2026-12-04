/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// 简化版 CSS Grid 布局。
//
// 支持的 grid-template-columns / grid-template-rows 取值：px / % / fr / auto、
// repeat(<整数>, <模板>)、minmax(<下限>, <弹性端>)；gap 单值；auto-placement 按文档顺序行优先填格；
// auto 尺寸的子项默认 stretch 填满 cell。
//
// 例：`grid-template-columns: repeat(3, minmax(200px, 1fr))` 三列等宽、每列不窄于 200px；
// 容器更窄时列宽停在 200px、网格整体溢出。`1fr` 等价 `minmax(auto, 1fr)`，下限是该列内容宽。
#pragma once

namespace loppe {
    class ResolvedNode;
}
class BoxModelEngine;

class GridLayout {
public:
    // 量子项内在尺寸并定容器尺寸（auto 宽 = 各列轨道之和 + 间距）。
    //   availableForChildrenW/H : 给子项测量的可用尺寸
    //   requestedW/H            : 已确定的内容尺寸，AUTO_SENTINEL 表示未定
    static void measureGrid(BoxModelEngine* engine, loppe::ResolvedNode* node,
                            float availableForChildrenW, float availableForChildrenH,
                            float requestedW, float requestedH);

    // 按 node 已定的内容尺寸解析轨道与子项最终尺寸（轨道分配 + stretch），并递归。
    static void resolveGrid(BoxModelEngine* engine, loppe::ResolvedNode* node);

    // 只定位子项（内容盒左上角 contentAbsoluteX / contentAbsoluteY）并递归，不改尺寸。
    static void positionGrid(BoxModelEngine* engine, loppe::ResolvedNode* node,
                             float contentAbsoluteX, float contentAbsoluteY);

    // 该轴尺寸是否已由父级 grid 分配（宽度：auto 宽必被 stretch 改写；
    // 高度：auto 高且有效对齐为 stretch 时才由行高改写）。为 true 时不要按内容回写尺寸。
    static bool itemAxisAllocatedByGrid(const loppe::ResolvedNode* node, bool axisIsHeight);
};
