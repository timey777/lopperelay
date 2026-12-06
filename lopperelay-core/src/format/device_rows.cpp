#include "format/device_rows.h"

#include "format/dsl_text.h"
#include "model/device.h"

namespace lopperelay {
namespace {

// 设备图标：用一个带边框的小块画屏幕 / 手机，不依赖图片资源。
// 两端 .lui 各自定义 .ic-screen / .ic-phone 的尺寸与颜色。
const char* IconClass(Platform platform, bool offline)
{
    const bool phone = (platform == Platform::Android);
    if (offline) return phone ? "ic-phone ic-phone-off" : "ic-screen ic-screen-off";
    return phone ? "ic-phone" : "ic-screen";
}

}  // namespace

std::string BuildTargetRowsDsl(
    const std::vector<SendTarget>& targets,
    const std::function<bool(const SendTarget&)>& isSelected)
{
    if (targets.empty()) {
        return "panel(class=\"device device-off\") {"
               " panel(class=\"dev-main\") {"
               " text(class=\"dev-name-t\", value=\"还没有发现设备\")"
               " } }";
    }

    std::string rows;
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const SendTarget& t = targets[i];
        if (i > 0) rows += ',';

        const bool offline = !t.online;

        rows += "panel(id=\"dev-";
        rows += std::to_string(i);
        rows += "\", class=\"device";
        rows += offline ? " device-off" : "";   // 没会话：整张卡降饱和，和"在线但还没握手"区分开
        if (isSelected && isSelected(t)) rows += " device-sel";
        rows += "\") {";

        rows += " panel(class=\"dev-icon";
        rows += offline ? " dev-icon-off" : "";
        rows += "\") { panel(class=\"";
        rows += IconClass(t.platform, offline);
        rows += "\") },";

        rows += " panel(class=\"dev-main\") {";
        rows += " panel(class=\"dev-name\") {";
        rows += " text(class=\"dev-name-t\", value=\"";
        rows += EscapeDsl(t.peerName);
        rows += "\"), panel(class=\"";
        rows += offline ? "dot dot-off" : "dot";
        rows += "\") }";
        // 小标：组名 + IP（多组时区分身份；IP 帮人确认连的是哪台机器）
        std::string sub = EscapeDsl(t.groupName);
        if (!t.ip.empty()) sub += " · " + t.ip;
        rows += ", text(class=\"dev-group\", value=\"";
        rows += sub;
        rows += "\")";
        rows += " }";

        rows += " }";
    }
    return rows;
}

std::string BuildDeviceRowsDsl(const DeviceRegistry& registry)
{
    const std::vector<Device>& devices = registry.All();

    // 一台都没有：放一张说明卡，保持设备条的版式不塌（列表为空时高度会归零）
    if (devices.empty()) {
        return "panel(class=\"device device-off\") {"
               " panel(class=\"dev-main\") {"
               " text(class=\"dev-name-t\", value=\"还没有发现设备\")"
               " } }";
    }

    std::string rows;
    for (std::size_t i = 0; i < devices.size(); ++i) {
        const Device& d = devices[i];
        if (i > 0) rows += ',';

        const bool offline = !d.online();

        // 状态点：绿 = 在线，橙 = 离线但有队列，灰 = 离线 / 本机。
        // 队列数量不上卡片——发件箱那一栏按设备列着，同一个数不报两遍。
        std::string dotClass = "dot";
        if (d.isSelf()) {
            dotClass = "dot dot-off";
        } else if (offline) {
            dotClass = (d.queued() > 0) ? "dot dot-warn" : "dot dot-off";
        }

        // 卡片横排（设计稿是窗口顶部一条设备带）：图标块 + 名字 + 状态点
        rows += "panel(class=\"device";
        rows += offline ? " device-off" : "";
        rows += "\") {";

        rows += " panel(class=\"dev-icon";
        rows += offline ? " dev-icon-off" : "";
        rows += "\") { panel(class=\"";
        rows += IconClass(d.platform(), offline);
        rows += "\") },";

        rows += " panel(class=\"dev-main\") {";
        rows += " panel(class=\"dev-name\") {";
        rows += " text(class=\"dev-name-t\", value=\"";
        rows += EscapeDsl(d.name());
        rows += "\"), panel(class=\"";
        rows += dotClass;
        rows += "\") }";
        // IP 小标：本机没有对外 IP，不显示；离线设备保留最近一次的 IP
        if (!d.ip().empty()) {
            rows += ", text(class=\"dev-group\", value=\"";
            rows += d.ip();
            rows += "\")";
        }
        rows += " }";

        rows += " }";
    }
    return rows;
}

}  // namespace lopperelay
