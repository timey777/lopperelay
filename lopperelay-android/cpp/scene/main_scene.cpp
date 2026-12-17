#include "scene/main_scene.h"

#include <android/log.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <functional>
#include <string>

#include "loppe.h"
#include "platform/android_platform.h"  // LoadAndroidAssetText
#include "ui/dialog_drag.h"

namespace app {
namespace {

constexpr const char* kLogTag = "LoppeAppScene";

// 长按阈值与引擎文本选区同一档（450ms）；手指挪出 12dp 就当"在滚列表"，不算长按
constexpr long long kLongPressMs = 450;
constexpr float     kLongPressSlop = 12.0f;

long long NowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

}  // namespace

bool MainScene::setup()
{
    if (!getDocumentRuntime()) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "DocumentRuntime is not ready");
        return false;
    }

    const std::string source = LoadAndroidAssetText(uiAssetPath);
    if (source.empty()) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "asset empty or missing: %s",
                            uiAssetPath.c_str());
        return false;
    }

    try {
        loppe::LoppeParser parser;
        auto ast = parser.parse(source).root();
        if (!ast) {
            __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Parser returned empty AST");
            return false;
        }
        getDocumentRuntime()->notifyASTUpdated(ast);
    } catch (const std::exception& ex) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "DSL parse failed: %s", ex.what());
        return false;
    }

    // 收包线程不碰控件：列表改动一律经 UiDispatcher 回到 UI 线程
    groups_.SetUiPost([](std::function<void()> task) {
        loppe::UiDispatcher::instance().post(std::move(task));
    });

    // 剪贴板实现要在创建服务（InitDefault → ClipboardSync）之前换掉：
    // 安卓只能写、不能读，所以收到的文字能进系统剪贴板，自动同步靠输入框手动发。
    InstallAndroidClipboard();
    groups_.SetOnDevicesChanged([this] {
        loppe::UiDispatcher::instance().post([this] { Refresh(); });
    });
    groups_.SetOnGroupListChanged([this] {
        // 徽标跟组列表走：删组/加组后默认组的指纹会变，只重建设置页会留旧文本
        loppe::UiDispatcher::instance().post([this] { RebuildSettings(); Refresh(); });
    });
    // 共享组收到文件请求 → 回 UI 线程弹确认框
    groups_.SetOnRequest([this](const lopperelay::IncomingRequest& req) {
        loppe::UiDispatcher::instance().post([this, req] { ShowIncoming(req); });
    });

    // 收件根目录：外部私有目录下按组分目录（默认组落在 files/LoppeRelay/共享）
    const std::string baseInbox = filesDir.empty() ? std::string("LoppeRelay") : filesDir + "/LoppeRelay";
    std::string err;
    // 配置写在 filesDir 本身（和 LoppeRelay/ 收件目录并列）：收件目录整块交给系统"文件"，
    // 用户在那儿看到的应该只有收到的文件，不该有 groups.cfg / device.cfg。
    if (!groups_.InitDefault(std::string(), baseInbox, &err, false, filesDir)) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "InitDefault failed: %s", err.c_str());
    }
    deviceName_ = groups_.deviceName();
    // 同步开关初值跟组配置（共享组默认关、自建组默认开）
    if (auto* svc = groups_.defaultService()) syncOn_ = svc->clipboardEnabled();

    return true;
}

void MainScene::onControlsSynced(loppe::ResolvedNode* subtreeRoot)
{
    (void)subtreeRoot;
    // 两个独立弹窗先挂进 #root（控件 id 有了，下面的绑定和刷新才找得到人）
    MountPage("ui/panel_settings.lui", &pageSettingsView_);
    MountPage("ui/panel_incoming.lui", &pageIncomingView_);
    MountPage("ui/panel_share.lui", &pageShareView_);
    // 弹窗顶栏可拖（编辑器同款）；顶栏里的关闭按钮要排除，否则被拖动接管点不动
    loppe::app::EnableDialogDrag(this, "dlg-settings", "set-head");
    loppe::app::BlockDialogDrag(this, "set-close");
    loppe::app::EnableDialogDrag(this, "dlg-incoming", "incoming-head");
    loppe::app::EnableDialogDrag(this, "dlg-share", "share-head");
    loppe::app::BlockDialogDrag(this, "share-close");
    BindActions();
    SetClassById("switch-clip", "switch-on", syncOn_);
    SetClassById("switch-clip", "switch-off", !syncOn_);
    Refresh();
    // 同步点补弹早到的分享：大文件复制耗时，OnSharedFile 可能赶在本次同步之前
    // 执行（那时 share-list 还不存在，弹面板会静默失败），这里兜住
    if (!pendingShares_.empty()) {
        auto paths = std::move(pendingShares_);
        pendingShares_.clear();
        DistributeFiles(paths);
    }
}

