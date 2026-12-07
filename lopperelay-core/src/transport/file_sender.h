#pragma once
// 发送端：把一个文件推给对端，边发边报进度。
//
// 它是**阻塞**的：一次调用把整个文件发完。调用它的线程就是这条会话的写线程，
// 所以"多线程发送"不需要在这里开线程——有几台设备在线，就有几条写线程在跑。
//
// 为什么不再细分状态机：文件传输的失败点只有几个（打不开、读不出、对端没了），
// 全是"就地返回错误"，硬拆成状态机只会让调用方多写一堆 switch。

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

#include "link/peer_session.h"
#include "transport/wire.h"

namespace lopperelay {
namespace transport {

struct SendResult {
    bool          ok = false;
    bool          canceled = false;
    std::string   error;
    std::uint64_t sent = 0;
};

// 已发字节 / 总字节。每 64 KiB 回调一次，节流交给调用方。
using SendProgress = std::function<void(std::uint64_t done, std::uint64_t total)>;

// 等对端的回执。ok=false 时 reason 带具体原因（超时 / 对端拒收 / 对端中止），
// 让发送方能原样显示，而不是所有人都看到同一句"没有确认"。
struct AckResult {
    bool        ok = false;
    std::string reason;
};

using AckWaiter = std::function<AckResult(const std::string& jobId, int timeoutMs)>;

// 发送前的"能不能发"询问。空回调 = 免确认（自建组），直接发。
// 返回 ok=false 时该文件不发送，reason 原样显示（如"对方拒绝了文件"）。
using PermitWaiter = std::function<AckResult(const std::string& jobId, int timeoutMs)>;

// name 非空时作为对端的落盘相对路径（"文件夹/子目录/文件"，传文件夹时用）；
// 空 = 用 path 的文件名。
SendResult SendFile(link::IPeerSession& session,
                    const std::string& jobId,
                    const std::string& path,
                    const std::string& name,
                    const std::atomic<bool>& cancel,
                    const SendProgress& progress,
                    const AckWaiter& waitAck,
                    const PermitWaiter& waitPermit = PermitWaiter());

}  // namespace transport
}  // namespace lopperelay
