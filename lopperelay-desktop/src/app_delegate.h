#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "loppe.h"

#include "MainScene.h"
#include "autostart.h"
#include "borderless_window_chrome.h"
#include "tray_icon.h"
#include "embed_assets.h"   // loppe-cli 按 build.lpj 的 `embed` 生成（内嵌资源）

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#endif

#include <GLFW/glfw3.h>

#if defined(_WIN32)
#  include <windows.h>
#  include <dwmapi.h>
#  ifndef GLFW_EXPOSE_NATIVE_WIN32
#    define GLFW_EXPOSE_NATIVE_WIN32
#  endif
#  include <GLFW/glfw3native.h>
#endif

// 每帧一次的"场景心跳"。
//
// 为什么不挂在 Scene::render 里：那是"要画才来"——空闲时引擎一帧都不调它，收件目录
// 变了也就没人扫（实测：开着窗不动，外部写进目录的文件永远不出现）。
// RenderLoop 是引擎给宿主留的每帧位置，帧帧都到；场景还没建好时是空指针，天然安全。
class LoppeRelayRenderLoop : public loppe::DefaultRenderLoop
{
public:
    LoppeRelayRenderLoop(Application& app, std::function<void()> tick)
        : loppe::DefaultRenderLoop(app), tick_(std::move(tick)) {}

protected:
    void onFrameBegin() override
    {
        loppe::DefaultRenderLoop::onFrameBegin();
        if (tick_) tick_();
    }

private:
    std::function<void()> tick_;
};

// 应用外壳：开无边框窗口 + 装场景。
//
// 无边框之后系统不再提供标题栏和边框，所以窗口的三个动作要自己做。它们的判断和处理
// 都在本工程的装饰层（src/borderless_window_chrome.h）里，不在引擎里：
//   拖动   → 标题栏区域里按下 → 翻成系统拖动（Windows）/ 自己搬窗口（Linux）
//   缩放   → 窗口最外那圈 → 算矩形、钳最小尺寸、换光标
//   双击   → 0.35s / 6dp，最大化或还原
// 本类只报**数据**：最小尺寸、顶栏多高、哪几个矩形让给按钮。
// 最小化 / 关闭两个按钮走 IWindowHost 回调到本类。
//
// 引擎那边只负责输入链本身：按下必抓捕获、抬起只放自己的、物理状态随时可查、
// 丢了事件能自愈。与边框无关，任何宿主都受益 —— 这轮"移出窗外抬起失效"就是那条链的 bug。
class AppDelegate : public Application, public loppe::IWindowHost
{
public:
    // checkOnly：装完场景立刻请求关闭，用于 `--check`（验证 .lui 能不能解析）。
    // 注意解析器要在 run() 之后才可用（引擎初始化在 run 里），所以不能绕开窗口做检查。
    AppDelegate(std::string title, int winW, int winH, bool checkOnly = false,
                loppe::LaunchOptions options = loppe::LaunchOptions())
        : Application(std::move(title), static_cast<float>(winW), static_cast<float>(winH))
        , options_(std::move(options))
        , checkOnly_(checkOnly)
        , pendingHide_(options_.startHidden)
    {
        // 资源根：默认 = exe 所在目录（ui/main.lui 按它找）
        ResourceManager::getInstance().setResourceRoot(FileSystem::getPath(""));
        // 系统字体（Windows/Linux 自动找；找不到不影响启动，可自行 loadFont）
        ResourceManager::getInstance().loadSystemDefaultFont("Helvetica", 14.0f);
    }

