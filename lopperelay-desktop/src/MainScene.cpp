#include "MainScene.h"
#include "ui/dialog_drag.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <shellapi.h>
#endif

#include "loppe.h"
#include "transport/clipboard.h"   // Ctrl+V 读剪贴板里的文件列表

namespace loppe {
namespace {

constexpr int kMaxUpLevels = 4;

// 单调毫秒：节流、按钮"搜索中…"的复原计时都用它（不跟系统时间跳变）
long long NowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool ReadUiFile(const std::string& rel, std::string* out, std::string* outPath)
{
    const std::string path = FileSystem::getPath(rel);
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    if (ss.str().empty()) return false;
    *out = ss.str();
    if (outPath) *outPath = path;
    return true;
}

std::vector<std::string> ProjectDirCandidates(const std::string& exeName)
{
    std::vector<std::string> names;
    if (exeName.empty()) return names;
    names.push_back(exeName);
    std::string swapped = exeName;
    bool changed = false;
    for (char& c : swapped) {
        if (c == '_') { c = '-'; changed = true; }
        else if (c == '-') { c = '_'; changed = true; }
    }
    if (changed) names.push_back(swapped);
    return names;
}

bool ReadUiFromSiblingProject(const std::string& up, std::string* out, std::string* outPath,
                              std::string* outRel)
{
    std::error_code ec;
    std::vector<std::string> dirs;
    // 工具链的 directory_iterator 对「混合分隔符 + ..」的路径会在首次递增时报
    // ERROR_PATH_NOT_FOUND（构造却成功，循环体里的 ec 检查永远兜不住），先折叠成干净路径
    const std::string scanDir =
        std::filesystem::path(FileSystem::getPath(up)).lexically_normal().string();
    for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(scanDir), ec)) {
        if (ec) return false;
        if (!entry.is_directory(ec) || ec) continue;
        const std::string name = entry.path().filename().string();
        if (name.empty() || name[0] == '.' || name == "build" || name == "thirdparty") continue;
        std::error_code ec2;
        if (!std::filesystem::is_regular_file(entry.path() / "ui" / "main.lui", ec2) || ec2) continue;
        dirs.push_back(name);
    }
    std::sort(dirs.begin(), dirs.end());
    for (const std::string& name : dirs) {
        const std::string rel = up + name + "/ui/main.lui";
        if (ReadUiFile(rel, out, outPath)) {
            if (outRel) *outRel = rel;
            return true;
        }
    }
    return false;
}

bool ReadUiSource(const std::string& exeName, std::string* out, std::string* outPath,
                  std::string* outRel)
{
    if (ReadUiFile("ui/main.lui", out, outPath)) {
        if (outRel) *outRel = "ui/main.lui";
        return true;
    }
    std::string up;
    for (int i = 1; i <= kMaxUpLevels; ++i) {
        up += "../";
        const std::string direct = up + "ui/main.lui";
        if (ReadUiFile(direct, out, outPath)) {
            if (outRel) *outRel = direct;
            return true;
        }
        for (const std::string& dir : ProjectDirCandidates(exeName)) {
            const std::string byName = up + dir + "/ui/main.lui";
            if (ReadUiFile(byName, out, outPath)) {
                if (outRel) *outRel = byName;
                return true;
            }
        }
        if (ReadUiFromSiblingProject(up, out, outPath, outRel)) return true;
    }
    return false;
}

std::string DefaultInboxDir()
{
#if defined(_WIN32)
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    std::error_code ec;
    if (home != nullptr && *home != '\0') {
        const std::filesystem::path base(home);
        const std::filesystem::path downloads = base / "Downloads";
        if (std::filesystem::is_directory(downloads, ec)) return (downloads / "LoppeRelay").string();
        return (base / "LoppeRelay").string();
    }
    return (std::filesystem::current_path(ec) / "LoppeRelay").string();
}

#if defined(_WIN32)
std::string Utf8FromWide(const wchar_t* wide)
{
    const int len = ::WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return std::string();
    std::string out(static_cast<std::size_t>(len - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide, -1, &out[0], len, nullptr, nullptr);
    return out;
}
#endif

// 配置（device.cfg / groups.cfg）放 exe 旁边：整个目录拷走，身份和组跟着走。
std::string ExeDir()
{
#if defined(_WIN32)
    wchar_t buf[MAX_PATH] = {};
    const DWORD len = ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return std::string();
    return Utf8FromWide(std::filesystem::path(std::wstring(buf, len)).parent_path().c_str());
#else
    return std::string();   // 只有 Windows 才有"exe 旁边"这个概念
#endif
}

// 只读的安装目录（Program Files）写不进去：探一下能否落文件，不能就退回收件根。
// 不探测的话每次启动都存不下身份和组，设备身份会次次都变、组也会丢。
std::string ConfigDir(const std::string& fallback)
{
    const std::string dir = ExeDir();
    if (dir.empty()) return fallback;
    std::error_code ec;
    std::filesystem::create_directories(lopperelay::util::PathFromUtf8(dir), ec);
    const std::filesystem::path probe =
        lopperelay::util::PathFromUtf8(dir) / ".lopperelay-write-probe";
    {
        std::ofstream f(probe, std::ios::binary | std::ios::trunc);
        if (!f) return fallback;
    }
    std::filesystem::remove(probe, ec);
    return dir;
}

void OpenInFileManager(const std::string& path)
{
#if defined(_WIN32)
    const int need = ::MultiByteToWideChar(CP_UTF8, 0, path.data(),
                                           static_cast<int>(path.size()), nullptr, 0);
    if (need <= 0) return;
    std::wstring wide(static_cast<std::size_t>(need), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, path.data(), static_cast<int>(path.size()), &wide[0], need);
    ::ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__linux__)
    const std::string command = "xdg-open \"" + path + "\" >/dev/null 2>&1 &";
    (void)std::system(command.c_str());
#else
    (void)path;
#endif
}

