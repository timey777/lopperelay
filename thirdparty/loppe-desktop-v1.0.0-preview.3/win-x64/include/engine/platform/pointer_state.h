/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// pointer_state.h
#pragma once

namespace loppe {

// 平台采样到的指针状态。
struct PointerState {
    double x = 0.0;          // 光标位置，相对窗口客户区（像素；窗外为负 / 超界，按原值用）
    double y = 0.0;
    unsigned int held = 0u;  // 按住的键位：bit0 左 / bit1 右 / bit2 中
    bool captured = false;   // 本窗口当前持有系统指针捕获
    bool sampled = false;    // true = 以上字段有效；false = 该平台无法采样
};

} // namespace loppe
