#pragma once
// 探测调度：此刻该向哪个地址发一条单播询问。
//
// 只做算术：不碰 socket、不碰线程、不看设备表。这样"退避是不是按预期在退"
// 可以拿时间轴直接测，不用等真实网络。发现层每个循环节问一次 Due()，
// 把拿到的地址逐条发出去；听到回应调 Touch()，网卡变了调 SetInterfaces()。
//
// 两档：已知对端按指数退避点名（2s→4s→…→10s 封顶），网段首扫按 64 个一拍分片，
// 一轮扫完歇 sweepIntervalMs（10 秒）再来。分片是为了不在一瞬间把 253 个包全糊出去。

#include <cstdint>
#include <map>
#include <vector>

#include "net/interface_info.h"

namespace lopperelay {

struct ProbeConfig {
    int hotMs           = 10000;  // 听到过它：多久再点名一次（与心跳同量级）
    int firstMs         = 2000;   // 沉默后第一次重试
    // 退避上限。原来是 60 秒——设备掉线再上线要等一分钟才被点名，实际用起来就是
    // "一直看不见对方"。现在封顶 10 秒：沉默设备每 10 秒点一次，代价是几十个
    // 已知地址的包量，换来"最多 10 秒就能发现"。
    int maxMs           = 10000;
    // 一个网段扫完一轮歇多久再扫。253 个地址 ≈ 20KB，10 秒一轮 = 每秒约 25 个包，
    // 局域网/笔记本上可以忽略；原来是 120 秒，新设备上线（组播不通时）最长要等两分钟。
    // 已建档的地址不走这条（它们按上面的 hot/退避点名），这里只管"还没见过的地址"。
    int sweepIntervalMs = 10000;
    int sweepBatch      = 64;     // 每一拍最多发多少个（削峰）
    int sweepGapMs      = 200;    // 两拍之间至少隔多久
};

struct ProbeTarget {
    std::uint32_t addr = 0;
    int           port = 0;
};

class ProbeSchedule {
public:
    void Configure(const ProbeConfig& config);

    // 网卡快照（含端口）：重算要扫的网段，并立刻安排一轮首扫。
    // 快照没变时调用无副作用（发现层每 5 秒对一次网卡，直接调就行）。
    void SetInterfaces(const std::vector<net::LocalInterface>& interfaces, int port);

    // 又听到它了（组播、回应都算）：回到 hot 档；未知地址顺手建档。
    void Touch(std::uint32_t addr, int port);

    // 手动地址 / 地址簿：立刻点名一次
    void AddPeer(std::uint32_t addr, int port);

    // 立刻重扫当前网段（刷新按钮、网卡变化、系统唤醒）
    void Rescan();

    // 取此刻该发的目标（最多 maxCount 个），并把这些地址的下次时间排好
    void Due(long long nowMs, int maxCount, std::vector<ProbeTarget>* out);

    void        Clear();
    std::size_t peerCount() const { return peers_.size(); }
    std::size_t sweepTotal() const { return sweep_.size(); }

private:
    struct Peer {
        int       port  = 0;
        int       gapMs = 0;     // 本次与下次的间隔
        long long dueMs = 0;     // 下次该发的时间；<0 = 等下个时段（刚听到）
    };

    void RebuildSweep();
    void SweepBatch(long long nowMs, std::vector<ProbeTarget>* out, int budget);

    ProbeConfig                    config_;
    std::map<std::uint32_t, Peer>  peers_;
    std::vector<std::uint32_t>     sweep_;        // 待扫地址（网络序）
    std::size_t                    sweepCursor_ = 0;
    long long                      sweepAtMs_   = 0;   // 下一拍最早什么时候发
    int                            port_        = 0;
    std::vector<net::LocalInterface> interfaces_;
};

}  // namespace lopperelay