// 独立页面 .lui：自带 @style/@layout（编辑器 panel_*.lui 同款做法），根节点
// overlay:true 铺满整窗、默认 .none 隐藏；开合靠 addClass/removeClass("none")。
bool MainScene::MountPage(const char* asset, loppe::ElementView* out)
{
    if (out->valid()) return true;
    const std::string source = LoadAndroidAssetText(asset);
    if (source.empty()) {
        __android_log_print(ANDROID_LOG_WARN, kLogTag, "page asset missing: %s", asset);
        return false;
    }
    try {
        loppe::LoppeParser parser;
        const loppe::AstSnippet snippet = parser.parse(source);
        if (!snippet.hasContent()) {
            __android_log_print(ANDROID_LOG_WARN, kLogTag, "page parsed empty: %s", asset);
            return false;
        }
        // ruleScope=Global：弹窗样式注册为文档全局，二次 spawn 的组胶囊行才能吃到规则
        *out = loppe::ComponentInstantiator::SpawnElementViewUnderId(
            this, "root", snippet, getDocumentRuntime(), -1,
            loppe::ResolvedRuleScope::Global);
    } catch (const std::exception& ex) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "page parse failed %s: %s",
                            asset, ex.what());
        return false;
    }
    if (!out->valid()) {
        __android_log_print(ANDROID_LOG_WARN, kLogTag, "page mount failed: %s", asset);
        return false;
    }
    return true;
}

void MainScene::BindActions()
{
    onClick("#btn-settings", [this](loppe::UIEventSystem::UIEvent&) { ShowSettings(); });
    onClick("#set-close", [this](loppe::UIEventSystem::UIEvent&) { HideSettings(); });
    onClick("#set-group-add", [this](loppe::UIEventSystem::UIEvent&) {
        auto* mgr = getControlManager();
        if (!mgr) return;
        auto nameCtrl = mgr->findControlById("set-group-name");
        auto pwCtrl = mgr->findControlById("set-group-pw");
        if (!nameCtrl || !pwCtrl) return;
        auto* nameInput = dynamic_cast<loppe::Input*>(nameCtrl.get());
        auto* pwInput = dynamic_cast<loppe::Input*>(pwCtrl.get());
        if (!nameInput || !pwInput) return;
        std::string err;
        const std::string base = filesDir.empty() ? std::string("LoppeRelay") : filesDir + "/LoppeRelay";
        if (!groups_.AddGroup(nameInput->getValue(), pwInput->getValue(), base, &err)) {
            // 失败原因必须上屏：只写 logcat 用户会以为按钮没反应
            SetTextById("set-group-err", err.empty() ? "添加失败" : err);
            __android_log_print(ANDROID_LOG_WARN, kLogTag, "AddGroup failed: %s", err.c_str());
        } else {
            SetTextById("set-group-err", "");
            pwInput->setValue("");
            nameInput->setValue("");
        }
        RebuildSettings();
    });

    onClick("#incoming-no", [this](loppe::UIEventSystem::UIEvent&) {
        groups_.AnswerRequest(incoming_.groupId, incoming_.peerId, incoming_.offer.id,
                              false, "对方拒绝了文件");
        HideIncoming();
    });
    onClick("#incoming-yes", [this](loppe::UIEventSystem::UIEvent&) {
        groups_.AnswerRequest(incoming_.groupId, incoming_.peerId, incoming_.offer.id,
                              true, std::string());
        HideIncoming();
    });

    // 管理态开关：平时是"管理"，打开后每行露出"删"、按钮变"完成"
    onClick("#btn-manage", [this](loppe::UIEventSystem::UIEvent&) {
        SetManageMode(!manageMode_);
    });

    // 交出去：共享目录整块给系统"文件"。拷贝/安装/发给别的应用都在那边做，
    // 应用里只留"收进来的东西在哪儿"，不重复造一个文件管理器。
    onClick("#btn-open-dir", [this](loppe::UIEventSystem::UIEvent&) {
        if (auto* svc = groups_.defaultService()) OpenFolderWithSystem(svc->inboxDir());
    });

    // 系统分享弹窗关闭
    onClick("#share-close", [this](loppe::UIEventSystem::UIEvent&) { HideSharePick(); });

    // 剪贴板同步开关：只切默认组的同步（广播 / 接收），写进 groups.cfg；历史与本机复制不受影响
    onClick("#switch-clip", [this](loppe::UIEventSystem::UIEvent&) {
        syncOn_ = !syncOn_;
        groups_.SetDefaultClipboardEnabled(syncOn_);
        SetClassById("switch-clip", "switch-on", syncOn_);
        SetClassById("switch-clip", "switch-off", !syncOn_);
    });

    // 发送输入框里的文字：安卓读不到系统剪贴板，这是手机端唯一的"主动发文字"入口
    onClick("#btn-send-text", [this](loppe::UIEventSystem::UIEvent&) { SendTypedText(); });

    // 麦克风开关：交给 Java 申请权限 + 起 AudioRecord；真实开/关由 Java 回调 micState 更新外观
    onClick("#switch-mic", [this](loppe::UIEventSystem::UIEvent&) {
        RequestMicFromNative(!micOn_);
    });
}

