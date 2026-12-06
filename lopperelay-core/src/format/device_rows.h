#pragma once
// 设备列表 → 卡片 DSL 字符串。
//
// 这一份被桌面端和安卓端共用：两端只在自己的 .lui 里定义样式，
// 卡片的结构（图标块 + 名字 + 状态点）在这里定义一次。
//
// 用到的 class 名是两端 .lui 必须提供的契约：
//   device（在线）/ device device-off（离线）
//   dev-icon / dev-icon-off
//   ic-screen / ic-phone（+ ic-screen-off / ic-phone-off）
//   dev-main / dev-name / dev-name-t
//   dot（在线）/ dot dot-warn（离线但有队列）/ dot dot-off（离线或本机）
//
// 图标是画出来的（带边框的小块），不用图片资源，所以两端都不会缺图。

#include <functional>
#include <string>

#include "model/device_registry.h"
#include "service/lopperelay_groups.h"

namespace lopperelay {

// 注册表为空时返回一张"还没有发现设备"的说明卡，避免设备条高度塌成 0
std::string BuildDeviceRowsDsl(const DeviceRegistry& registry);

// 多组版本：接收所有组的发送目标，每张卡带 id="dev-<序号>" 供拖放命中。
// id 里的序号就是 targets 的下标，界面命中后用同一个下标回查 groupId/peerId。
// 卡片上还会显示组名小标（多组时区分同一台设备在不同组里的身份）。
// isSelected 非空时，选中的卡片额外带 class="device-sel"（两端 .lui 各自定义样式）。
std::string BuildTargetRowsDsl(
    const std::vector<SendTarget>& targets,
    const std::function<bool(const SendTarget&)>& isSelected = {});

// 注：文件/记录相关行在 format/transfer_rows.h（收件目录浏览、统一动态流）。

}  // namespace lopperelay
