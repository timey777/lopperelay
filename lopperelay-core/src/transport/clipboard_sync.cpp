#include "transport/clipboard_sync.h"

#include <algorithm>
#include <chrono>
#include <ctime>

namespace lopperelay {
namespace transport {

namespace {

// 文件管理器复制文件时会顺带给一份"文本视图"：
//   Nautilus：x-special/nautilus-clipboard\ncopy\nfile:///...
//   老 GNOME：x-special/gnome-copied-files\ncopy\nfile:///...
//   有的只给纯 file:// 列表
// 这些都不是用户在"复制文字"，识别出来直接跳过（文件本身由 ReadFiles 那条路处理）。
void StampNow(ClipEntry* entry)
{
    using namespace std::chrono;
    const long long ms =
        duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    entry->timeMs = ms;
    entry->timeSec = ms / 1000;
}

bool IsFileClipboardText(const std::string& text)
{
    if (text.rfind("x-special/nautilus-clipboard", 0) == 0) return true;
    if (text.rfind("x-special/gnome-copied-files", 0) == 0) return true;

    bool any = false;
    std::size_t i = 0;
    while (i < text.size()) {
        const std::size_t end = text.find('\n', i);
        std::string line = text.substr(i, end == std::string::npos ? std::string::npos : end - i);
        i = (end == std::string::npos) ? text.size() : end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line.rfind("file://", 0) != 0) return false;
        any = true;
    }
    return any;
}

}  // namespace

ClipKind ClassifyText(const std::string& text)
{
    if (text.compare(0, 8, "https://") == 0) return ClipKind::Link;
    if (text.compare(0, 7, "http://") == 0) return ClipKind::Link;
    return ClipKind::Text;
}

// ───────────────────────────── ClipboardHistory ─────────────────────────────

ClipboardHistory::ClipboardHistory(std::size_t limit)
    : limit_(limit < 1 ? 1 : limit)
{
}

void ClipboardHistory::Add(const ClipEntry& entry)
{
    if (entry.text.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto same = std::find_if(items_.begin(), items_.end(),
                                 [&entry](const ClipEntry& item) { return item.text == entry.text; });
        if (same != items_.end()) items_.erase(same);

        items_.push_front(entry);
        while (items_.size() > limit_) items_.pop_back();
    }
    Notify();
}

std::vector<ClipEntry> ClipboardHistory::entries() const
{
    std::lock_guard<std::mutex> lock(mu_);
    return std::vector<ClipEntry>(items_.begin(), items_.end());
}

void ClipboardHistory::Remove(std::size_t index)
{
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (index >= items_.size()) return;
        items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(index));
    }
    Notify();
}

void ClipboardHistory::Clear()
{
    {
        std::lock_guard<std::mutex> lock(mu_);
        items_.clear();
    }
    Notify();
}

void ClipboardHistory::AddListener(Listener listener)
{
    if (!listener) return;
    std::lock_guard<std::mutex> lock(mu_);
    listeners_.push_back(std::move(listener));
}

void ClipboardHistory::Notify()
{
    std::vector<Listener> listeners;
    {
        std::lock_guard<std::mutex> lock(mu_);
        listeners = listeners_;
    }
    for (auto& listener : listeners) listener();  // 锁外调：监听者可能反过来读 entries()
}

// ───────────────────────────── ClipboardSync ─────────────────────────────

ClipboardSync::ClipboardSync(TransferService* transfers, std::unique_ptr<IClipboard> clipboard)
    : transfers_(transfers)
    , clipboard_(std::move(clipboard))
{
    // 刻意不在这里预置 lastSeq_：第一次轮询要读到「启动前就在剪贴板里的内容」并记进历史，
    // 否则界面一打开是空的。首帧只记历史、不广播（见 PollLocal 的 primed_）。
}

ClipboardSync::~ClipboardSync()
{
    Stop();
}

bool ClipboardSync::available() const
{
    return clipboard_ != nullptr && clipboard_->Available();
}

void ClipboardSync::SetEnabled(bool enabled)
{
    enabled_ = enabled;
}

void ClipboardSync::Start()
{
    if (running_.exchange(true)) return;
    if (!available()) {
        running_ = false;
        return;
    }
    worker_ = std::thread([this] { Loop(); });
}

void ClipboardSync::Stop()
{
    if (!running_.exchange(false)) {
        if (worker_.joinable()) worker_.join();
        return;
    }
    if (worker_.joinable()) worker_.join();
}

void ClipboardSync::Loop()
{
    while (running_) {
        // 历史照记：停掉同步只是不往外发，本机复制过什么仍要能在界面里看到 / 再复制
        PollLocal();
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
    }
}

