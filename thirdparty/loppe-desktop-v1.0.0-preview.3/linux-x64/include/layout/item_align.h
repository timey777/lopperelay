/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include "engine/core/node_flags.h"
#include "engine/core/property_provider.h"

namespace loppe {

// 子项在交叉轴上的有效对齐：align-self（非 auto）覆盖容器的 align-items，与 CSS 一致。
inline AlignItems resolveItemAlign(const IPropertyProvider& parentProp,
                                   const IPropertyProvider& childProp) {
    const AlignSelf self = childProp.getAlignSelf();
    if (self == AlignSelf::Auto) return parentProp.getAlignItems();
    switch (self) {
    case AlignSelf::Center:    return AlignItems::Center;
    case AlignSelf::FlexEnd:   return AlignItems::FlexEnd;
    case AlignSelf::FlexStart: return AlignItems::FlexStart;
    case AlignSelf::Baseline:  return AlignItems::Baseline;
    case AlignSelf::Stretch:
    default:                   return AlignItems::Stretch;
    }
}

} // namespace loppe