// 输入框 → 共享组所有已认证设备。走 ClipboardSync::SendText：不读系统剪贴板、
// 记一条"本机"历史，对端收到后按剪贴板文本处理（桌面会写进系统剪贴板，可直接粘贴）。
void MainScene::SendTypedText()
{
    loppe::ControlManager* manager = getControlManager();
    if (!manager) return;
    auto control = manager->findControlById("send-text");
    auto* input = dynamic_cast<loppe::Input*>(control.get());
    if (!input) return;

    const std::string text = input->getValue();
    // 只有空白不发（手机上误触空格很常见），但正文原样保留：缩进/换行对代码片段有意义
    if (text.find_first_not_of(" \t\r\n") == std::string::npos) return;

    int sent = 0;
    if (auto* clip = groups_.clipboard()) sent = clip->SendText(text);
    if (sent <= 0) {
        // 发不出去时别清空：用户敲了半天的东西不能就这么没了
        ShowSendHint("没有在线设备，等对方上线后再发");
        return;
    }
    input->setValue("");
    ShowSendHint("已发送到 " + std::to_string(sent) + " 台设备");
    RebuildStream();   // 刚发的那条要立刻出现在历史里（SendText 已经在 history 里记了一条）
}

void MainScene::ShowSendHint(const std::string& text)
{
    SetTextById("send-hint", text);
    SetClassById("send-hint", "none", text.empty());
    sendHintMs_ = text.empty() ? 0 : NowMs() + 4000;
}

void MainScene::Refresh()
{
    loppe::ControlManager* manager = getControlManager();
    if (manager == nullptr) return;
    if (!manager->findControlById("device-rows")) return;

    RebuildRows();
    RebuildStream();
    RebuildFiles();
    if (auto* svc = groups_.defaultService()) {
        if (svc->signedIn()) {
            SetTextById("lb-identity", "身份 " + svc->identity().fingerprint());
        }
    }
}

// 附近设备：只列"已认证"的节点（verifiedPeers），所以发现到 ≠ 立刻能显示——
// 认证是 TCP 握手之后才完成的，那时发现列表早已稳定、不会再回调一次。
// 因此这里也走"签名比对 + 每帧节流调用"，不然列表会永远停在上一次的旧内容。
void MainScene::RebuildRows()
{
    const auto targets = groups_.sendTargets();

    // 选中的目标不在列表里了（设备下线超时/退组）就清掉，免得发给一个不存在的 peerId
    selectedTargets_.erase(
        std::remove_if(selectedTargets_.begin(), selectedTargets_.end(),
                       [&targets](const SelectedTarget& s) {
                           for (const auto& t : targets)
                               if (t.groupId == s.groupId && t.peerId == s.peerId) return false;
                           return true;
                       }),
        selectedTargets_.end());

    const std::string dsl = lopperelay::BuildTargetRowsDsl(
        targets, [this](const lopperelay::SendTarget& t) {
            return IsDeviceSelected(t.groupId, t.peerId);
        });
    if (dsl == lastRowsDsl_ && (dsl.empty() || rowsView_.valid())) return;
    lastRowsDsl_ = dsl;

    rowsView_.remove();
    rowsView_ = loppe::ElementView();

    if (dsl.empty()) return;

    loppe::LoppeParser parser;
    const loppe::AstSnippet snippet = parser.parse(dsl);
    if (!snippet.hasContent()) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag, "device rows DSL parsed to nothing");
        return;
    }
    rowsView_ = loppe::ComponentInstantiator::SpawnElementViewUnderId(
        this, "device-rows", snippet, getDocumentRuntime());

    // 挂载之后绑：点卡片 = 切换选中（可多选）
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const std::string gid = targets[i].groupId;
        const std::string pid = targets[i].peerId;
        onClick("#dev-" + std::to_string(i), [this, gid, pid](loppe::UIEventSystem::UIEvent&) {
            ToggleDeviceSelected(gid, pid);
            RebuildRows();
        });
    }
}

