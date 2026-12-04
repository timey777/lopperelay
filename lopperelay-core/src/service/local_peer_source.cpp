#include "service/local_peer_source.h"

namespace lopperelay {

void LocalPeerSource::Start(DeviceRegistry* registry, const PeerContext& ctx)
{
    (void)ctx;
    registry_ = registry;
    if (registry_ == nullptr) return;

    // 三台假设备：在线一台、离线一台（带队列）、安卓一台。
    // 覆盖界面上要显示的三种状态，够用来调布局。
    registry_->Upsert(Device("demo-laptop", "沉稳的山猫", Platform::Windows, true));
    registry_->Upsert(Device("demo-vm", "清朗的喜鹊", Platform::Linux, false));
    registry_->Upsert(Device("demo-phone", "灵动的水獭", Platform::Android, true));

    registry_->SetQueued("demo-vm", 3);
}

void LocalPeerSource::Stop()
{
    if (registry_ != nullptr) registry_->ClearPeers();
    registry_ = nullptr;
}

}  // namespace lopperelay
