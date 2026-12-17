#pragma once
// 传输任务：一件"正在发/正在收的文件"，以及它的状态和进度。
//
// 这一层是纯数据，没有任何线程和 IO，界面可以直接读它来画进度条。
// 状态变化由 TransferService 负责，任务自己不知道有谁在看。

#include <cstdint>
#include <string>

namespace lopperelay {
namespace transport {

enum class TransferState {
    Queued,    // 排队中：等对端上线，或者等前面的文件发完
    Sending,   // 正在传
    Verifying, // 收完了，正在核对 SHA-256
    Done,      // 完成
    Failed,    // 失败（原因在 error 里）
    Canceled,  // 被本机取消
};

enum class TransferDir {
    Outgoing,  // 我发出去
    Incoming,  // 别人发给我
};

struct TransferJob {
    std::string   id;
    std::string   peerId;
    std::string   peerName;
    std::string   groupId;      // 属于哪个组（界面按组归类任务；单组时为空）
    std::string   groupName;
    std::string   fileName;
    std::string   path;      // 源文件（发出）/ 最终落盘位置（收到）
    std::uint64_t size = 0;
    std::uint64_t done = 0;
    TransferState state = TransferState::Queued;
    TransferDir   dir = TransferDir::Outgoing;
    std::string   error;
    long long     createdMs  = 0;
    long long     startedMs  = 0;
    long long     finishedMs = 0;

    bool finished() const
    {
        return state == TransferState::Done || state == TransferState::Failed ||
               state == TransferState::Canceled;
    }

    bool active() const
    {
        return state == TransferState::Queued || state == TransferState::Sending ||
               state == TransferState::Verifying;
    }

    // 0–100。0 字节的文件算 100（发完就是发完，别显示 0% 卡住）
    int percent() const
    {
        if (size == 0) return state == TransferState::Done ? 100 : 0;
        const std::uint64_t p = done * 100 / size;
        return static_cast<int>(p > 100 ? 100 : p);
    }

    // 字节/秒；还没开始或已经停了返回 0
    double bytesPerSecond() const
    {
        if (startedMs <= 0 || done == 0) return 0.0;
        const long long end = (finishedMs > 0) ? finishedMs : nowMs();
        const long long span = end - startedMs;
        if (span < 50) return 0.0;
        return static_cast<double>(done) * 1000.0 / static_cast<double>(span);
    }

    // 剩余时间（毫秒）；算不出来返回 -1
    long long etaMs() const
    {
        const double speed = bytesPerSecond();
        if (speed <= 0.0 || done >= size) return -1;
        return static_cast<long long>((size - done) * 1000.0 / speed);
    }

    static long long nowMs();
    static long long wallMs();
};

// "2.4 MB" 这种人类能读的大小
std::string FormatBytes(std::uint64_t bytes);

// "12.3 MB/s"
std::string FormatSpeed(double bytesPerSecond);

// "还剩 8 秒" / "还剩 1 分 20 秒"
std::string FormatEta(long long etaMs);

// 文件名的三个字母标签：report.pdf → PDF，没扩展名就给前两个字符的大写
std::string ExtensionLabel(const std::string& fileName);

}  // namespace transport
}  // namespace lopperelay
