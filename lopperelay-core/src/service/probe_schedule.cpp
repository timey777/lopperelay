#include "service/probe_schedule.h"

#include <algorithm>

namespace lopperelay {
namespace {

// 一个网段最多扫多少个地址。家用 /24 是 254；掩码比 /23 还宽（/16 之类）
// 说明这不是常见的局域网配置，退化成"地址所在的那一个 /24"——
// 扫 /16 是 6 万包，纯属给网络添堵。
constexpr std::uint64_t kMaxSubnetHosts = 512;
constexpr std::uint64_t kFallbackHosts  = 256;

// 只探正常的单播地址：0/8、127/8、224/4（组播）、240/4（保留）都不探
bool ProbeableAddress(std::uint32_t networkOrder)
{
    const std::uint32_t first = (ntohl(networkOrder) >> 24) & 0xffu;
    return first != 0 && first != 127 && first < 224;
}

}  // namespace

void ProbeSchedule::Configure(const ProbeConfig& config)
{
    config_ = config;
}

void ProbeSchedule::SetInterfaces(const std::vector<net::LocalInterface>& interfaces, int port)
{
    port_ = port;
    if (interfaces == interfaces_) return;   // 地址没变：别把扫到一半的进度冲掉

    interfaces_ = interfaces;
    RebuildSweep();
    Rescan();
}

void ProbeSchedule::RebuildSweep()
{
    sweep_.clear();
    sweepCursor_ = 0;

    for (const net::LocalInterface& item : interfaces_) {
        const std::uint32_t addr = ntohl(item.addr);
        const std::uint32_t mask = ntohl(item.mask);

        std::uint32_t base  = addr & mask;
        std::uint64_t count = static_cast<std::uint64_t>(~mask) + 1;  // 含网络/广播地址
        if (count <= 2 || count > kMaxSubnetHosts) {
            base  = addr & 0xffffff00u;
            count = kFallbackHosts;
        }

        for (std::uint64_t i = 1; i + 1 < count; ++i) {
            const std::uint32_t candidate = base + static_cast<std::uint32_t>(i);
            if (candidate == addr) continue;   // 自己不用探
            sweep_.push_back(htonl(candidate));
        }
    }

    std::sort(sweep_.begin(), sweep_.end());
    sweep_.erase(std::unique(sweep_.begin(), sweep_.end()), sweep_.end());
    sweep_.erase(std::remove_if(sweep_.begin(), sweep_.end(),
                                [](std::uint32_t v) { return !ProbeableAddress(v); }),
                 sweep_.end());
}

void ProbeSchedule::Touch(std::uint32_t addr, int port)
{
    if (addr == 0) return;
    Peer& peer = peers_[addr];
    if (port > 0) peer.port = port;
    if (peer.port <= 0) peer.port = port_;
    peer.gapMs = config_.hotMs;
    peer.dueMs = -1;   // 刚听到：下个时段再点名，别立刻重复问
}

void ProbeSchedule::AddPeer(std::uint32_t addr, int port)
{
    if (addr == 0) return;
    Peer& peer = peers_[addr];
    peer.port  = port > 0 ? port : port_;
    peer.gapMs = 0;
    peer.dueMs = 0;   // 立刻探
}

void ProbeSchedule::Rescan()
{
    sweepCursor_ = 0;
    sweepAtMs_   = 0;
}

void ProbeSchedule::Due(long long nowMs, int maxCount, std::vector<ProbeTarget>* out)
{
    if (out == nullptr || maxCount <= 0) return;

    // 1) 已知对端：按各自节奏点名。发一次间隔就翻倍，听到回应时 Touch 拉回 hot。
    for (auto& kv : peers_) {
        if (static_cast<int>(out->size()) >= maxCount) return;
        Peer& peer = kv.second;
        const int port = peer.port > 0 ? peer.port : port_;
        if (port <= 0) continue;

        if (peer.dueMs < 0) {          // 刚听到，从此刻起算一个 hot 周期
            peer.dueMs = nowMs + peer.gapMs;
            continue;
        }
        if (peer.dueMs > nowMs) continue;

        out->push_back(ProbeTarget{kv.first, port});
        peer.gapMs = peer.gapMs <= 0 ? config_.firstMs
                                     : std::min(peer.gapMs * 2, config_.maxMs);
        peer.dueMs = nowMs + peer.gapMs;
    }

    // 2) 网段首扫：分片，一拍最多 sweepBatch 个
    const int budget = maxCount - static_cast<int>(out->size());
    if (budget > 0 && nowMs >= sweepAtMs_) SweepBatch(nowMs, out, budget);
}

void ProbeSchedule::SweepBatch(long long nowMs, std::vector<ProbeTarget>* out, int budget)
{
    if (sweep_.empty() || port_ <= 0) {
        sweepAtMs_ = nowMs + config_.sweepIntervalMs;
        return;
    }

    const int limit = std::min(budget, config_.sweepBatch);
    int sent = 0;
    while (sent < limit) {
        if (sweepCursor_ >= sweep_.size()) {
            sweepCursor_ = 0;                          // 一轮扫完
            sweepAtMs_   = nowMs + config_.sweepIntervalMs;
            return;
        }
        const std::uint32_t addr = sweep_[sweepCursor_++];
        if (peers_.count(addr) != 0) continue;         // 已建档：走它自己的退避
        out->push_back(ProbeTarget{addr, port_});
        ++sent;
    }

    sweepAtMs_ = nowMs + config_.sweepGapMs;           // 发满了：下一拍隔一会儿
}

void ProbeSchedule::Clear()
{
    peers_.clear();
    sweep_.clear();
    sweepCursor_ = 0;
    sweepAtMs_   = 0;
    interfaces_.clear();
    port_        = 0;
}

}  // namespace lopperelay
