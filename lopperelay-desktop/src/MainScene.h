#pragma once

#include <string>
#include <utility>
#include <vector>

#include "loppe.h"
#include "lopperelay_core.h"

#include "context_menu.h"
#include "mic_output.h"

namespace loppe {

// 无边框窗口没有系统标题栏，窗口动作要自己接。
// 场景不直接摸 GLFW / Win32：它只喊一声，由宿主（AppDelegate）去执行。
class IWindowHost {
public:
    virtual ~IWindowHost() = default;
    virtual void MinimizeWindow() = 0;
    virtual void ToggleMaximizeWindow() = 0;
    virtual void CloseWindow() = 0;
    virtual void ShowWindow() = 0;
    virtual void ExitApp() = 0;
    virtual bool AutostartSupported() const = 0;
    virtual bool AutostartEnabled() const = 0;
    virtual bool SetAutostart(bool enabled) = 0;
    virtual bool AutostartHidden() const = 0;
    virtual bool SetAutostartHidden(bool hidden) = 0;
};

// 启动参数（命令行给了就用命令行，没给就用这套默认值）
struct LaunchOptions {
    std::string deviceName;      // 空 = 随机生成（不再叫"本机"）
    std::string password   = "lopperelay-demo-2026";  // 默认共享组密码（命令行可覆盖）
    std::string group      = "239.255.42.99";
    int         port       = 47811;
    bool        demo       = false;  // true = 用假设备，不碰网络
    std::string inboxDir;            // 空 = 用户目录下的 Downloads/LoppeRelay
    bool        startHidden = false;     // 开机静默：启动后隐藏窗口，只留托盘
    std::vector<std::string> dropFiles;  // 启动时直接排队发出去（自检/脚本用）
};

// 桌面主场景：界面来自 ui/main.lui，三块内容由 lopperelay-core 的数据生成。
//
// 分工：
//   lopperelay::LoppeRelayGroups    模型（多组身份 / 设备列表 / 发现 / 传输 / 剪贴板）
//   本类                 视图同步（模型一变就重建对应那一块），不存业务状态
//
// 组：默认共享组 + 用户自建组同时在线。共享组发文件要先问对方同意；
// 自建组直接发、不碰系统剪贴板。每组一个 LoppeRelayService 实例。
class AppMainScene : public Scene {
public:
    using Scene::Scene;

    bool setup() override;
    void onControlsSynced(ResolvedNode* subtreeRoot) override;

    // 文件目录实时刷新：宿主每帧调一次（AppDelegate 的 RenderLoop），这里 2 秒节流一次。
    // 目录变了整块重挂，没变时 RebuildFilePane 自己会跳过——不开线程，也不碰场景生命周期。
    void TickFiles();

    // 文件被拖进窗口。落点坐标由宿主在 drop 回调瞬间取好传进来（窗口客户区坐标）：
    //   · 落在某张设备卡上 → 直接发给那台设备
    //   · 落在空白处        → 有选中设备就发选中的；只有一台在线就直接发；否则弹选择框
    // 坐标 (x,y) < 0 表示没有坐标（命令行 --send），走"发给第一台已认证设备"的老路。
    void onFileDropped(const std::string& path, double x = -1.0, double y = -1.0);

    // Ctrl+V：剪贴板里是文件列表就按"拖入"同一套规则发出去（宿主 onKey 调）
    void PasteFilesFromClipboard();

    void setWindowHost(IWindowHost* host) { windowHost_ = host; }
    void setLaunchOptions(const LaunchOptions& options) { options_ = options; }

    // 最近一次指针位置（客户区坐标）。引擎的 UIEvent 不带坐标，右键菜单要贴光标弹出，
    // 只能由宿主在 onMouseButton 派发**之前**现取一次喂进来。
    void setPointerDp(float x, float y) { pointerX_ = x; pointerY_ = y; }