// 「打开文件所在位置」：Windows 让资源管理器打开父目录并**选中**这个文件；
// Linux 没有统一的"选中"语义，退化成打开父目录（差一点点，但不至于什么都不发生）。
void RevealInExplorer(const std::string& path)
{
    if (path.empty()) return;
    LOPPE_INFO("[ui] 打开文件所在位置：" << path);
#if defined(_WIN32)
    std::filesystem::path native = lopperelay::util::PathFromUtf8(path);
    // 分隔符必须统一成反斜杠：路径是"命令行根目录（正斜杠）+ 拼出来的子路径（反斜杠）"，
    // 混合写法 explorer 的 /select 认不出来，会当成无效参数直接退回「桌面」（实测）。
    native.make_preferred();
    const std::wstring wide = native.wstring();
    std::wstring args = L"/select,\"";
    args += wide;
    args += L"\"";
    ::ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
#else
    OpenInFileManager(
        lopperelay::util::PathToUtf8(lopperelay::util::PathFromUtf8(path).parent_path()));
#endif
}

// 控件屏幕矩形：沿父链累加 visual offset、减去父级滚动（同编辑器的 ScreenRect）
ui::Rect ScreenRect(const AbstractControl* control)
{
    if (!control) return ui::Rect();
    ui::Rect rect = control->getBounds();
    for (const AbstractControl* cur = control; cur; cur = cur->getParent()) {
        rect.x += cur->getVisualOffsetX();
        rect.y += cur->getVisualOffsetY();
        const AbstractControl* parent = cur->getParent();
        if (!parent) continue;
        rect.x -= parent->getScrollX();
        rect.y -= parent->getScrollY();
    }
    return rect;
}

ui::Rect ScreenRect(const std::shared_ptr<AbstractControl>& control)
{
    return ScreenRect(control.get());
}

}  // namespace

// 顶栏可点击控件的实测 x 区段。宿主（AppDelegate::IsCaptionArea）把顶栏当系统
// 拖拽区，豁免范围从这取——以前写死 [150,215]，布局一挪按钮就被拖拽吞掉点击。
std::vector<std::pair<double, double>> AppMainScene::TitlebarButtonSpans() const
{
    static const char* const kIds[] = { "btn-settings", "btn-min", "btn-close" };
    std::vector<std::pair<double, double>> spans;
    auto* manager = const_cast<AppMainScene*>(this)->getControlManager();
    if (manager == nullptr) return spans;
    for (const char* id : kIds) {
        auto control = manager->findControlById(id);
        if (!control) continue;
        const ui::Rect r = ScreenRect(control);
        if (r.width <= 0 || r.height <= 0) continue;
        spans.emplace_back(static_cast<double>(r.x), static_cast<double>(r.width));
    }
    return spans;
}

void AppMainScene::AttachMicSinks()
{
    if (!micOutput_) return;
    for (const auto& group : groups_.groups()) {
        if (auto* svc = groups_.service(group.id)) {
            svc->mic().SetSink(micOutput_.get());
        }
    }
}

bool AppMainScene::setup()
{
    std::string source;
    const std::string exeName =
        std::filesystem::path(FileSystem::executablePath()).stem().string();
    if (!ReadUiSource(exeName, &source, &uiPath_, &uiRel_)) {
        LOPPE_ERROR("ui/main.lui not found");
        return false;
    }

    ResourceManager::getInstance().setDocumentRoot(
        std::filesystem::path(uiPath_).parent_path().string());

    try {
        LoppeParser parser;
        auto ast = parser.parse(source).root();
        if (!ast) {
            LOPPE_ERROR("ui/main.lui parsed to an empty AST");
            return false;
        }
        getDocumentRuntime()->notifyASTUpdated(ast);
    } catch (const std::exception& ex) {
        LOPPE_ERROR("ui/main.lui parse failed: " << ex.what());
        return false;
    }

    // 收件根目录下按组分目录；模型用 LoppeRelayGroups 同时跑多个身份
    const std::string baseInbox = options_.inboxDir.empty() ? DefaultInboxDir() : options_.inboxDir;
    groups_.SetUiPost([](std::function<void()> task) {
        UiDispatcher::instance().post(std::move(task));
    });

    // 任意组设备/传输变化 → 回 UI 线程重画设备带与文件栏
    groups_.SetOnDevicesChanged([this] {
        UiDispatcher::instance().post([this] { RefreshDevices(); RefreshTransfers(); });
    });
    groups_.SetOnGroupListChanged([this] {
        // 徽标跟组列表走：删组/加组后默认组的指纹会变，只重建设置页会留旧文本
        UiDispatcher::instance().post([this] {
            AttachMicSinks();
            RefreshSettings();
            RefreshDevices();
        });
    });
    // 共享组收到发送请求 → 回 UI 线程弹确认框
    groups_.SetOnRequest([this](const lopperelay::IncomingRequest& req) {
        UiDispatcher::instance().post([this, req] { ShowIncoming(req); });
    });
    // 命令行 --send 的文件：等第一台设备认证完成再发（工作线程 → UI 线程）
    groups_.SetOnPeerVerified([this](const std::string& groupId,
                                     const lopperelay::link::PeerCard& peer) {
        UiDispatcher::instance().post([this, groupId, peer] {
            LOPPE_INFO("[link] 已认证 " << peer.name);
            FlushPendingDrops(groupId, peer.id);
        });
    });

    std::string err;
    if (!groups_.InitDefault(options_.deviceName, baseInbox, &err, options_.demo,
                             ConfigDir(baseInbox))) {
        LOPPE_ERROR("InitDefault failed: " << err);
    }

    micOutput_ = lopperelay::CreateMicOutput();
    AttachMicSinks();

    // 开关初值跟组配置走：共享组默认关、自建组默认开（groups.cfg 的 clipboard= 行）
    if (auto* svc = groups_.defaultService()) syncOn_ = svc->clipboardEnabled();

    // 剪贴板历史一变（本机复制 / 对端发来 / 界面删除）就回 UI 线程重画动态流。
    // 模型回调发生在工作线程，不能直接碰控件。
    if (auto* clip = groups_.clipboard()) {
        clip->history().AddListener([this] {
            UiDispatcher::instance().post([this] { RefreshClips(); });
        });
    }

    pendingDrops_ = options_.dropFiles;
    if (auto* sched = scheduler()) sched->requestRepaint();
    return true;
}