void MainScene::ToggleDeviceSelected(const std::string& groupId, const std::string& peerId)
{
    for (auto it = selectedTargets_.begin(); it != selectedTargets_.end(); ++it) {
        if (it->groupId == groupId && it->peerId == peerId) {
            selectedTargets_.erase(it);
            return;
        }
    }
    selectedTargets_.push_back(SelectedTarget{groupId, peerId});
}

bool MainScene::IsDeviceSelected(const std::string& groupId, const std::string& peerId) const
{
    for (const auto& s : selectedTargets_) {
        if (s.groupId == groupId && s.peerId == peerId) return true;
    }
    return false;
}

// 分享进来的一批文件：有选中就发选中的每台；没选中但只有一台在线就直接发；否则弹选择框
void MainScene::DistributeFiles(const std::vector<std::string>& paths)
{
    if (paths.empty()) return;

    const auto targets = groups_.sendTargets();
    std::vector<SelectedTarget> live;
    for (const auto& sel : selectedTargets_) {
        for (const auto& t : targets) {
            if (t.groupId == sel.groupId && t.peerId == sel.peerId) {
                live.push_back(sel);
                break;
            }
        }
    }
    if (!live.empty()) {
        for (const auto& sel : live) {
            if (auto* svc = groups_.service(sel.groupId))
                for (const auto& p : paths) svc->SendFile(p, sel.peerId, std::string());
        }
        return;
    }

    std::vector<const lopperelay::SendTarget*> online;
    for (const auto& t : targets) {
        if (t.online) online.push_back(&t);
    }
    if (online.size() == 1) {
        if (auto* svc = groups_.service(online.front()->groupId))
            for (const auto& p : paths) svc->SendFile(p, online.front()->peerId, std::string());
        return;
    }

    // 多台且没选：弹选择面板（安卓一次分享一般一个文件，其余排队等下一次）
    ShowSharePick(paths.front());
}

