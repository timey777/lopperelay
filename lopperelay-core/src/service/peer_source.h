#pragma once
// 设备从哪来（策略模式）。
//
// 界面只认 DeviceRegistry，不认下面这个接口 —— 所以换发现方式时，
// 界面、发送逻辑一行都不用改：
//
//   LocalPeerSource  —— 写死的假设备，用来调布局 / 演示
//   LanPeerSource    —— UDP 多播 + tag 校验（现在的默认）
//
// 新实现要做的只有一件事：把发现的设备 Upsert 进 registry，掉线的 SetOnline(false)。

#include <functional>
#include <string>

#include "identity/identity.h"
#include "link/peer_link.h"
#include "model/device_registry.h"

namespace lopperelay {

// 发现层启动时拿到的"我是谁"。策略实现自己取需要的字段。
struct PeerContext {
    const Identity*    identity   = nullptr;
    const std::string* selfId     = nullptr;
    const std::string* deviceName = nullptr;
    Platform           platform   = Platform::Unknown;  // 本机平台（广播出去用）

    // 连接层（可选）。发现层只负责"谁在网里"，建立安全连接是另一件事：
    //   · 有 sink：把看到的设备丢给 Offer()，并从 ListenPort() 取端口写进广播包
    //   · 没有 sink：纯发现（自检、只看列表的场景）
    link::IPeerLinkSink* link     = nullptr;
};

class IPeerSource {
public:
    // 把"在 UI 线程执行"的能力注入进来：core 不依赖引擎，
    // 桌面端传 loppe::UiDispatcher::post，安卓端同理。
    using UiPost = std::function<void(std::function<void()>)>;

    virtual ~IPeerSource() {}

    // 用于界面上显示"当前发现方式"
    virtual const char* Kind() const = 0;

    virtual void Start(DeviceRegistry* registry, const PeerContext& ctx) = 0;
    virtual void Stop() = 0;

    // 外界要求"现在就找一遍"（界面上的搜索按钮、系统唤醒）。
    // 必须在任意线程都能安全调用；默认空实现 = 这种策略不需要主动找。
    virtual void Refresh() {}

    // 连接层报告某台设备的会话状态：
    //   reachable = true  —— 已经握手成功（确实知道密码），能收能发
    //   reachable = false —— 会话断了（对端关闭 / 保活判死 / 写失败）。**这是"立刻置灰"的信号**：
    //                       心跳过期要等两分钟，而设备关机这件事 TCP 比心跳先知道。
    // 回调发生在连接层的工作线程上；实现要自己把结果送回 UI 线程（SetUiPost 那套）。
    // 默认空实现：只靠广播判在线的策略用不上。
    virtual void OnSessionState(const std::string& peerId, bool reachable)
    {
        (void)peerId;
        (void)reachable;
    }

    // 后台线程需要改列表时，用它把任务送回 UI 线程。
    // 默认空实现：单线程策略（比如假数据）用不上。
    virtual void SetUiPost(UiPost post) { (void)post; }
};

}  // namespace lopperelay
