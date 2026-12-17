#pragma once
// 桌面虚拟麦克风输出：把收到的 PCM 写进一个系统里可见的录音设备。
// Windows 写到 VB-CABLE / Voicemeeter 的 "CABLE Input" 渲染端点（需用户先装）；
// Linux 用 PulseAudio：建一个 null sink，PCM 写进去，Zoom 等选它的 .monitor 当麦克风。
// 不含平台 API 的通用部分只有 Open/WritePcm/Close 三件事。

#include <memory>

#include "transport/mic_bridge.h"

namespace lopperelay {

std::unique_ptr<transport::IMicSink> CreateMicOutput();

}  // namespace lopperelay