// 传输历史：和桌面右栏同一份内容（BuildUnifiedStreamDsl）——收到的、发出去的
// 文件任务和剪贴板条目按时间混排。安卓不碰系统剪贴板（CreateClipboard 返回
// NullClipboard），但共享组照样把对端发来的文本记进 history；这里把真实条目
// 传进去，用户能在界面上看到并手动"复制"。
// DSL 没变就不重挂：这个函数每 1.5 秒被 onFrame 调一次。
void MainScene::RebuildStream()
{
    std::vector<lopperelay::transport::ClipEntry> entries;
    if (auto* clip = groups_.clipboard()) entries = clip->history().entries();
    const std::vector<lopperelay::transport::TransferJob> jobs = groups_.allJobs();
    std::string topKey;
    const std::string body = lopperelay::BuildUnifiedStreamDsl(
        jobs, entries, lopperelay::StreamFilter::All, &topKey);
    const std::string dsl = body.empty()
        ? std::string("text(class=\"stream-empty\", value=\"还没有传输记录\")") : body;
    // 空历史不让历史区占一半高度（见 main.lui .stream-idle）
    SetClassById("list-clip", "stream-idle", body.empty());
    if (dsl == lastStreamDsl_ && streamView_.valid()) return;
    lastStreamDsl_ = dsl;
    const bool newTop = (topKey != streamTopKey_);
    streamTopKey_ = topKey;

    streamView_.remove();
    streamView_ = loppe::ElementView();

    loppe::LoppeParser parser;
    const loppe::AstSnippet snippet = parser.parse(dsl);
    if (!snippet.hasContent()) return;
    streamView_ = loppe::ComponentInstantiator::SpawnElementViewUnderId(
        this, "list-clip", snippet, getDocumentRuntime());
    if (newTop) {
        streamScrollResetFrames_ = 2;
        ResetStreamScrollTop();
    }

    for (std::size_t i = 0; i < jobs.size(); ++i) {
        if (!jobs[i].active()) continue;
        const std::string groupId = jobs[i].groupId;
        const std::string jobId = jobs[i].id;
        onClick("#job-cancel-" + std::to_string(i),
                [this, groupId, jobId](loppe::UIEventSystem::UIEvent& ev) {
            ev.stopPropagation = true;
            loppe::UiDispatcher::instance().post([this, groupId, jobId] {
                groups_.CancelJob(groupId, jobId);
                RebuildStream();
            });
        });
    }

    // 剪贴板行的按钮跟着块一起销毁重建：挂载之后按 entries() 下标重绑。
    // 安卓的 ClipboardSync 是 NullClipboard，CopyToClipboard 恒 false——
    // "复制"直接走 JNI 写系统剪贴板，这正是"进界面复制"。
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const std::string suffix = std::to_string(i);
        onClick("#clip-copy-" + suffix, [this, i](loppe::UIEventSystem::UIEvent& ev) {
            ev.stopPropagation = true;
            auto* clip = groups_.clipboard();
            if (!clip) return;
            const auto items = clip->history().entries();
            if (i < items.size()) SetClipboardText(items[i].text);
        });
        onClick("#clip-del-" + suffix, [this, i](loppe::UIEventSystem::UIEvent& ev) {
            ev.stopPropagation = true;
            // 拆掉正在派发的行推到派发之后（和文件行删除同一个理由）
            loppe::UiDispatcher::instance().post([this, i] {
                if (auto* clip = groups_.clipboard()) clip->history().Remove(i);
                RebuildStream();
            });
        });
    }
}

void MainScene::ResetStreamScrollTop()
{
    loppe::ControlManager* manager = getControlManager();
    if (manager == nullptr) return;
    auto control = manager->findControlById("list-clip");
    if (!control) return;
    control->setScroll(0.0f, 0.0f);
    control->invalidate();
}


// 共享目录浏览：只列默认共享组的收件目录（自建组的收件是各自的，不在这里露面），
// 从别的设备收下来的东西就落这一层——管理（删）也只管这里，才不会越堆越多。
// 每一行：单击打开；管理模式下行尾露一个"删"；按住 450ms 进管理。
// DSL 没变就不重挂：这个函数会被 onFrame 每秒半调一次。
void MainScene::RebuildFiles()
{
    std::string dir;
    if (auto* svc = groups_.defaultService()) dir = svc->inboxDir();

    const std::string dsl = lopperelay::BuildInboxFilesDsl(dir, &inboxPaths_, true);
    // 目录空时 dsl 也是空串：同样算"没变"，否则每 1.5 秒都白跑一趟 mount
    if (dsl == lastFilesDsl_ && (dsl.empty() || filesView_.valid())) {
        ApplyManageUi();   // 行没变，管理列的显隐还是要跟上
        return;
    }
    lastFilesDsl_ = dsl;

    filesView_.remove();
    filesView_ = loppe::ElementView();

    loppe::LoppeParser parser;
    const loppe::AstSnippet snippet = dsl.empty() ? loppe::AstSnippet() : parser.parse(dsl);
    if (snippet.hasContent()) {
        filesView_ = loppe::ComponentInstantiator::SpawnElementViewUnderId(
            this, "file-rows", snippet, getDocumentRuntime());

        // 绑定要在挂载之后：行跟着块一起销毁重建，早绑的处理器会指向旧的控件
        for (std::size_t i = 0; i < inboxPaths_.size(); ++i) {
            const std::size_t index = i;
            const std::string path = inboxPaths_[i];
            const std::string rowId = "inbox-file-" + std::to_string(i);
            onClick("#" + rowId, [this, index](loppe::UIEventSystem::UIEvent&) {
                OnFileRowClick(index);
            });
            onClick("#inbox-del-" + std::to_string(i),
                    [this, path](loppe::UIEventSystem::UIEvent& ev) {
                // 按钮在行里面：别让这次点击冒泡到行上，否则"删"会顺带把文件打开
                ev.stopPropagation = true;
                // 删完会重挂列表：推到本次派发结束之后，别在派发中途把当前控件拆掉
                loppe::UiDispatcher::instance().post([this, path] { DeleteInboxFile(path); });
            });
            BindMouseDown("#" + rowId,
                          [this, index](loppe::UIEventSystem::UIEvent& ev) {
                StartLongPress(static_cast<int>(index), ev.pointerId);
            });
        }
    }
    ApplyManageUi();
}