void AppMainScene::onControlsSynced(ResolvedNode* subtreeRoot)
{
    (void)subtreeRoot;
    // 三个独立弹窗先挂进 #root（控件 id 有了，下面的绑定和刷新才找得到人）
    MountPage("panel_settings.lui", &pageSettingsView_);
    MountPage("panel_pick.lui", &pagePickView_);
    MountPage("panel_incoming.lui", &pageIncomingView_);
    EnableDialogDragging();   // emplace 是覆盖语义，同步后重复挂无害
    BindWindowButtons();
    BindActions();

    // 右键菜单：面板是 main.lui 里的静态节点，这里只接线（动作由场景执行，菜单自己不懂文件）
    ctxMenu_.setScene(this);
    ctxMenu_.setOnDelete([this](const std::string& path) {
        // 共享根本身永远不给删（列表里也不会出现这一行，兜一道）
        std::string root;
        if (auto* svc = groups_.defaultService()) root = svc->inboxDir();
        if (!root.empty() && path == root) return;
        // 删除会连带重挂左边列表：推到派发之后再动，免得拆掉正在派发的控件链
        UiDispatcher::instance().post([this, path] {
            LOPPE_INFO("[ui] 删除：" << path);
            DeleteInboxPath(path);
            RebuildFilePane();
        });
    });
    ctxMenu_.setOnReveal([this](const std::string& path) { RevealInFileManager(path); });
    ctxMenu_.attach();

    BindFilePaneActions();
    BindDialogActions();
    SetClassById("switch-clip", "switch-on", syncOn_);
    SetClassById("switch-clip", "switch-off", !syncOn_);
    RefreshAll();
}

// 独立页面 .lui：自带 @style/@layout（编辑器 panel_*.lui 同款做法），根节点
// overlay:true 铺满整窗、默认 .none 隐藏；开合靠 addClass/removeClass("none")。
bool AppMainScene::MountPage(const char* file, std::vector<ElementView>* out)
{
    if (AnyValid(*out)) return true;
    const std::string path =
        (std::filesystem::path(uiPath_).parent_path() / file).string();
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        LOPPE_WARN("[ui] 页面文件缺失：" << path);
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    if (ss.str().empty()) {
        LOPPE_WARN("[ui] 页面文件为空：" << file);
        return false;
    }
    LoppeParser parser;
    const AstSnippet snippet = parser.parse(ss.str());
    if (!snippet.hasContent()) {
        LOPPE_WARN("[ui] 页面解析为空：" << file);
        return false;
    }
    // ruleScope=Global：弹窗文件的样式注册为文档全局——弹窗里还会二次 spawn
    // 动态内容（组胶囊行、选接收方的设备行），默认 Local 是实例隔离，二次 spawn
    // 出来的行看不到弹窗文件的规则（实测：胶囊没底色、不横向排列）。
    *out = ComponentInstantiator::SpawnElementViewsUnderId(
        this, "root", snippet, getDocumentRuntime(), -1,
        loppe::ResolvedRuleScope::Global);
    if (!AnyValid(*out)) {
        LOPPE_WARN("[ui] 页面挂载失败：" << file);
        return false;
    }
    return true;
}

// 弹窗拖动：把手 = 顶栏 head 块（编辑器登录弹窗同款，engine DragManager 只改视觉偏移不重排）。
// 顶栏里的交互控件必须 BlockDialogDrag，否则按下被 DragManager 接管、按钮点不动。
void AppMainScene::EnableDialogDragging()
{
    const bool settings = app::EnableDialogDrag(this, "dlg-settings", "set-head")
                        && app::BlockDialogDrag(this, "set-close");
    const bool pick = app::EnableDialogDrag(this, "dlg-pick", "pick-head")
                    && app::BlockDialogDrag(this, "pick-close");
    const bool incoming = app::EnableDialogDrag(this, "dlg-incoming", "incoming-head");
    if (!settings || !pick || !incoming) {
        LOPPE_WARN("[ui] 弹窗拖动接线不完整 settings=" << settings
                   << " pick=" << pick << " incoming=" << incoming);
    }
}

// ─────────────────────────── 刷新（按块） ───────────────────────────

void AppMainScene::RefreshAll()
{
    RefreshDevices();
    RefreshTransfers();
    RefreshClips();
    RefreshSettings();
}

void AppMainScene::RefreshDevices()
{
    ControlManager* manager = getControlManager();
    if (manager == nullptr) return;
    if (!manager->findControlById("device-rows")) return;

    RebuildRows();
    if (auto* svc = groups_.defaultService()) {
        if (svc->signedIn()) {
            SetTextById("lb-identity", "身份 " + svc->identity().fingerprint());
        }
    }
    RefreshDeviceHits();
}

// 设备卡可能重建了，命中矩形要跟着刷新（在挂载同步完成后取）
void AppMainScene::RefreshDeviceHits()
{
    UiDispatcher::instance().post([this] {
        deviceHits_.clear();
        ControlManager* mgr = getControlManager();
        if (!mgr) return;
        const auto targets = groups_.sendTargets();
        for (std::size_t i = 0; i < targets.size(); ++i) {
            auto c = mgr->findControlById(("dev-" + std::to_string(i)).c_str());
            if (!c) continue;
            const ui::Rect r = ScreenRect(c);
            if (r.width <= 0 || r.height <= 0) continue;
            deviceHits_.push_back(DeviceHit{targets[i].groupId, targets[i].peerId,
                                            r.x, r.y, r.width, r.height});
        }
    });
}

// 传输一变，左栏（收到的文件可能多了一个）和右栏动态流（进度/状态）都要重画
void AppMainScene::RefreshTransfers()
{
    RebuildFilePane();
    RebuildStream();
}

void AppMainScene::RefreshClips()
{
    RebuildStream();
}

