#include "model/device_registry.h"

#include <algorithm>

namespace lopperelay {
namespace {

bool IsSelf(const Device& d) { return d.isSelf(); }

bool BeforeInList(const Device& a, const Device& b)
{
    // 自己在最前
    if (a.isSelf() != b.isSelf()) return a.isSelf();

    // 在线优先
    if (a.online() != b.online()) return a.online();

    // 同状态按名字（大小写无关，简单到够用）
    const std::string& x = a.name();
    const std::string& y = b.name();
    const std::size_t n = x.size() < y.size() ? x.size() : y.size();
    for (std::size_t i = 0; i < n; ++i) {
        const unsigned char cx = static_cast<unsigned char>(x[i]);
        const unsigned char cy = static_cast<unsigned char>(y[i]);
        const unsigned char lx = cx >= 'A' && cx <= 'Z' ? cx + 32 : cx;
        const unsigned char ly = cy >= 'A' && cy <= 'Z' ? cy + 32 : cy;
        if (lx != ly) return lx < ly;
    }
    if (x.size() != y.size()) return x.size() < y.size();
    return a.id() < b.id();
}

}  // namespace

int DeviceRegistry::AddListener(Listener listener)
{
    const int token = nextToken_++;
    listeners_[token] = std::move(listener);
    return token;
}

void DeviceRegistry::RemoveListener(int token)
{
    listeners_.erase(token);
}

void DeviceRegistry::Upsert(const Device& device)
{
    for (std::size_t i = 0; i < devices_.size(); ++i) {
        if (devices_[i].id() != device.id()) continue;

        // 更新时保住本机标记：self 只有 LoppeRelayService 知道，发现层不该覆盖它
        const bool wasSelf = devices_[i].isSelf();
        devices_[i] = device;
        if (wasSelf) devices_[i].MarkSelf();
        Sort();
        Notify();
        return;
    }

    devices_.push_back(device);
    Sort();
    Notify();
}

void DeviceRegistry::Remove(const std::string& id)
{
    const std::size_t before = devices_.size();
    devices_.erase(std::remove_if(devices_.begin(), devices_.end(),
                                  [&id](const Device& d) { return d.id() == id; }),
                   devices_.end());
    if (devices_.size() != before) Notify();
}

void DeviceRegistry::SetOnline(const std::string& id, bool online)
{
    for (std::size_t i = 0; i < devices_.size(); ++i) {
        if (devices_[i].id() != id) continue;
        if (devices_[i].online() == online) return;
        devices_[i].SetOnline(online);
        Sort();
        Notify();
        return;
    }
}

void DeviceRegistry::SetQueued(const std::string& id, int queued)
{
    for (std::size_t i = 0; i < devices_.size(); ++i) {
        if (devices_[i].id() != id) continue;
        if (devices_[i].queued() == queued) return;
        devices_[i].SetQueued(queued);
        Notify();
        return;
    }
}

void DeviceRegistry::ClearPeers()
{
    const std::size_t before = devices_.size();
    devices_.erase(std::remove_if(devices_.begin(), devices_.end(),
                                  [](const Device& d) { return !d.isSelf(); }),
                   devices_.end());
    if (devices_.size() != before) Notify();
}

const Device* DeviceRegistry::Find(const std::string& id) const
{
    for (std::size_t i = 0; i < devices_.size(); ++i) {
        if (devices_[i].id() == id) return &devices_[i];
    }
    return nullptr;
}

int DeviceRegistry::Count() const
{
    int n = 0;
    for (std::size_t i = 0; i < devices_.size(); ++i) {
        if (!devices_[i].isSelf()) ++n;
    }
    return n;
}

int DeviceRegistry::OnlineCount() const
{
    int n = 0;
    for (std::size_t i = 0; i < devices_.size(); ++i) {
        if (!devices_[i].isSelf() && devices_[i].online()) ++n;
    }
    return n;
}

void DeviceRegistry::Sort()
{
    std::stable_sort(devices_.begin(), devices_.end(), BeforeInList);
}

void DeviceRegistry::Notify()
{
    // 拷贝一份再叫：回调里可能会退订，直接遍历 map 会踩空
    std::vector<Listener> snapshot;
    snapshot.reserve(listeners_.size());
    for (std::map<int, Listener>::const_iterator it = listeners_.begin();
         it != listeners_.end(); ++it) {
        snapshot.push_back(it->second);
    }
    for (std::size_t i = 0; i < snapshot.size(); ++i) {
        if (snapshot[i]) snapshot[i]();
    }
}

}  // namespace lopperelay
