#pragma once
// 演示实现：不碰网络，直接放几台假设备进列表。
//
// 现在的默认已经是 LanPeerSource（真局域网），这个留给 `--demo`
// 和没有第二台机器时调布局用。换回来只要 LoppeRelayService::SetPeerSource。

#include "service/peer_source.h"

namespace lopperelay {

class LocalPeerSource : public IPeerSource {
public:
    const char* Kind() const override { return "本机数据"; }

    void Start(DeviceRegistry* registry, const PeerContext& ctx) override;
    void Stop() override;

private:
    DeviceRegistry* registry_ = nullptr;
};

}  // namespace lopperelay