void AppMainScene::RefreshSettings()
{
    const std::string name = groups_.deviceName();
    SetTextById("set-name", name);

    // 开机启动：Linux 整段藏起来（宿主报不支持）。状态从注册表读回，不缓存。
    const bool canAutostart = windowHost_ != nullptr && windowHost_->AutostartSupported();
    SetClassById("set-autostart-sec", "none", !canAutostart);
    SetClassById("set-autostart-row", "none", !canAutostart);
    SetClassById("set-autostart-hidden-row", "none", !canAutostart);
    if (canAutostart) {
        const bool on = windowHost_->AutostartEnabled();
        SetClassById("switch-autostart", "switch-on", on);
        SetClassById("switch-autostart", "switch-off", !on);
        const bool hidden = windowHost_->AutostartHidden();
        SetClassById("switch-autostart-hidden", "switch-on", hidden);
        SetClassById("switch-autostart-hidden", "switch-off", !hidden);
    }

    const auto infos = groups_.groups();
    std::string groupRows;
    std::vector<std::string> delIds;   // 与胶囊行顺序一致，供退出按钮绑定
    for (const auto& g : infos) {
        if (!groupRows.empty()) groupRows += ',';
        const std::string delId = "grp-del-" + std::to_string(delIds.size());
        delIds.push_back(g.id);
        groupRows += "panel(class=\"dlg-group-row\") {";
        groupRows += " text(class=\"dlg-group-meta\", value=\"";
        groupRows += g.shared ? "共享 " : "指纹 ";
        groupRows += g.fingerprint + " · " + std::to_string(g.onlineCount) + " 在线\"),";
        groupRows += " panel(id=\"" + delId + "\", class=\"dlg-del\") { text(value=\"×\") }";
        groupRows += " }";
    }
    if (groupRows.empty()) groupRows = "text(class=\"dlg-group-meta\", value=\"还没有组\")";

    LoppeParser parser;
    const AstSnippet snippet = parser.parse(groupRows);
    if (!snippet.hasContent()) return;
    RemoveAll(settingsGroupsView_);
    settingsGroupsView_ = ComponentInstantiator::SpawnElementViewsUnderId(
        this, "set-groups", snippet, getDocumentRuntime());

    // 退出按钮在挂载后绑定；RemoveGroup 触发列表变化回调，设置页会自动重画
    for (std::size_t i = 0; i < delIds.size(); ++i) {
        const std::string groupId = delIds[i];
        onClick("#grp-del-" + std::to_string(i), [this, groupId](UIEventSystem::UIEvent&) {
            groups_.RemoveGroup(groupId);
        });
    }
}

// ─────────────────────────── 重建各块 ───────────────────────────

void AppMainScene::RemoveAll(std::vector<ElementView>& views)
{
    for (ElementView& view : views) view.remove();
    views.clear();
}

bool AppMainScene::AnyValid(const std::vector<ElementView>& views)
{
    for (const ElementView& view : views) {
        if (view.valid()) return true;
    }
    return false;
}

bool AppMainScene::RebuildRows()
{
    const auto targets = groups_.sendTargets();

    // 选中的目标如果已经不在列表里（设备下线超时/退组），顺手清掉，
    // 否则 Ctrl+V 会往一个不存在的 peerId 发。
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
    if (dsl == lastRowsDsl_ && AnyValid(rowsView_)) return false;
    lastRowsDsl_ = dsl;

    RemoveAll(rowsView_);
    if (dsl.empty()) return true;

    LoppeParser parser;
    const AstSnippet snippet = parser.parse(dsl);
    if (!snippet.hasContent()) {
        LOPPE_ERROR("device rows DSL parsed to nothing");
        return true;
    }
    rowsView_ = ComponentInstantiator::SpawnElementViewsUnderId(
        this, "device-rows", snippet, getDocumentRuntime());

    // 挂载之后绑：点卡片 = 切换选中（可多选）。重建后重绑，Replace 语义不会叠加。
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const std::string gid = targets[i].groupId;
        const std::string pid = targets[i].peerId;
        onClick("#dev-" + std::to_string(i), [this, gid, pid](UIEventSystem::UIEvent&) {
            ToggleDeviceSelected(gid, pid);
            RebuildRows();   // DSL 里带 device-sel，选中变了才重建
        });
    }
    return true;
}

// 左栏：收件目录浏览。不再分"收件箱/发件箱"两组——发出去的事进了右栏动态流，
// 这里只剩"收进来的东西到底在哪儿"，像文件管理器一样浏览 + 打开。
void AppMainScene::RebuildFilePane()
{
    ControlManager* manager = getControlManager();
    if (manager == nullptr || !manager->findControlById("pane-files-body")) return;

    std::string root;
    if (auto* svc = groups_.defaultService()) root = svc->inboxDir();

    // 钳制：当前目录必须在共享根之内。目录被外部删掉、或换了身份（根变了）时退回根，
    // 这样"上一层"永远退不出共享根。
    std::error_code dirEc;
    if (root.empty() || fileDir_.empty() || !lopperelay::PathWithinRoot(root, fileDir_) ||
        !std::filesystem::is_directory(lopperelay::util::PathFromUtf8(fileDir_), dirEc)) {
        fileDir_ = root;
    }

    inboxDirs_.clear();
    inboxPaths_.clear();
    const std::string rows =
        lopperelay::BuildInboxBrowseDsl(root, fileDir_, &inboxDirs_, &inboxPaths_);
    const std::string dsl =
        lopperelay::BuildGroupDsl("收到的文件", fileDir_, "btn-open-inbox", rows,
                             "这个目录是空的", true, false, "rows rows-scroll");
    if (dsl == lastFilePaneDsl_ && AnyValid(filePaneView_)) return;
    lastFilePaneDsl_ = dsl;

    // 列表换了一茬，菜单指向的那一行可能已经不在了：跟着收起
    ctxMenu_.close();

    RemoveAll(filePaneView_);
    LoppeParser parser;
    const AstSnippet snippet = parser.parse(dsl);
    if (!snippet.hasContent()) return;
    filePaneView_ = ComponentInstantiator::SpawnElementViewsUnderId(
        this, "pane-files-body", snippet, getDocumentRuntime());
    BindFilePaneActions();
}

