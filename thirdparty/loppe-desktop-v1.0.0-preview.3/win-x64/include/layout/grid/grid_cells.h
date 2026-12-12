/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// 网格几何：哪些子项参与排布、每个 cell 需要多大、行列轨道最终多宽多高。
#pragma once

#include <vector>

namespace loppe {
    class ResolvedNode;

// 一次网格布局的几何快照：参与排布的子项（文档顺序，行优先填格）+ 行列尺寸。
// 尺寸随布局阶段变化，每次用都重新 buildGridCells，不要跨阶段复用同一个对象。
struct GridCells {
    std::vector<ResolvedNode*> items;
    std::vector<float> colSizes;
    std::vector<float> rowSizes;
    int numCols = 1;
    int numRows = 1;

    // 第 index 个子项落在第几行 / 第几列
    int rowOf(size_t index) const;
    int colOf(size_t index) const;

    // 某行 / 某列的尺寸；越界返回 0
    float rowSize(int row) const;
    float colSize(int col) const;
};

// 直接参与网格排布的子项：按文档顺序，跳过 display:none。
std::vector<ResolvedNode*> collectGridItems(ResolvedNode* node);

// 解析行列轨道尺寸。
//   containerW / containerH : 容器内容尺寸；< 0 表示求内在尺寸（fr / % 无解析参照）
GridCells buildGridCells(ResolvedNode* node, const std::vector<ResolvedNode*>& items,
                         float containerW, float containerH);

// 轨道尺寸之和 + (n-1) 个间距。
float sumWithGaps(const std::vector<float>& sizes, float gap);

} // namespace loppe
