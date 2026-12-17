#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "loppe.h"
#include "lopperelay_core.h"

namespace app {

// 安卓主场景：和桌面端同一套结构（界面来自 assets、设备行由 lopperelay-core 生成）。
//
// 差别：
//   · 界面从 APK assets 读，不是磁盘
//   · 设备名随机生成（不再叫"我的手机"）
//   · 同样支持多组：默认共享组 + 自建组；共享组收文件要确认
class MainScene : public loppe::Scene {
public:
    using Scene::Scene;

    std::string uiAssetPath = "ui/main.lui";
    // 应用外部私有目录（由 Java 层传入，GetFilesDir()）
    std::string filesDir;

    bool setup() override;
    void onControlsSynced(loppe::ResolvedNode* subtreeRoot) override;

    // 系统分享接收：别的 App 分享进来的文件（已由 Java 落盘到绝对路径），
    // 由 AndroidRuntime 在场景就绪后回 UI 线程调用，弹"选择接收方"面板。
    void OnSharedFile(const std::string& path);

    // 宿主每帧调一次（AndroidRuntime::step）：长按判定要一个"没有事件也会走"的时钟，
    // 收件目录的兜底重扫也搭在这上面（1.5 秒节流）。
    void onFrame();

    // 麦克风：Java 采集线程经 JNI → AndroidRuntime → 这里 → 默认组的 MicBridge。
    bool StartMic();
    void PushMicFrame(const std::int16_t* pcm, std::size_t samples);
    void StopMic();
    void SetMicUi(bool on);
    bool micOn() const { return micOn_; }

private:
    void Refresh();
    void RebuildRows();
    void RebuildStream();   // 接收历史：和桌面右栏同一份 BuildUnifiedStreamDsl
    void ResetStreamScrollTop();
    void RebuildFiles();
    void OpenInboxFile(std::size_t index);
    void DeleteInboxFile(const std::string& path);
    // 目录管理："管理"按钮 / 长按都只是切这个开关，行尾的"删"跟着显隐
    void OnFileRowClick(std::size_t index);
    void StartLongPress(int index, int pointerId);
    void SetManageMode(bool on);
    void ApplyManageUi();
    // 行的 MouseDown：按住计时从这里开始（引擎的 Click 只认左键，按下用 MouseDown 接）
    void BindMouseDown(const std::string& selector, loppe::UIEventSystem::EventCallback cb);
    void RebuildSettings();
    // 独立弹窗 .lui（assets/ui/panel_*.lui）：解析后挂进 #root；视图有效 = 已挂过
    bool MountPage(const char* asset, loppe::ElementView* out);
    void ShowSettings();
    void HideSettings();
    void ShowIncoming(const lopperelay::IncomingRequest& req);
    void HideIncoming();
    void ShowSharePick(const std::string& path);
    void HideSharePick();
    // 输入框里的文字广播给共享组的在线设备；发完清空输入并提示结果
    void SendTypedText();
    void ShowSendHint(const std::string& text);
    void BindActions();
    void SetTextById(const char* id, const std::string& value);
    void SetClassById(const char* id, const char* cls, bool on);

    // 设备卡多选：点卡片切换；分享进来的文件发给选中的这几台
    struct SelectedTarget { std::string groupId; std::string peerId; };
    void ToggleDeviceSelected(const std::string& groupId, const std::string& peerId);
    bool IsDeviceSelected(const std::string& groupId, const std::string& peerId) const;
    // 有选中 → 发选中的每台；没选中但只有一台在线 → 直接发；否则弹"选择接收方"
    void DistributeFiles(const std::vector<std::string>& paths);

    lopperelay::LoppeRelayGroups groups_;
    loppe::ElementView rowsView_;
    loppe::ElementView streamView_;
    loppe::ElementView filesView_;
    // 与 file-rows 行序一致的完整路径：行 id 只有行号，点击时按号取路径
    std::vector<std::string> inboxPaths_;
    // 长按判定：正按着的行号 + 按下时刻/位置（挪出容差就当在滚动列表）
    int       pressIndex_ = -1;
    long long pressMs_ = 0;
    float     pressX_ = 0.0f;
    float     pressY_ = 0.0f;
    bool      longPressFired_ = false;   // 长按已进管理：紧跟的 Click 不算"打开"
    bool      manageMode_ = false;       // 管理态：行尾露出"删"
    bool      syncOn_ = true;            // 传输历史头上的剪贴板同步开关（初值取组配置）
    bool      micOn_ = false;            // 麦克风推流开关（默认关，省电）
    std::vector<SelectedTarget> selectedTargets_;   // 设备卡多选
    std::string lastRowsDsl_;            // 同上：设备列表没变就不重挂
    std::string lastStreamDsl_;          // 同上：历史流没变就不重挂
    std::string streamTopKey_;
    int         streamScrollResetFrames_ = 0;
    std::string lastFilesDsl_;           // 上一次的列表签名：没变就不重挂
    long long lastScanMs_ = 0;           // 目录兜底重扫的时间点（onFrame 里节流）
    long long sendHintMs_ = 0;           // 发送结果的提示显示到什么时候（0 = 没提示）
    loppe::ElementView settingsGroupsView_;
    loppe::ElementView pageSettingsView_;   // 设置页（独立 .lui）
    loppe::ElementView pageIncomingView_;   // 收件确认页（独立 .lui）
    loppe::ElementView pageShareView_;      // 系统分享"选择接收方"页（独立 .lui）
    std::vector<loppe::ElementView> sharePickViews_;  // 接收方行（每次重挂先清）
    std::string            sharePath_;      // 当前待发的分享文件绝对路径
    // 系统分享早于首次控件同步（onControlsSynced）到达时先攒在这：
    // panel_share 页那时还没挂，share-list/dlg-share 节点不存在，弹了也静默失败。
    std::vector<std::string> pendingShares_;
    int                  listenerToken_ = 0;

    lopperelay::IncomingRequest incoming_;
    std::string            deviceName_;
};

}  // namespace app