// 一行被单击：打开它。长按刚进管理态时抬手也会补一次 Click——那一下不能再打开文件。
void MainScene::OnFileRowClick(std::size_t index)
{
    if (longPressFired_) {
        longPressFired_ = false;
        return;
    }
    OpenInboxFile(index);
}

// 按下即开始计时；判定在 onFrame 里（手还按着、没挪开、够 450ms 才算长按）
void MainScene::StartLongPress(int index, int pointerId)
{
    if (index < 0 || static_cast<std::size_t>(index) >= inboxPaths_.size()) return;
    longPressFired_ = false;   // 新的一次按下：上一轮的长按作废
    pressIndex_ = index;
    pressMs_ = NowMs();
    const auto& slot = pointers().slot(pointerId);
    pressX_ = slot.lastPoint.x.value;
    pressY_ = slot.lastPoint.y.value;
}

void MainScene::onFrame()
{
    const long long now = NowMs();

    if (streamScrollResetFrames_ > 0) {
        --streamScrollResetFrames_;
        ResetStreamScrollTop();
    }

    // 发送结果的提示到时自己消失（不占着地方）：只改显隐，不重挂任何块
    if (sendHintMs_ != 0 && now >= sendHintMs_) {
        sendHintMs_ = 0;
        ShowSendHint(std::string());
    }

    // 目录兜底重扫：落盘的东西不一定伴随传输回调（别的通道拷进 sandbox 也算），
    // 1.5 秒扫一次；DSL 没变时 RebuildFiles 自己会跳过，代价只有一次目录遍历。
    // 手指按着行时不扫——重挂会把正要长按的那一行抽走。
    if (pressIndex_ < 0 && now - lastScanMs_ >= 1500) {
        lastScanMs_ = now;
        RebuildRows();     // 认证完成没有回调，设备列表也要靠这个时钟补上
        RebuildStream();   // 进度在跑的时候没有事件，历史要靠这个时钟往前推
        RebuildFiles();
    }

    if (pressIndex_ < 0) return;
    const auto& slot = pointers().slot(loppe::kPrimaryPointer);
    if (!slot.down) {          // 已经抬手：是短按，交给 Click
        pressIndex_ = -1;
        return;
    }

    const float dx = slot.lastPoint.x.value - pressX_;
    const float dy = slot.lastPoint.y.value - pressY_;
    if (dx * dx + dy * dy > kLongPressSlop * kLongPressSlop) {
        pressIndex_ = -1;      // 手在动 = 在滚列表
        return;
    }
    if (NowMs() - pressMs_ < kLongPressMs) return;

    pressIndex_ = -1;
    longPressFired_ = true;    // 抬手那一下的 Click 不再打开文件
    SetManageMode(true);       // 长按 = 直接进管理（和点右上"管理"等价）
}

// 管理态只控制显隐：标题、右上按钮、每行的"删"。不重挂列表——重挂会把手底下的行抽走。
void MainScene::ApplyManageUi()
{
    SetTextById("file-title", manageMode_ ? "管理共享目录" : "共享目录");
    SetTextById("btn-manage-t", manageMode_ ? "完成" : "管理");
    for (std::size_t i = 0; i < inboxPaths_.size(); ++i) {
        const std::string id = "inbox-del-" + std::to_string(i);
        SetClassById(id.c_str(), "none", !manageMode_);   // .none = display:none，不占位
    }
}

void MainScene::SetManageMode(bool on)
{
    if (manageMode_ == on) return;
    manageMode_ = on;
    ApplyManageUi();
}

// Replace 策略：重复绑定是幂等的，行每次重挂后重绑不会叠加
void MainScene::BindMouseDown(const std::string& selector,
                              loppe::UIEventSystem::EventCallback cb)
{
    loppe::UIEventSystem* events = getUIEventSystem();
    if (events == nullptr) return;
    events->bind(selector, loppe::UIEventSystem::UIEventType::MouseDown, std::move(cb));
}