    // 顶栏「要让给控件点击」的按钮 x 区段（dp，客户区坐标，{起始 x, 宽度}）。
    // 宿主把顶栏当系统拖拽区用（IsCaptionArea），豁免区不能写死坐标——
    // 布局一改按钮就挪（品牌名/身份字样宽度变了都会挪），按控件实测矩形豁免。
    // 控件还没同步出来时返回空表（此时点了也没人接，全当拖拽区无害）。
    std::vector<std::pair<double, double>> TitlebarButtonSpans() const;

    lopperelay::LoppeRelayGroups& groups() { return groups_; }

private:
    void RefreshAll();              // 首次同步 / 结构重建后重放
    void RefreshDevices();          // 设备带 + 身份
    void RefreshTransfers();        // 左栏文件浏览 + 右栏动态流（进度在这里动）
    void RefreshClips();            // 右栏动态流（剪贴板变化）
    void RefreshSettings();         // 设置弹窗里的组列表 / 设备名
    void AttachMicSinks();          // 把虚拟麦克风输出挂到每一组的 MicBridge

    bool RebuildRows();             // 返回是否真的重挂了（DSL 未变时是空操作）
    void RefreshDeviceHits();       // 命中矩形跟着卡片重取（挂载同步之后才有 bounds）
    void RebuildFilePane();         // 左栏：收件目录浏览（一次生成、挂一次）
    void RebuildStream();           // 右栏：统一动态流（文件+文本+链接，按时间）
    void ResetStreamScrollTop();
    std::string BuildRowsDsl() const;

    void BindWindowButtons();       // 标题栏按钮（无边框窗口唯一的出入口）
    void BindActions();             // 动态流筛选 + 剪贴板同步开关 + 设置按钮
    void BindFilePaneActions();     // 收件浏览的"刷新/打开目录"/左键打开/右键删除：绑在整块挂载之后
    // 右键没有 Click（引擎的 Click 只认左键），删除只能挂 MouseDown
    void BindMouseDown(const std::string& selector, UIEventSystem::EventCallback cb);
    void BindDialogActions();       // 三个弹窗的按钮（设置 / 选接收方 / 收件确认）
    void EnableDialogDragging();    // 弹窗顶栏可拖（engine DragManager，独立 .lui 弹窗同款）

    // 独立弹窗 .lui（panel_*.lui，与 main.lui 同目录）解析后挂进 #root。
    // 视图有效 = 已挂过；AST 重建后视图失效，同步时自动重挂。
    bool MountPage(const char* file, std::vector<ElementView>* out);

    void QueueDrop(const std::string& path, double x, double y);
    void SendToTarget(const std::string& groupId, const std::string& peerId,
                      const std::string& path);
    void FlushPendingDrops(const std::string& groupId, const std::string& peerId);

    // 设备卡多选：点卡片切换；选中的那几台就是 Ctrl+V / 拖到空白的接收方
    struct SelectedTarget { std::string groupId; std::string peerId; };
    void ToggleDeviceSelected(const std::string& groupId, const std::string& peerId);
    bool IsDeviceSelected(const std::string& groupId, const std::string& peerId) const;
    // 一批文件按同一套规则分发：有选中 → 发选中的每台；没有选中但只有一台在线 → 发它；
    // 否则弹"选择接收方"（整批发给选中的那一台）。
    void DistributeFiles(const std::vector<std::string>& paths);

    // 命中：客户区坐标落在哪张设备卡上，返回 target 索引（-1=没命中）
    int HitTestDevice(double x, double y) const;

    // 删除收到的条目（文件或整个目录）：Windows 进回收站（可反悔），其他平台直接删。
    // 目录是递归删，调用方负责先让用户确认。
    static void DeleteInboxPath(const std::string& path);
    // 在系统文件管理器里定位到该条目（Windows = 打开所在目录并选中它）
    static void RevealInFileManager(const std::string& path);

