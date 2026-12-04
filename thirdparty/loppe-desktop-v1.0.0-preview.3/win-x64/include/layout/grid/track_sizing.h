/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// 网格轨道最终尺寸的计算。
#pragma once

#include "grid_track.h"
#include <vector>

namespace loppe {

// 计算轨道最终尺寸。
//   containerContent : 容器内容尺寸；< 0 表示未定（求内在尺寸，fr / % 无参照）
//   contentPerTrack  : 每个轨道的内容尺寸（auto 轨道取它作尺寸，有自动下限的轨道取它当下限）
// 各轨道不小于自身下限；下限之和超出容器时保持下限、不做压缩。
std::vector<float> resolveTrackSizes(
    const std::vector<GridTrack>& tracks,
    float containerContent,
    const std::vector<float>& contentPerTrack,
    float gap);

} // namespace loppe