// 右栏：统一动态流。文件任务（发出+收到）和剪贴板条目按时间混排，chips 筛选。
void AppMainScene::RebuildStream()
{
    ControlManager* manager = getControlManager();
    if (manager == nullptr || !manager->findControlById("list-clip")) return;

    std::vector<lopperelay::transport::TransferJob> jobs = groups_.allJobs();
    std::vector<lopperelay::transport::ClipEntry> entries;
    if (auto* clip = groups_.clipboard()) entries = clip->history().entries();

    std::string topKey;
    const std::string dsl =
        lopperelay::BuildUnifiedStreamDsl(jobs, entries, streamFilter_, &topKey);
    const std::string body =
        dsl.empty() ? std::string("text(class=\"rmeta\", value=\"暂无记录\")") : dsl;
    if (body == lastClipDsl_ && AnyValid(clipView_)) return;
    lastClipDsl_ = body;
    const bool newTop = (topKey != streamTopKey_);
    streamTopKey_ = topKey;

    RemoveAll(clipView_);
    LoppeParser parser;
    const AstSnippet snippet = parser.parse(body);
    if (!snippet.hasContent()) return;
    clipView_ = ComponentInstantiator::SpawnElementViewsUnderId(
        this, "list-clip", snippet, getDocumentRuntime());
    if (newTop) {
        streamScrollResetFrames_ = 2;
        ResetStreamScrollTop();
    }

    // 文件行的取消按钮：活动任务才生成，按 jobs 下标绑定到 groupId + jobId。
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        if (!jobs[i].active()) continue;
        const std::string groupId = jobs[i].groupId;
        const std::string jobId = jobs[i].id;
        onClick("#job-cancel-" + std::to_string(i),
                [this, groupId, jobId](UIEventSystem::UIEvent& ev) {
            ev.stopPropagation = true;
            UiDispatcher::instance().post([this, groupId, jobId] {
                groups_.CancelJob(groupId, jobId);
            });
        });
    }

    // 每条剪贴板行的 id 后缀就是 entries() 下标（见 BuildUnifiedStreamDsl）。
    // bind 是 Replace 语义：重建后重绑同一 selector 不会叠加 handler。
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const std::string suffix = std::to_string(i);
        onClick("#clip-copy-" + suffix, [this, i](UIEventSystem::UIEvent&) {
            auto* clip = groups_.clipboard();
            if (!clip) return;
            const auto items = clip->history().entries();
            if (i >= items.size()) return;
            // 写回系统剪贴板；CopyToClipboard 内部抑制轮询回环广播
            if (!clip->CopyToClipboard(items[i].text))
                LOPPE_WARN("[clip] 复制失败：系统剪贴板可能被别的程序占用，再点一次");
        });
        onClick("#clip-del-" + suffix, [this, i](UIEventSystem::UIEvent&) {
            // 拆掉正在派发的行要推后；Remove 的回调也会 post 一次刷新（DSL 对比兜底）
            UiDispatcher::instance().post([this, i] {
                if (auto* clip = groups_.clipboard()) clip->history().Remove(i);
                RebuildStream();
            });
        });
    }
}

// 文件目录实时刷新：2 秒一次重扫收件目录。目录里的文件可能是别的程序（或网络盘）
// 写进来的，光靠传输回调看不到，所以要有这个轮询兜底。
// RebuildFilePane 内部有 DSL 对比，目录没变就不重挂，所以这个轮询是便宜的。
// 调用点在 AppDelegate 的 RenderLoop::onFrameBegin —— Scene::render 是"要画才来"，
// 空闲时一帧都不来，挂在那里等于没有。
void AppMainScene::TickFiles()
{
    const long long now = NowMs();

    // "搜索中…"的复原：点完按钮给个短反馈，否则用户会连点（连点 = 连着几轮扫描）
    if (searchBusyUntilMs_ != 0 && now >= searchBusyUntilMs_) {
        searchBusyUntilMs_ = 0;
        SetTextById("btn-search-devices-t", "搜索");
    }

    // 设备卡的绿点只看"有没有认证会话"，而会话开/关不一定伴随设备表变化
    // （对端主动拨进来时就没有广播），所以这里自己按 400ms 补一次重绘。
    // RebuildRows 比对 DSL 签名，没变化就是空操作，不会把卡片重挂（手指不会被抽走）。
    if (now - lastDeviceProbeMs_ >= 400) {
        lastDeviceProbeMs_ = now;
        if (RebuildRows()) RefreshDeviceHits();
    }

    if (streamScrollResetFrames_ > 0) {
        --streamScrollResetFrames_;
        ResetStreamScrollTop();
    }

    if (now - lastFilesProbeMs_ < 2000) return;
    lastFilesProbeMs_ = now;
    RebuildFilePane();
}

void AppMainScene::ResetStreamScrollTop()
{
    ControlManager* manager = getControlManager();
    if (manager == nullptr) return;
    auto control = manager->findControlById("list-clip");
    if (!control) return;
    control->setScroll(0.0f, 0.0f);
    control->invalidate();
}

// ─────────────────────────── 事件绑定 ───────────────────────────
void AppMainScene::BindWindowButtons()
{
    if (windowHost_ == nullptr) return;
    onClick("#btn-min", [this](UIEventSystem::UIEvent&) { windowHost_->MinimizeWindow(); });
    onClick("#btn-close", [this](UIEventSystem::UIEvent&) { windowHost_->CloseWindow(); });
}

