#pragma once
// 一台设备。值对象：用 id 判等，状态变化通过 Registry 更新。

#include <string>

namespace lopperelay {

enum class Platform {
    Unknown = 0,
    Windows,
    Linux,
    MacOS,
    Android,
    Esp32,
};

// 界面上显示的平台名（"Windows" / "安卓" / "ESP32"）
const char* PlatformLabel(Platform platform);

class Device {
public:
    Device() = default;
    Device(std::string id, std::string name, Platform platform, bool online);

    const std::string& id() const { return id_; }
    const std::string& name() const { return name_; }
    const std::string& ip() const { return ip_; }
    Platform platform() const { return platform_; }
    bool online() const { return online_; }

    // 待发队列长度：离线设备的文件排在这里，界面上要显示"队列 3"
    int queued() const { return queued_; }

    // 本机自己（列表里要标出来，不能把自己当发送目标）
    bool isSelf() const { return self_; }

    void SetOnline(bool online) { online_ = online; }
    void SetIp(std::string ip) { ip_ = std::move(ip); }
    void SetQueued(int queued) { queued_ = queued < 0 ? 0 : queued; }
    void MarkSelf() { self_ = true; }

    bool operator==(const Device& other) const { return id_ == other.id_; }
    bool operator!=(const Device& other) const { return !(*this == other); }

private:
    std::string id_;
    std::string name_;
    std::string ip_;        // 最近一次广播的来源 IP（界面显示用；自己没有）
    Platform    platform_ = Platform::Unknown;
    bool        online_ = false;
    int         queued_ = 0;
    bool        self_ = false;
};

}  // namespace lopperelay
