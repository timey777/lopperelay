#pragma once
// 剪贴板同步：本机复制 → 广播给所有已认证设备；对端发来 → 写回本机剪贴板。
//
// 用轮询而不是钩子：Windows 的 WM_CLIPBOARDUPDATE 需要窗口句柄和消息循环，
// 而引擎的消息循环在别的层（而且无边框窗口还有自己的子类化）。
// `GetClipboardSequenceNumber` 是个不需要窗口的版本号，每 400 ms 看一眼它变没变，
// 比"每 400 ms 读一遍全文"便宜得多，也比钩子简单得多。
//
// 防回环：对端同步来的内容我们会写进本机剪贴板，这会让版本号再变一次。
// 记住"这次变化是我自己写进去的"（序号 + 内容双条件），下一次轮询就跳过它，
// 否则两台设备会来回弹同一条内容。
//
// 历史留在内存里（最多 40 条），进程退出即丢——它只是"看一眼刚才复制了什么"，
// 不是剪贴板管理器。

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "transport/clipboard.h"
#include "transport/transfer_service.h"

namespace lopperelay {
namespace transport {

struct ClipEntry {
    ClipKind    kind = ClipKind::Text;
    std::string text;
    std::string fromName;    // "本机" 或设备名
    bool        local = true;
    long long   timeSec = 0;
    long long   timeMs = 0;
};

class ClipboardHistory {
public:
    explicit ClipboardHistory(std::size_t limit = 40);

    // 相同内容不重复插入（只提到最前、更新时间）
    void Add(const ClipEntry& entry);

    std::vector<ClipEntry> entries() const;
    // 按 entries() 的顺序删一条（新的在前）。越界就是空操作。
    void Remove(std::size_t index);
    void Clear();

    using Listener = std::function<void()>;
    void AddListener(Listener listener);

private:
    void Notify();

    mutable std::mutex     mu_;
    std::deque<ClipEntry>  items_;
    std::size_t            limit_;
    std::vector<Listener>  listeners_;
};

class ClipboardSync {
public:
    // transfers 的生命周期必须比本对象长
    ClipboardSync(TransferService* transfers, std::unique_ptr<IClipboard> clipboard);
    ~ClipboardSync();

    ClipboardSync(const ClipboardSync&) = delete;
    ClipboardSync& operator=(const ClipboardSync&) = delete;

    void Start();
    void Stop();

    bool available() const;
    ClipboardHistory& history() { return history_; }
    const ClipboardHistory& history() const { return history_; }

    // 界面上的同步开关
    void SetEnabled(bool enabled);
    bool enabled() const { return enabled_; }

    // 对端发来的内容（TransferService 的工作线程上调用）
    void ApplyRemote(const ClipMessage& clip, const std::string& fromName);

    // 手动把当前剪贴板推一次（界面上"立即同步"之类以后用得到）
    bool PushNow();

    // 手动发一段文字：不碰系统剪贴板，只广播给所有已认证设备并记进本机历史。
    // 给"没有剪贴板读取权限"的平台用（安卓：Android 10 起后台读不到剪贴板），
    // 也适合"只想把这句话发过去"的场合。返回发出去了几条（0 = 没有在线设备）。
    int SendText(const std::string& text);

    // 把一条历史内容写回系统剪贴板（界面"复制"按钮）。
    // 会记下抑制标记，避免 400ms 轮询把它当成本机新复制再广播一遍。
    bool CopyToClipboard(const std::string& text);

private:
    void Loop();
    void PollLocal();

    TransferService*             transfers_ = nullptr;
    std::unique_ptr<IClipboard>  clipboard_;
    ClipboardHistory             history_;

    std::atomic<bool> running_{false};
    std::atomic<bool> enabled_{true};
    bool              primed_ = false;   // 首帧历史已记过（只记不广播）
    std::thread       worker_;

    // UI 线程的"复制"和 worker 线程的轮询都会动下面四个字段
    mutable std::mutex stateMu_;
    std::uint64_t lastSeq_ = 0;      // 上次看到的系统版本号
    std::uint64_t suppressSeq_ = 0;  // 我们自己写进去造成的那次变化
    std::string   lastApplied_;      // 我们自己写进去的内容
    std::string   lastSeen_;         // 上次处理过的本机内容
};

// 以 http(s):// 开头的当链接，其余当文本（界面上的"链"和"文"就是它）
ClipKind ClassifyText(const std::string& text);

}  // namespace transport
}  // namespace lopperelay