void AppMainScene::BindFilePaneActions()
{
    // "打开"交的是**当前这一层**，不是永远打开共享根——进了子目录就该打开子目录
    onClick("#btn-open-inbox", [this](UIEventSystem::UIEvent&) {
        if (!fileDir_.empty()) OpenInFileManager(fileDir_);
    });
    // 手动刷新：重扫目录（内容没变时 RebuildFilePane 自己会跳过重挂）
    onClick("#btn-refresh-files", [this](UIEventSystem::UIEvent&) { RebuildFilePane(); });

    // 上一层：只在共享根之下出现（根上不生成这行），父目录仍然被钳在根里
    onClick("#inbox-up", [this](UIEventSystem::UIEvent&) {
        if (fileDir_.empty()) return;
        std::string root;
        if (auto* svc = groups_.defaultService()) root = svc->inboxDir();
        const std::filesystem::path parent =
            lopperelay::util::PathFromUtf8(fileDir_).parent_path();
        const std::string next = lopperelay::util::PathToUtf8(parent);
        const std::string target =
            (root.empty() || !lopperelay::PathWithinRoot(root, next)) ? root : next;
        // 重建会拆掉正在派发的这一行：推到派发之后再动
        UiDispatcher::instance().post([this, target] {
            fileDir_ = target;
            RebuildFilePane();
        });
    });

    // 右键 = 弹菜单（删除 / 打开所在位置）。引擎的 Click 只认左键，右键只能从 MouseDown 进来。
    // 位置贴光标；拿不到光标（键盘唤出的菜单等）就退回这一行的左下角。
    auto bindContextMenu = [this](const std::string& id, const std::string& path,
                                  ContextTarget target) {
        BindMouseDown(id, [this, path, target](UIEventSystem::UIEvent& ev) {
            if (ev.button != mouse_button::kRight) return;
            ev.stopPropagation = true;
            float x = pointerX_;
            float y = pointerY_;
            if (x < 0.0f || y < 0.0f) {
                const ui::Rect row = ScreenRect(ev.target);
                x = row.x + 12.0f;
                y = row.bottom();
            }
            ctxMenu_.openAt(x, y, path, target);
        });
    };

    // 进子目录；右键菜单给的是"删除文件夹…（转确认）/ 打开文件夹所在位置"
    for (std::size_t i = 0; i < inboxDirs_.size(); ++i) {
        const std::string dir = inboxDirs_[i];
        const std::string id = "#inbox-dir-" + std::to_string(i);
        onClick(id, [this, dir](UIEventSystem::UIEvent&) {
            UiDispatcher::instance().post([this, dir] {
                fileDir_ = dir;
                RebuildFilePane();
            });
        });
        bindContextMenu(id, dir, ContextTarget::Directory);
    }

    // 点文件 = 用系统方式打开；右键 = 弹菜单（删除 / 打开文件所在位置）
    for (std::size_t i = 0; i < inboxPaths_.size(); ++i) {
        const std::string path = inboxPaths_[i];
        const std::string id = "#inbox-file-" + std::to_string(i);
        onClick(id, [path](UIEventSystem::UIEvent&) { OpenInFileManager(path); });
        bindContextMenu(id, path, ContextTarget::File);
    }
}

// 右键没有 Click 事件（Click 只认左键），删除只能挂 MouseDown。
// Replace 策略：重复绑定幂等，列表每次重挂后重绑不会叠加。
void AppMainScene::BindMouseDown(const std::string& selector,
                                 UIEventSystem::EventCallback cb)
{
    UIEventSystem* events = getUIEventSystem();
    if (events == nullptr) return;
    events->bind(selector, UIEventSystem::UIEventType::MouseDown, std::move(cb));
}

// Windows 删到回收站（可反悔）；其他平台没有统一的回收站 API，直接删。
// 文件、目录都走这里：Windows 的 FO_DELETE 对非空目录本来就是整棵树进回收站，
// POSIX 侧用 remove_all —— remove 遇到非空目录会失败。
// 删不掉（文件被占用等）就原地保留，调用方的重扫会看到原状。
void AppMainScene::DeleteInboxPath(const std::string& path)
{
    if (path.empty()) return;
#if defined(_WIN32)
    const std::wstring wide = lopperelay::util::PathFromUtf8(path).wstring();
    if (wide.empty()) return;
    std::wstring buf = wide;
    buf.push_back(L'\0');   // SHFileOperation 的路径表要双 \0 结尾
    buf.push_back(L'\0');

    SHFILEOPSTRUCTW op{};
    op.hwnd = nullptr;
    op.wFunc = FO_DELETE;
    op.pFrom = buf.c_str();
    op.fFlags = FOF_ALLOWUNDO      // 进回收站而不是抹掉：误删可找回
              | FOF_NOCONFIRMATION
              | FOF_SILENT;
    if (::SHFileOperationW(&op) != 0 || op.fAnyOperationsAborted) {
        std::error_code ec;
        std::filesystem::remove_all(lopperelay::util::PathFromUtf8(path), ec);
    }
#else
    std::error_code ec;
    std::filesystem::remove_all(lopperelay::util::PathFromUtf8(path), ec);
#endif
}

void AppMainScene::RevealInFileManager(const std::string& path)
{
    RevealInExplorer(path);
}

void AppMainScene::BindActions()
{
    // 剪贴板开关：只有一个节点，两态靠 class 切。
    // 别改回"两个节点互斥显隐"——隐藏的那个不占位，底栏整排会跟着左右跳。
    onClick("#switch-clip", [this](UIEventSystem::UIEvent&) {
        syncOn_ = !syncOn_;
        // 只切默认组的同步开关，并立刻落盘；历史 / 本机复制不受影响
        groups_.SetDefaultClipboardEnabled(syncOn_);
        SetClassById("switch-clip", "switch-on", syncOn_);
        SetClassById("switch-clip", "switch-off", !syncOn_);
    });
    // 清空剪贴板历史：Clear 会触发上面的 listener → 刷新；这里再画一次保证即时
    onClick("#btn-clear-clip", [this](UIEventSystem::UIEvent&) {
        UiDispatcher::instance().post([this] {
            if (auto* clip = groups_.clipboard()) clip->history().Clear();
            RebuildStream();
        });
    });
    onClick("#btn-settings", [this](UIEventSystem::UIEvent&) { ShowSettings(); });

    // 搜索设备：组播心跳是一分钟一次，等不起——这里让各组的发现层立刻
    // 重播自己 + 重扫全部网段（含虚拟机 NAT、跨网段那些组播到不了的地方）。
    // 按钮只丢一个标志给后台线程，真正发包不在 UI 线程里做。
    onClick("#btn-search-devices", [this](UIEventSystem::UIEvent&) {
        groups_.RefreshDiscovery();
        SetTextById("btn-search-devices-t", "搜索中…");
        searchBusyUntilMs_ = NowMs() + 1500;
    });

    // 动态流筛选：换 filter → 重画 + chips 高亮搬家（panel 和里面的字都要换）
    static const char* const kFilterIds[] = {
        "filter-all", "filter-text", "filter-link", "filter-file"};
    static const lopperelay::StreamFilter kFilters[] = {
        lopperelay::StreamFilter::All, lopperelay::StreamFilter::Text,
        lopperelay::StreamFilter::Link, lopperelay::StreamFilter::File};
    for (int i = 0; i < 4; ++i) {
        onClick(std::string("#") + kFilterIds[i], [this, i](UIEventSystem::UIEvent&) {
            streamFilter_ = kFilters[i];
            for (int j = 0; j < 4; ++j) {
                const bool on = (j == i);
                SetClassById(kFilterIds[j], "chip-on", on);
                SetClassById((std::string(kFilterIds[j]) + "-t").c_str(),
                             on ? "chip-t-on" : "chip-t", true);
                SetClassById((std::string(kFilterIds[j]) + "-t").c_str(),
                             on ? "chip-t" : "chip-t-on", false);
            }
            lastClipDsl_.clear();   // 强制重建：筛选变了但数据可能没变
            RebuildStream();
        });
    }
}

