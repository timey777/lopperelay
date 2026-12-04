/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

// glyph_advance_cache.h — 码点前进宽度（advance）缓存，给文本排版的逐字度量提速。
//
// 用法：
//   loppe::GlyphAdvanceCache cache;          // 每个「字体 + 字号 + 缩放 + 斜体」一份
//   bool hit = false;
//   float adv = cache.find(cp, hit);
//   if (!hit) { adv = measureAdvance(cp); cache.store(cp, adv); }

#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace loppe {

class GlyphAdvanceCache {
public:
    // capacity：条目上限（<=0 视为 1）；超出时整表清空，不做逐条淘汰
    explicit GlyphAdvanceCache(std::size_t capacity = 8192);

    // 命中返回缓存的 advance（DIP）并置 hit=true；未命中返回 0 并置 hit=false
    float find(uint32_t codepoint, bool& hit) const;

    // 记录一个码点的 advance（DIP）；同码点重复写入覆盖
    void store(uint32_t codepoint, float advance);

    void clear();

    std::size_t size() const;

private:
    std::size_t capacity_;
    std::unordered_map<uint32_t, float> entries_;
};

} // namespace loppe