    bool build(DocumentRuntime& runtime, loppe::Compositor& compositor, float width, float height) override
    {
        (void)compositor;
        (void)width;
        (void)height;
        loppe::Logger::setEnabled(true);

        // 窗口图标：把内嵌的 icon.png 交给引擎（解码 / 缩放 / 交给平台都在引擎里；
        // 单文件 exe 旁边没有 png 时图标也对）
        if (const loppe_embed::Asset* icon = loppe_embed::Find("src/icon.png"))
            setWindowIcon(icon->data, icon->size);

        win_ = getWindowHandle();
        if (win_) {
            // 无边框窗口的装饰（src/borderless_window_chrome.h）：热区、DPI、最大化排除、
            // 光标形状、拖动、双击全在这里。宿主只报数据：最小尺寸、顶栏高度、哪几个
            // 矩形让给按钮；另外把「这点归不归控件」的问询接回场景。
            chrome_.attach(win_);
            chrome_.setMinSize(kMinWidth, kMinHeight);
            chrome_.setCaption(kTitlebarHeight, [this](std::vector<lopperelay::WindowChromeRect>& out) {
                // 顶栏上的按钮实测矩形（随布局变，所以每次现拉）。只拿它判"这点在不在
                // 按钮上"，不关心哪个按钮、也不代点。
                if (auto scene = scene_.lock()) {
                    for (const auto& span : scene->TitlebarButtonSpans())
                        out.push_back({ span.first, 0.0, span.second, kTitlebarHeight });
                }
            });
            // 边缘那圈要能让给贴边滚动条：问场景「这个像素被 overlay 独占了吗」。
            // 走的是它派发鼠标的同一条命中路径，所以「能拖」和「归控件」永远是同一块像素。
            chrome_.bindPointerClaimer([this](float x, float y) {
                auto scene = scene_.lock();
                if (!scene) return false;
                return scene->claimsOverlayPointerAt(
                    loppe::LogicalPointDp{ { x }, { y } });
            });
        }
        ApplyBorderless();

        if (!checkOnly_) {
            tray_.attach(win_,
                [this] { ShowWindow(); },
                [this] { ExitApp(); });
            tray_.show();
        }

        // replaceScene 会调场景的 setup()（界面由场景自己装载，与 UI 内核同一套写法）
        auto scene = std::make_shared<loppe::AppMainScene>(runtime);
        if (scene) {
            scene->setWindowHost(this);   // 标题栏按钮 → 本类
            scene->setLaunchOptions(options_);  // 设备名 / 口令 / 端口（命令行可改）
            scene_ = scene;
            loppe::Stage::getInstance().replaceScene(scene);
        }

        if (checkOnly_) requestClose();
        return true;
    }

    // 每帧回调里现取场景：createRenderLoop 早于 build()，那时场景还没装进来
    std::unique_ptr<loppe::RenderLoop> createRenderLoop() override
    {
        return std::make_unique<LoppeRelayRenderLoop>(*this, [this] {
            if (auto scene = scene_.lock()) scene->TickFiles();
            if (pendingHide_ && ++shownFrames_ >= 2 && win_) {
                pendingHide_ = false;
                glfwHideWindow(win_);
            }
        });
    }

    // 鼠标：装饰层先看（标题栏拖动 / 边缘缩放 / 双击），它吃掉的不进场景 —— 窗口在动，
    // 这一次输入按控件坐标算已经没有意义。其余照常交给基类。
    bool onMouseButton(const loppe::MouseButtonEvent& e) override
    {
        // 引擎的 UIEvent 不带坐标，右键菜单要贴着光标弹出 —— 趁派发前现取一次
        if (auto scene = scene_.lock()) {
            scene->setPointerDp(static_cast<float>(e.point.x.value),
                                static_cast<float>(e.point.y.value));
        }
        if (chrome_.onMouseButton(e)) return true;
        return Application::onMouseButton(e);
    }

    bool onMouseMove(const loppe::MouseMoveEvent& e) override
    {
        // 缩放/拖动进行中：窗口在动，光标和原控件早不是一回事，吃掉落，别再派发。
        if (chrome_.onMouseMove(e)) return true;
        return Application::onMouseMove(e);
    }

    // 失焦：结束进行中的缩放/拖动（之后不会再有抬起送进来）。
    void onFocusChanged(int focused) override
    {
        if (focused == 0) chrome_.cancel();
        Application::onFocusChanged(focused);
    }

    // 文件拖进窗口：内核已默认注册 drop 回调，逐个路径调到这里。
    // GLFW 的 drop 回调不给落点，但触发瞬间光标就在落点上——现取一次坐标，
    // 场景据此判断"拖到哪张设备卡"（命中就直发）还是"拖到空白"（弹选择框）。
    void onDropFiles(const std::string& path) override
    {
        double x = -1.0, y = -1.0;
        if (win_) {
            glfwGetCursorPos(win_, &x, &y);  // 窗口客户区坐标
        }
        if (auto scene = scene_.lock()) scene->onFileDropped(path, x, y);
    }

