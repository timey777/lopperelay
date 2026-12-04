/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// 单条 flex line 的尺寸解析：把一条 line 解到最终尺寸（主轴分配 → 交叉轴）。
#pragma once

#include "flex_line.h"
#include "engine/core/property_provider.h"

class BoxModelEngine;

namespace loppe {
    class ResolvedNode;

class FlexLineResolver {
public:
    // engine / container : 布局上下文与容器节点；props : 容器属性（align-items 等）
    // isRow : 主轴是否水平；gap : 主轴间距
    FlexLineResolver(BoxModelEngine* engine, ResolvedNode* container,
                     const IPropertyProvider* props, bool isRow, float gap);

    // 解析一条 line：定各子项主轴最终尺寸 → 尺寸变化的子项按最终尺寸重测一次 → 定交叉轴尺寸。
    //   containerCross / containerMain : 容器内容尺寸
    //   singleLine      : 容器不换行（flex-wrap: nowrap）
    //   crossByContent  : 容器交叉尺寸由内容决定 —— stretch 目标取重测后的行交叉尺寸，
    //                     而不是偏小的容器交叉尺寸
    void resolveLine(FlexLine& line, float containerCross, float containerMain,
                     bool singleLine, bool crossByContent);

private:
    // 主轴 grow / shrink 分配
    void distributeFreeSpace(FlexLine& line, float containerMain);
    // 重新累计 line 的 main / cross 尺寸（分配后或重测后调用）
    void refreshLine(FlexLine& line);

    void markChanged(ResolvedNode* child);   // 去重入列
    void flushRemeasures();                  // 每个变化子项按最终尺寸重测一次

    // 交叉轴：按对齐方式拉伸子项交叉尺寸
    void resolveStretch(FlexLine& line, float lineCrossSize);

    // 按主轴方向统一取宽 / 高
    float mainSizeOf(const ResolvedNode* n) const;
    float crossSizeOf(const ResolvedNode* n) const;
    float computedMainOf(const ResolvedNode* n) const;
    // 主轴 flex 基准 = 测量阶段定稿的内容尺寸（不含上一轮 grow / shrink 的结果）
    float flexBaseMainOf(const ResolvedNode* n) const;
    float minMainOf(const ResolvedNode* n) const;
    float maxMainOf(const ResolvedNode* n) const;
    void setComputedMain(ResolvedNode* n, float v);

    // 子项有效对齐：align-self（非 auto）覆盖容器 align-items
    AlignItems effectiveAlign(const IPropertyProvider& childProps) const;

    BoxModelEngine* engine_;
    ResolvedNode* node_;             // 容器节点
    const IPropertyProvider* props_; // 容器属性（align-items 等）
    bool isRow_;
    float gap_;
    std::vector<ResolvedNode*> changed_;   // 已去重的变化子项集
};

} // namespace loppe
