#include "model/device.h"

namespace lopperelay {

const char* PlatformLabel(Platform platform)
{
    switch (platform) {
        case Platform::Windows: return "Windows";
        case Platform::Linux:   return "Linux";
        case Platform::MacOS:   return "macOS";
        case Platform::Android: return "Android";
        case Platform::Esp32:   return "ESP32";
        default:                return "未知";
    }
}

Device::Device(std::string id, std::string name, Platform platform, bool online)
    : id_(std::move(id))
    , name_(std::move(name))
    , platform_(platform)
    , online_(online)
{
}

}  // namespace lopperelay