    // Ctrl+V：剪贴板里是文件就按"和拖入一样"的规则发出去。
    // 只在按下那一下处理（action == GLFW_PRESS）；输入框里粘贴文字不受影响——
    // 剪贴板不是文件列表时场景里什么都不做。
    void onKey(const loppe::KeyEvent& e) override
    {
        Application::onKey(e);
        if (e.action == GLFW_PRESS && (e.mods & GLFW_MOD_CONTROL) && e.key == GLFW_KEY_V) {
            if (auto scene = scene_.lock()) scene->PasteFilesFromClipboard();
        }
    }

    // ── IWindowHost：标题栏按钮 ──
    void MinimizeWindow() override
    {
        if (win_) glfwIconifyWindow(win_);
    }

    void ToggleMaximizeWindow() override
    {
        if (!win_) return;
        if (glfwGetWindowAttrib(win_, GLFW_MAXIMIZED)) glfwRestoreWindow(win_);
        else glfwMaximizeWindow(win_);
    }

    void CloseWindow() override
    {
        // × = 隐藏窗口：进程继续收发；托盘图标本就常驻，退出走托盘菜单。
        if (win_) glfwHideWindow(win_);
    }

    void ShowWindow() override
    {
        if (!win_) return;
        glfwShowWindow(win_);
        if (glfwGetWindowAttrib(win_, GLFW_ICONIFIED)) glfwRestoreWindow(win_);
        glfwFocusWindow(win_);
        loppe::requestWindowPaint();
    }

    void ExitApp() override
    {
        // 退出时 LoppeRelayService::Stop() 要在主线程 join 剪贴板 / 发现 / accept / dial
        // 几个后台线程（最长约 400ms + 200ms + 200ms + 100ms），窗口会"卡一下"才消失。
        // 先把窗口隐藏掉：消失是瞬时的，清理在窗口看不见之后继续，用户感知不到等待。
        tray_.hide();
        if (win_) glfwHideWindow(win_);
        requestClose();
    }

    bool AutostartSupported() const override { return lopperelay::AutostartSupported(); }
    bool AutostartEnabled() const override { return lopperelay::AutostartEnabled(); }
    bool SetAutostart(bool enabled) override { return lopperelay::SetAutostart(enabled); }
    bool AutostartHidden() const override { return lopperelay::AutostartHidden(); }
    bool SetAutostartHidden(bool hidden) override { return lopperelay::SetAutostartHidden(hidden); }

private:
    // 去系统边框（两个平台都做）。Windows 额外让 Win11 给圆角（老系统上这个调用会失败，无害）
    void ApplyBorderless()
    {
        if (!win_) return;

        // 这一句本身跨平台：X11 走 _MOTIF_WM_HINTS，窗口管理器把标题栏和边框都收掉。
        glfwSetWindowAttrib(win_, GLFW_DECORATED, GLFW_FALSE);

#if defined(_WIN32)
        HWND hwnd = glfwGetWin32Window(win_);
        if (hwnd) {
            const DWORD round = 2;   // DWMWCP_ROUND
            DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */,
                                  &round, sizeof(round));
        }
#endif

        // 无边框窗口不会自动居中（也没法靠系统记住位置），自己摆到屏幕中间
        if (GLFWmonitor* mon = glfwGetPrimaryMonitor()) {
            int mx = 0, my = 0, mw = 0, mh = 0;
            glfwGetMonitorWorkarea(mon, &mx, &my, &mw, &mh);
            int ww = 0, wh = 0;
            glfwGetWindowSize(win_, &ww, &wh);
            if (mw > 0 && mh > 0) {
                glfwSetWindowPos(win_, mx + (mw - ww) / 2, my + (mh - wh) / 2);
            }
        }
    }

    // 顶栏高度（dp）。这一条是设计稿数据，引擎拿它判「这一点算不算标题栏」。
    static constexpr double kTitlebarHeight = 52.0;

    loppe::LaunchOptions options_;
    std::weak_ptr<loppe::AppMainScene> scene_;
    bool          checkOnly_ = false;
    bool          pendingHide_ = false;
    int           shownFrames_ = 0;
    GLFWwindow*   win_ = nullptr;

    // 产品策略：最小窗口尺寸（引擎只按传进去的数值钳制，不猜业务）。
    static constexpr int kMinWidth  = 720;
    static constexpr int kMinHeight = 480;

    // 无边框窗口装饰（标题栏拖动 / 双击最大化 / 边缘缩放 / 光标）：本工程的定制件，
    // 不属于引擎 —— 引擎只负责输入链本身（捕获与指针状态的真值）
    lopperelay::BorderlessWindowChrome chrome_;
    lopperelay::TrayIcon           tray_;
};

