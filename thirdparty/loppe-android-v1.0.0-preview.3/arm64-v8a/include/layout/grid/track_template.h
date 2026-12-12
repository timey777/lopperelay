/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// 网格轨道模板解析：`grid-template-columns` / `grid-template-rows` 的字符串 → 轨道列表。
#pragma once

#include "grid_track.h"
#include <string>
#include <vector>

namespace loppe {

// 空格分隔，支持 `repeat(<整数>, <模板>)` 与 `minmax(<下限>, <弹性端>)`；
// 无法识别的段（如 repeat(auto-fill, ...)、未知函数）忽略；整串解析不出轨道时返回单个 auto。
std::vector<GridTrack> parseTracks(const std::string& s);

} // namespace loppe