void AppMainScene::BindDialogActions()
{
    // 设置
    onClick("#set-close", [this](UIEventSystem::UIEvent&) { HideSettings(); });
    onClick("#switch-autostart", [this](UIEventSystem::UIEvent&) {
        if (windowHost_ == nullptr) return;
        const bool on = !windowHost_->AutostartEnabled();
        windowHost_->SetAutostart(on);
        SetClassById("switch-autostart", "switch-on", on);
        SetClassById("switch-autostart", "switch-off", !on);
    });
    onClick("#switch-autostart-hidden", [this](UIEventSystem::UIEvent&) {
        if (windowHost_ == nullptr) return;
        const bool on = !windowHost_->AutostartHidden();
        windowHost_->SetAutostartHidden(on);
        SetClassById("switch-autostart-hidden", "switch-on", on);
        SetClassById("switch-autostart-hidden", "switch-off", !on);
    });
    onClick("#set-name-apply", [this](UIEventSystem::UIEvent&) {
        ControlManager* mgr = getControlManager();
        if (!mgr) return;
        auto c = mgr->findControlById("set-name");
        if (auto* input = dynamic_cast<Input*>(c.get())) {
            const std::string name = input->getValue();
            if (!name.empty()) LOPPE_INFO("[settings] 改名请求：" << name);
            // 改的是昵称：所有组广播新名字，id 不变
            groups_.SetDeviceName(name);
            RefreshSettings();
        }
    });
    onClick("#set-group-add", [this](UIEventSystem::UIEvent&) {
        ControlManager* mgr = getControlManager();
        if (!mgr) return;
        auto nameCtrl = mgr->findControlById("set-group-name");
        auto pwCtrl = mgr->findControlById("set-group-pw");
        if (!nameCtrl || !pwCtrl) return;
        auto* nameInput = dynamic_cast<Input*>(nameCtrl.get());
        auto* pwInput = dynamic_cast<Input*>(pwCtrl.get());
        if (!nameInput || !pwInput) return;
        std::string err;
        const std::string baseInbox = options_.inboxDir.empty() ? DefaultInboxDir() : options_.inboxDir;
        if (!groups_.AddGroup(nameInput->getValue(), pwInput->getValue(), baseInbox, &err)) {
            // 失败原因必须上屏：只写控制台用户会以为按钮没反应
            SetTextById("set-group-err", err.empty() ? "添加失败" : err);
            LOPPE_WARN("[settings] 添加组失败：" << err);
        } else {
            SetTextById("set-group-err", "");
            pwInput->setValue("");
            nameInput->setValue("");
        }
        RefreshSettings();
    });

    // 选择接收方：列表项由 RebuildPickList 绑定（见 onControlsSynced 后的重建）
    onClick("#pick-close", [this](UIEventSystem::UIEvent&) { HidePickTarget(); });

    // 收到请求
    onClick("#incoming-no", [this](UIEventSystem::UIEvent&) {
        groups_.AnswerRequest(incoming_.groupId, incoming_.peerId, incoming_.offer.id,
                              false, "对方拒绝了文件");
        HideIncoming();
    });
    onClick("#incoming-yes", [this](UIEventSystem::UIEvent&) {
        groups_.AnswerRequest(incoming_.groupId, incoming_.peerId, incoming_.offer.id,
                              true, std::string());
        HideIncoming();
    });
}

void AppMainScene::ShowSettings()
{
    SetClassById("dlg-settings", "none", false);
    RefreshSettings();
}

void AppMainScene::HideSettings()
{
    SetClassById("dlg-settings", "none", true);
}

void AppMainScene::ShowPickTarget(const std::vector<std::string>& paths)
{
    if (paths.empty()) return;
    pickPaths_ = paths;
    const auto targets = groups_.sendTargets();
    std::string rows;
    for (std::size_t i = 0; i < targets.size(); ++i) {
        if (!rows.empty()) rows += ',';
        rows += "panel(id=\"pick-";
        rows += std::to_string(i);
        rows += "\", class=\"dlg-pick\") { text(class=\"dlg-pick-t\", value=\"";
        rows += lopperelay::EscapeDsl(targets[i].peerName + " · " + targets[i].groupName);
        rows += "\") }";
    }
    if (rows.empty()) rows = "text(class=\"dlg-sub\", value=\"当前没有已认证的设备\")";
    std::string what;
    if (paths.size() == 1) {
        what = std::filesystem::path(lopperelay::util::PathFromUtf8(paths[0]))
                   .filename().string();
    } else {
        what = std::to_string(paths.size()) + " 个文件";
    }
    SetTextById("pick-sub", "选择把「" + what + "」发给谁");

    LoppeParser parser;
    const AstSnippet snippet = parser.parse(rows);
    if (snippet.hasContent()) {
        // 每次显示都从头挂：上一次的行不清掉会一直叠加（每拖一次多一层）
        RemoveAll(pickListView_);
        pickListView_ = ComponentInstantiator::SpawnElementViewsUnderId(
            this, "pick-list", snippet, getDocumentRuntime());
    }
    // 绑定每一项点击（挂载后）
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const std::string id = "#pick-" + std::to_string(i);
        const std::string groupId = targets[i].groupId;
        const std::string peerId = targets[i].peerId;
        onClick(id, [this, groupId, peerId](UIEventSystem::UIEvent&) {
            // 一次拖入/粘贴可能是一批：选完目标，整批发给这一台
            for (const auto& p : pickPaths_) SendToTarget(groupId, peerId, p);
            HidePickTarget();
        });
    }
    SetClassById("dlg-pick", "none", false);
}

void AppMainScene::HidePickTarget()
{
    SetClassById("dlg-pick", "none", true);
}

