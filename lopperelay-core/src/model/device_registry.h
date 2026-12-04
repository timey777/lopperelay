#pragma once
// 设备列表（观察者模式）。
//
// 谁写：发现层（现在 LocalPeerSource，以后 LanPeerSource）、发送队列。
// 谁读：界面。
// 中间没有轮询：界面订阅一次，列表一变就被叫醒。

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "model/device.h"

namespace lopperelay {

class DeviceRegistry {
public:
    using Listener = std::function<void()>;

    // 返回订阅号，退订时用它
    int  AddListener(Listener listener);
    void RemoveListener(int token);

    // 存在则更新（保留 self 标记和队列数），不存在则追加
    void Upsert(const Device& device);
    void Remove(const std::string& id);
    void SetOnline(const std::string& id, bool online);
    void SetQueued(const std::string& id, int queued);

    // 清掉除自己以外的所有设备（换密码时用：旧身份的设备不该留在列表里）
    void ClearPeers();

    // 自己在第 0 个，其余在线优先、再按名字
    const std::vector<Device>& All() const { return devices_; }
    const Device* Find(const std::string& id) const;

    int Count() const;        // 不含自己
    int OnlineCount() const;  // 不含自己

private:
    void Sort();
    void Notify();

    std::vector<Device>        devices_;
    std::map<int, Listener>    listeners_;
    int                        nextToken_ = 1;
};

}  // namespace lopperelay