void MainScene::OpenInboxFile(std::size_t index)
{
    if (index >= inboxPaths_.size()) return;
    OpenFileWithSystem(inboxPaths_[index]);
}

// 手机上没有回收站 API：删了就是删了。删除入口只在"管理"模式下出现（平时行上只有"打开"）。
// 按路径删而不是按行号：重挂之后行号会错位，路径才是身份。
void MainScene::DeleteInboxFile(const std::string& path)
{
    if (path.empty()) return;
    std::error_code ec;
    std::filesystem::remove(lopperelay::util::PathFromUtf8(path), ec);
    if (ec) return;   // 删不掉（被占用等）：原样留在列表里，下一轮重扫还会看到它
    RebuildFiles();   // 行和绑定都按新目录重来
}

void MainScene::RebuildSettings()
{
    std::string rows;
    std::vector<std::string> delIds;   // 与胶囊行顺序一致，供退出按钮绑定
    for (const auto& g : groups_.groups()) {
        if (!rows.empty()) rows += ',';
        const std::string delId = "grp-del-" + std::to_string(delIds.size());
        delIds.push_back(g.id);
        rows += "panel(class=\"set-group-row\") {";
        rows += " text(class=\"set-group-meta\", value=\"";
        rows += g.shared ? "共享 " : "指纹 ";
        rows += g.fingerprint + " · " + std::to_string(g.onlineCount) + " 在线\"),";
        rows += " panel(id=\"" + delId + "\", class=\"set-group-del\") { text(value=\"×\") }";
        rows += " }";
    }
    if (rows.empty()) rows = "text(class=\"set-group-meta\", value=\"还没有组\")";

    loppe::LoppeParser parser;
    const loppe::AstSnippet snippet = parser.parse(rows);
    if (!snippet.hasContent()) return;
    settingsGroupsView_.remove();
    settingsGroupsView_ = loppe::ComponentInstantiator::SpawnElementViewUnderId(
        this, "set-groups", snippet, getDocumentRuntime());

    // 退出按钮在挂载后绑定；RemoveGroup 触发列表变化回调，设置页会自动重画
    for (std::size_t i = 0; i < delIds.size(); ++i) {
        const std::string groupId = delIds[i];
        onClick("#grp-del-" + std::to_string(i),
                [this, groupId](loppe::UIEventSystem::UIEvent&) {
            groups_.RemoveGroup(groupId);
        });
    }
}

void MainScene::ShowSettings()
{
    SetClassById("dlg-settings", "none", false);
    RebuildSettings();
}

void MainScene::HideSettings()
{
    SetClassById("dlg-settings", "none", true);
}

void MainScene::ShowIncoming(const lopperelay::IncomingRequest& req)
{
    incoming_ = req;
    SetTextById("incoming-msg", req.peerName + " 想发给你：" +
                lopperelay::util::PathToUtf8(req.offer.name) + "（" +
                lopperelay::transport::FormatBytes(req.offer.size) + "）");
    SetClassById("dlg-incoming", "none", false);
}

void MainScene::HideIncoming()
{
    SetClassById("dlg-incoming", "none", true);
}

// ── 系统分享接收：别的 App "分享到 LoppeRelay"的文件（已由 Java 落盘到绝对路径）
//    这里弹一个"选择接收方"面板：列出已认证设备，点一台就走 core 的 SendFile 发过去。
//    和桌面 ShowPickTarget 同一套逻辑，只是 UI 在独立 .lui 弹窗里。
void MainScene::OnSharedFile(const std::string& path)
{
    __android_log_print(ANDROID_LOG_INFO, kLogTag, "shared file -> %s", path.c_str());
    // 分享可能早于首次控件同步到达（大文件复制耗时，GL 线程一就绪就派发了）：
    // panel_share 页在 onControlsSynced 里才挂，之前 share-list/dlg-share 都不存在，
    // ShowSharePick 会静默失败 → 攒进 pendingShares_，同步点再补弹
    if (!pageShareView_.valid()) {
        __android_log_print(ANDROID_LOG_WARN, kLogTag,
                            "share pick deferred: controls not synced yet");
        pendingShares_.push_back(path);
        return;
    }
    // 和桌面拖入/粘贴同一套规则：选中设备 → 直接发；只有一台在线 → 直接发；否则弹选择框
    DistributeFiles({path});
}