void AppMainScene::ShowIncoming(const lopperelay::IncomingRequest& req)
{
    incoming_ = req;
    SetTextById("incoming-msg", req.peerName + " 想发给你：" +
                lopperelay::util::PathToUtf8(req.offer.name) + "（" +
                lopperelay::transport::FormatBytes(req.offer.size) + "）");
    SetClassById("dlg-incoming", "none", false);
}

void AppMainScene::HideIncoming()
{
    SetClassById("dlg-incoming", "none", true);
}

// ─────────────────────────── 发送 ───────────────────────────

void AppMainScene::onFileDropped(const std::string& path, double x, double y)
{
    QueueDrop(path, x, y);
}

int AppMainScene::HitTestDevice(double x, double y) const
{
    for (std::size_t i = 0; i < deviceHits_.size(); ++i) {
        const DeviceHit& h = deviceHits_[i];
        if (x >= h.x && x <= h.x + h.w && y >= h.y && y <= h.y + h.h) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void AppMainScene::ToggleDeviceSelected(const std::string& groupId, const std::string& peerId)
{
    for (auto it = selectedTargets_.begin(); it != selectedTargets_.end(); ++it) {
        if (it->groupId == groupId && it->peerId == peerId) {
            selectedTargets_.erase(it);
            return;
        }
    }
    selectedTargets_.push_back(SelectedTarget{groupId, peerId});
}

bool AppMainScene::IsDeviceSelected(const std::string& groupId, const std::string& peerId) const
{
    for (const auto& s : selectedTargets_) {
        if (s.groupId == groupId && s.peerId == peerId) return true;
    }
    return false;
}

// 拖进窗口 / 粘贴 / 分享下来的一批文件，统一从这里分发：
//   ① 有选中设备 → 每台都发（多选 = 一次发多台）
//   ② 没选中，但只有一台在线设备 → 直接发它，不再弹选择框
//   ③ 其余情况 → 弹"选择接收方"，选完把整批都发给那一台
void AppMainScene::DistributeFiles(const std::vector<std::string>& paths)
{
    if (paths.empty()) return;

    const auto targets = groups_.sendTargets();

    // 选中项按 targets 过滤一遍：已经不在列表里的不发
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
            for (const auto& path : paths) SendToTarget(sel.groupId, sel.peerId, path);
        }
        LOPPE_INFO("[send] " << paths.size() << " 个文件 → " << live.size() << " 台选中设备");
        return;
    }

    std::vector<const lopperelay::SendTarget*> online;
    for (const auto& t : targets) {
        if (t.online) online.push_back(&t);
    }
    if (online.size() == 1) {
        for (const auto& path : paths)
            SendToTarget(online.front()->groupId, online.front()->peerId, path);
        LOPPE_INFO("[send] 只有一台在线设备，直接发给 " << online.front()->peerName);
        return;
    }

    ShowPickTarget(paths);
}

void AppMainScene::PasteFilesFromClipboard()
{
    // 和"拖进窗口"同一条路：剪贴板里是文件列表（资源管理器 Ctrl+C）才动作
    auto clipboard = lopperelay::transport::CreateClipboard();
    std::vector<std::string> paths;
    if (!clipboard || !clipboard->ReadFiles(&paths)) {
        LOPPE_INFO("[paste] 剪贴板里没有文件（先在资源管理器里复制文件/文件夹）");
        return;
    }
    LOPPE_INFO("[paste] 剪贴板里读到 " << paths.size() << " 项");
    DistributeFiles(paths);
}

void AppMainScene::QueueDrop(const std::string& path, double x, double y)
{
    // 有坐标：命中设备卡 → 直接发给那台；否则走同一套分发（选中 / 单台 / 弹选择框）
    if (x >= 0 && y >= 0) {
        const int hit = HitTestDevice(x, y);
        if (hit >= 0 && static_cast<std::size_t>(hit) < deviceHits_.size()) {
            SendToTarget(deviceHits_[hit].groupId, deviceHits_[hit].peerId, path);
            return;
        }
        DistributeFiles({path});
        return;
    }
    // 没有坐标（命令行 --send）：等第一台设备认证后发给它
    pendingDrops_.push_back(path);
    FlushPendingDrops(std::string(), std::string());
}

void AppMainScene::SendToTarget(const std::string& groupId, const std::string& peerId,
                                const std::string& path)
{
    lopperelay::LoppeRelayService* svc = groups_.service(groupId);
    if (!svc) return;
    std::string peerName;
    for (const auto& t : groups_.sendTargets()) {
        if (t.groupId == groupId && t.peerId == peerId) { peerName = t.peerName; break; }
    }
    const std::string jobId = svc->SendFile(path, peerId, peerName);
    if (jobId.empty()) LOPPE_WARN("[send] 入队失败：" << path);
    else LOPPE_INFO("[send] " << path << " → " << (peerName.empty() ? peerId : peerName));
}

void AppMainScene::FlushPendingDrops(const std::string& groupId, const std::string& peerId)
{
    if (pendingDrops_.empty() || dropsServed_) return;
    dropsServed_ = true;

    std::string gid = groupId, pid = peerId;
    if (gid.empty() || pid.empty()) {
        const auto targets = groups_.sendTargets();
        if (targets.empty()) {
            dropsServed_ = false;   // 还没设备上线，等下次
            return;
        }
        gid = targets.front().groupId;
        pid = targets.front().peerId;
    }
    for (const std::string& path : pendingDrops_) SendToTarget(gid, pid, path);
    pendingDrops_.clear();
}

// ─────────────────────────── 控件小工具 ───────────────────────────

void AppMainScene::SetTextById(const char* id, const std::string& value)
{
    ControlManager* manager = getControlManager();
    if (!manager) return;
    auto control = manager->findControlById(id);
    if (!control) return;
    if (auto* text = dynamic_cast<Text*>(control.get())) {
        text->setText(value);
    } else if (auto* input = dynamic_cast<Input*>(control.get())) {
        input->setValue(value);
    }
}

void AppMainScene::SetClassById(const char* id, const char* className, bool on)
{
    ControlManager* manager = getControlManager();
    if (!manager) return;
    auto control = manager->findControlById(id);
    if (!control) return;
    if (on) control->addClass(className, true);
    else    control->removeClass(className, true);
    if (auto* sched = scheduler()) sched->requestRepaint();
}

}  // namespace loppe