    // 弹窗
    void ShowSettings();
    void HideSettings();
    void ShowPickTarget(const std::vector<std::string>& paths);
    void HidePickTarget();
    void ShowIncoming(const lopperelay::IncomingRequest& req);
    void HideIncoming();

    void SetTextById(const char* id, const std::string& value);
    bool HasClassById(const char* id, const char* className) const;
    void SetClassById(const char* id, const char* className, bool on);

    // 摘掉一批已挂载的元素，并清空句柄表
    static void RemoveAll(std::vector<ElementView>& views);
    static bool AnyValid(const std::vector<ElementView>& views);

    lopperelay::LoppeRelayGroups groups_;
    std::unique_ptr<lopperelay::transport::IMicSink> micOutput_;
    LaunchOptions       options_;
    IWindowHost*        windowHost_ = nullptr;
    std::vector<SelectedTarget> selectedTargets_;   // 设备卡多选（顺序无关）

    // 挂载出来的元素句柄，一棵顶层节点一个。
    // 必须用复数版接口拿全部：单数版只返回第一棵，remove() 也只摘第一棵。
    std::vector<ElementView> rowsView_;
    std::vector<ElementView> filePaneView_;
    std::vector<ElementView> clipView_;
    std::vector<ElementView> settingsGroupsView_;   // 设置页里的组列表
    std::vector<ElementView> pickListView_;         // 选接收方弹窗的设备行（每次显示前先清）
    std::vector<ElementView> pageSettingsView_;     // 设置页（独立 .lui）
    std::vector<ElementView> pagePickView_;         // 选接收方页（独立 .lui）
    std::vector<ElementView> pageIncomingView_;     // 收件确认页（独立 .lui）

    // 每块最近一次的 DSL：内容没变就不重建。
    std::string         lastRowsDsl_;
    std::string         lastFilePaneDsl_;
    long long           lastFilesProbeMs_ = 0;   // 文件目录轮询节流
    long long           lastDeviceProbeMs_ = 0;  // 设备带重绘节流（会话开/关没有回调通知）
    long long           searchBusyUntilMs_ = 0;  // "搜索中…"几时复原（0 = 没在忙）
    std::string         lastClipDsl_;
    std::string         streamTopKey_;
    int                 streamScrollResetFrames_ = 0;
    std::string         lastSettingsDsl_;

    // 左栏浏览：当前正在看的目录（默认=共享根），以及逐层浏览带来的两类行
    std::string              fileDir_;              // 空 = 还没定位，重建时落到共享根
    std::vector<std::string> inboxDirs_;            // 与 inbox-dir-N 对齐
    std::vector<std::string> inboxPaths_;           // 与 inbox-file-N 对齐（点击打开用）
    InboxContextMenu         ctxMenu_;              // 行右键菜单（静态面板 #ctxMenu）
    float                    pointerX_ = -1.0f;     // 最近一次指针位置（客户区坐标）
    float                    pointerY_ = -1.0f;
    // 右栏动态流当前的筛选
    lopperelay::StreamFilter streamFilter_ = lopperelay::StreamFilter::All;

    int                 listenerToken_ = 0;
    bool                syncOn_ = true;   // 界面上的剪贴板开关
    std::vector<std::string> pendingDrops_;  // 还没发出去的 --send 文件
    bool                dropsServed_ = false;
    std::string         uiPath_;
    std::string         uiRel_;

    // 当前待选/待确认的上下文（弹窗按钮回调用）
    std::vector<std::string> pickPaths_;   // 这一批待发的文件（一次拖入/粘贴可能多个）
    lopperelay::IncomingRequest incoming_;

    // 命中用的设备卡屏幕矩形快照（每次 RebuildRows 后刷新）
    struct DeviceHit { std::string groupId; std::string peerId; float x, y, w, h; };
    std::vector<DeviceHit> deviceHits_;
};

}  // namespace loppe
