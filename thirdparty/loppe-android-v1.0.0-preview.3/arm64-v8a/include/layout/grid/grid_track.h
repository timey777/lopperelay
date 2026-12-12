/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// 网格轨道的值对象：单个尺寸值（px / % / fr / auto）与一条轨道（minmax(min, max)）。
#pragma once

namespace loppe {

// 一个轨道尺寸值（CSS <track-breadth>）：单位 + 数值。
class TrackBreadth {
public:
    enum class Unit { Px, Percent, Flex, Auto };

    TrackBreadth() = default;
    static TrackBreadth px(float v);
    static TrackBreadth percent(float v);
    static TrackBreadth flex(float fr);
    static TrackBreadth autoSize();

    Unit unit() const { return unit_; }
    float value() const { return value_; }
    bool isFlexible() const { return unit_ == Unit::Flex; }
    float flexFactor() const { return unit_ == Unit::Flex ? value_ : 0.0f; }
    // auto / fr 的下限跟随内容；px / % 的下限就是声明值
    bool hasAutomaticMinimum() const { return unit_ == Unit::Auto || unit_ == Unit::Flex; }

    // 容器尺寸未定时的尺寸：px 取声明值，auto / fr 取 content，% 取 0
    float intrinsicSize(float content) const;
    // 容器内容尺寸为 containerContent 时的基础尺寸：fr 取 0（由分配步骤补），% 按容器折算
    float definiteSize(float containerContent, float content) const;
    // 作为 minmax 下限时的取值：auto 取 content，% 按 containerContent 折算，fr 取 0
    float floorSize(float containerContent, float content) const;

private:
    Unit unit_ = Unit::Auto;
    float value_ = 0.0f;
};

// 一条轨道（CSS minmax(min, max)）。单值写法等价 minmax(auto, <值>)；
// px / % 的单值轨道下限就是它自己。
class GridTrack {
public:
    GridTrack() = default;                         // auto
    explicit GridTrack(TrackBreadth size);         // 单值：下限取自动下限
    GridTrack(TrackBreadth minTrack, TrackBreadth maxTrack);

    bool isFlexible() const { return max_.isFlexible(); }
    float flexFactor() const { return max_.flexFactor(); }
    // 轨道下限：minmax 的 min；单值 auto / fr 跟随内容，px / % 取声明值
    float floorSize(float containerContent, float content) const;
    // 尺寸是否随内容增长：minmax(<长度>, …) 为 false，单值 auto / fr（即 minmax(auto, …)）为 true
    bool growsWithContent() const;
    // 容器尺寸未定时该轨道贡献的尺寸（不小于下限；不随内容增长的轨道只报下限）
    float intrinsicSize(float content) const;
    // 容器内容尺寸确定时的基础尺寸；fr 轨道返回下限，实际尺寸由分配步骤定
    float definiteSize(float containerContent, float content) const;

private:
    TrackBreadth min_;
    TrackBreadth max_;
    bool hasExplicitMin_ = false;
};

} // namespace loppe