void ClipboardSync::PollLocal()
{
    if (!available()) return;

    const std::uint64_t seq = clipboard_->Sequence();
    if (seq == 0) return;
    {
        std::lock_guard<std::mutex> lock(stateMu_);
        if (seq == lastSeq_) return;
        lastSeq_ = seq;
    }

    std::string text;
    const bool readOk = clipboard_->ReadText(&text);
    if (!readOk || text.empty()) return;

    // 文件管理器复制文件时，会同时给一份"文本视图"（Nautilus 的私有格式，或纯 URI 列表）。
    // 那不是用户复制的文字，不进历史、也不同步给对端（文件要走 Ctrl+V / 拖放的 ReadFiles）。
    if (IsFileClipboardText(text)) return;

    bool skip = false;
    {
        std::lock_guard<std::mutex> lock(stateMu_);
        // 自己写回去的（对端同步来的 / 界面点的"复制"）：跳过，
        // 否则同一条会再广播一遍，两台设备来回弹。
        if (seq == suppressSeq_ && text == lastApplied_) skip = true;
        else if (text == lastSeen_) skip = true;
        else lastSeen_ = text;
    }
    if (skip) return;

    ClipEntry entry;
    entry.kind = ClassifyText(text);
    entry.text = text;
    entry.fromName = "本机";
    entry.local = true;
    StampNow(&entry);
    history_.Add(entry);

    // 首帧读到的是「启动前就在剪贴板里的内容」：记历史，但不替用户广播给对端
    if (!primed_) {
        primed_ = true;
        return;
    }
    // 只记本机历史；同步关掉（自建组）时到此为止，不外发
    if (enabled_ && transfers_ != nullptr) {
        ClipMessage message;
        message.kind = entry.kind;
        message.text = entry.text;
        transfers_->BroadcastClip(message);
    }
}

bool ClipboardSync::PushNow()
{
    if (!available()) return false;
    std::string text;
    if (!clipboard_->ReadText(&text) || text.empty()) return false;

    ClipMessage message;
    message.kind = ClassifyText(text);
    message.text = text;
    return transfers_ != nullptr && transfers_->BroadcastClip(message) > 0;
}

// 与 PushNow 的区别：不读系统剪贴板（安卓根本没有可用实现），文本由界面给。
// 历史照样记一条"本机"，否则发出去的东西在传输历史里看不见，用户会以为没发。
int ClipboardSync::SendText(const std::string& text)
{
    if (text.empty()) return 0;

    ClipMessage message;
    message.kind = ClassifyText(text);
    message.text = text;
    message.manual = true;   // 接收端据此在"同步关着"时也收下

    ClipEntry entry;
    entry.kind = message.kind;
    entry.text = text;
    entry.fromName = "本机";
    entry.local = true;
    StampNow(&entry);
    history_.Add(entry);

    if (transfers_ == nullptr) return 0;
    return transfers_->BroadcastClip(message);
}

bool ClipboardSync::CopyToClipboard(const std::string& text)
{
    if (text.empty() || !available()) return false;
    if (!clipboard_->WriteText(text)) return false;
    {
        std::lock_guard<std::mutex> lock(stateMu_);
        lastApplied_ = text;
        suppressSeq_ = clipboard_->Sequence();
        lastSeq_ = suppressSeq_;
        lastSeen_ = text;
    }
    return true;
}

void ClipboardSync::ApplyRemote(const ClipMessage& clip, const std::string& fromName)
{
    if (clip.text.empty()) return;
    // 同步开关只拦"自动同步"的剪贴板：手动发的（输入框）照收 ——
    // 用户点了发送，静默丢掉只会让人以为功能坏了。
    if (!enabled_ && !clip.manual) return;

    // 先写系统剪贴板，再记"这次是我写的"。
    // 这里判的是"能不能写"，不是 available()（那个管"能不能读/要不要轮询"）：
    // 安卓只有写的能力，available() 恒 false，但收到的文字照样该进系统剪贴板。
    if (clipboard_ && clipboard_->WriteText(clip.text)) {
        std::lock_guard<std::mutex> lock(stateMu_);
        lastApplied_ = clip.text;
        suppressSeq_ = clipboard_->Sequence();
        lastSeq_ = suppressSeq_;
        lastSeen_ = clip.text;
    }

    ClipEntry entry;
    entry.kind = clip.kind;
    entry.text = clip.text;
    entry.fromName = fromName;
    entry.local = false;
    StampNow(&entry);
    history_.Add(entry);
}

}  // namespace transport
}  // namespace lopperelay