void MainScene::ShowSharePick(const std::string& path)
{
    sharePath_ = path;
    SetTextById("share-sub", "选择把「" +
                std::filesystem::path(path).filename().string() + "」发给谁");

    const auto targets = groups_.sendTargets();
    std::string rows;
    for (std::size_t i = 0; i < targets.size(); ++i) {
        if (!rows.empty()) rows += ',';
        const bool offline = !targets[i].online;
        rows += "panel(id=\"share-target-" + std::to_string(i) +
                "\", class=\"share-target\") {"
                " panel(class=\"share-dot" + std::string(offline ? " share-dot-off" : "") + "\") {},"
                " panel {"
                "   text(class=\"share-t\", value=\"" +
                    lopperelay::EscapeDsl(targets[i].peerName.empty() ? targets[i].peerId
                                                                       : targets[i].peerName) + "\"),"
                "   text(class=\"share-meta\", value=\"" +
                    lopperelay::EscapeDsl(targets[i].groupName +
                                          (targets[i].ip.empty() ? std::string() : " · " + targets[i].ip)) +
                                          "\")"
                " }"
                " }";
    }
    if (rows.empty()) {
        rows = "text(class=\"share-meta\", value=\"当前没有已认证的设备，等对方上线后再分享\")";
    }

    loppe::LoppeParser parser;
    const loppe::AstSnippet snippet = parser.parse(rows);
    if (snippet.hasContent()) {
        // 每次显示都从头挂：上一次的行不清掉会一直叠加
        for (auto& v : sharePickViews_) v.remove();
        sharePickViews_.clear();
        sharePickViews_ = loppe::ComponentInstantiator::SpawnElementViewsUnderId(
            this, "share-list", snippet, getDocumentRuntime());
    }
    // 绑定在挂载之后：行随块销毁重建，早绑的处理器会指向旧控件
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const std::string groupId = targets[i].groupId;
        const std::string peerId = targets[i].peerId;
        const std::string peerName = targets[i].peerName;
        onClick("#share-target-" + std::to_string(i),
                [this, groupId, peerId, peerName](loppe::UIEventSystem::UIEvent&) {
            if (auto* svc = groups_.service(groupId)) {
                svc->SendFile(sharePath_, peerId, peerName);
            }
            HideSharePick();
        });
    }
    SetClassById("dlg-share", "none", false);
}

void MainScene::HideSharePick()
{
    SetClassById("dlg-share", "none", true);
}

void MainScene::SetTextById(const char* id, const std::string& value)
{
    loppe::ControlManager* manager = getControlManager();
    if (!manager) return;
    auto control = manager->findControlById(id);
    if (!control) return;
    if (auto* text = dynamic_cast<loppe::Text*>(control.get())) {
        text->setText(value);
    } else if (auto* input = dynamic_cast<loppe::Input*>(control.get())) {
        input->setValue(value);
    }
}

void MainScene::SetClassById(const char* id, const char* cls, bool on)
{
    loppe::ControlManager* manager = getControlManager();
    if (!manager) return;
    auto control = manager->findControlById(id);
    if (!control) return;
    if (on) control->addClass(cls, true);
    else    control->removeClass(cls, true);
    if (auto* sched = scheduler()) sched->requestRepaint();
}

bool MainScene::StartMic()
{
    if (micOn_) return true;
    auto* svc = groups_.defaultService();
    if (!svc) return false;
    micOn_ = svc->mic().BeginStream();
    return micOn_;
}

void MainScene::PushMicFrame(const std::int16_t* pcm, std::size_t samples)
{
    if (!micOn_ || !pcm) return;
    auto* svc = groups_.defaultService();
    if (!svc) return;
    svc->mic().PushFrame(reinterpret_cast<const char*>(pcm), samples * sizeof(std::int16_t));
}

void MainScene::StopMic()
{
    if (!micOn_) return;
    if (auto* svc = groups_.defaultService()) svc->mic().EndStream();
    micOn_ = false;
}

void MainScene::SetMicUi(bool on)
{
    SetClassById("switch-mic", "switch-on", on);
    SetClassById("switch-mic", "switch-off", !on);
}

}  // namespace app
