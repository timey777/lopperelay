#pragma once

#include <functional>
#include <memory>
#include <string>

#include "loppe.h"

#include "MainScene.h"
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
// 无边框之后系统不再提供标题栏和边框，所以窗口的三个动作要自己做：
//   拖动 / 缩放 → 把鼠标按下翻译成 WM_NCLBUTTONDOWN（交给系统走原生拖拽）
//   最小化 / 关闭 → 标题栏按钮，经 IWindowHost 回调到本类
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
        ApplyBorderless();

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
        });
    }

    // ── 鼠标：把客户区里的"边框 / 标题栏"翻译成系统级拖拽 ──
    void onMouseButton(const loppe::MouseButtonEvent& e) override
    {
        // 引擎的 UIEvent 不带坐标，右键菜单要贴着光标弹出 —— 趁派发前现取一次
        if (auto scene = scene_.lock()) {
            scene->setPointerDp(static_cast<float>(e.point.x.value),
                                static_cast<float>(e.point.y.value));
        }
#if defined(_WIN32)
        if (!win_) return;
        if (e.button == loppe::mouse_button::kLeft) {
            const double px = e.point.x.value;
            const double py = e.point.y.value;
            if (e.action == 1) {
                const int hit = HitTestChrome(px, py);
                // 双击标题栏 = 最大化/还原。
                // 必须在按下这一下自己判断：拖动走的是系统消息，第二次按下的抬起事件
                // 被系统接管了，等抬起再判永远判不到。
                if (hit == HTCAPTION && IsCaptionDoubleClick(px, py)) {
                    ToggleMaximizeWindow();
                    return;
                }
                if (hit != HTCLIENT) {
                    HWND hwnd = glfwGetWin32Window(win_);
                    if (hwnd) {
                        ReleaseCapture();
                        SendMessageW(hwnd, WM_NCLBUTTONDOWN, static_cast<WPARAM>(hit), 0);
                        return;   // 这一下交给系统，别再派发给控件
                    }
                }
            }
        }
#else
        // Linux：没有 WM 提供的标题栏可点，拖动只能自己做。
        // 这里不走 _NET_WM_MOVERESIZE（要多引一份 Xlib），直接用 GLFW 改窗口位置：
        // 光标一直压在窗口上，边动边挪，效果和系统拖拽一样（少了贴边吸附）。
        if (win_ && e.button == loppe::mouse_button::kLeft) {
            const double px = e.point.x.value;
            const double py = e.point.y.value;
            if (e.action == 1 && IsCaptionArea(px, py)) {
                if (IsCaptionDoubleClick(px, py)) {
                    ToggleMaximizeWindow();
                    return;
                }
                // 最大化时不给拖：像 Windows 那样"一拖就还原"要额外算还原后的落点，先不做
                if (!glfwGetWindowAttrib(win_, GLFW_MAXIMIZED)) BeginDrag(px, py);
            } else if (e.action == 0) {
                dragging_ = false;
            }
        }
#endif
        Application::onMouseButton(e);
    }

    // 拖动中：窗口跟着光标走。grab* 是按下时光标在客户区里的偏移，用它当锚点，
    // 窗口移动后本地坐标自己会变，不需要再做累加，也就不会漂。
    void onMouseMove(const loppe::MouseMoveEvent& e) override
    {
#if !defined(_WIN32)
        if (dragging_ && win_) {
            int wx = 0;
            int wy = 0;
            glfwGetWindowPos(win_, &wx, &wy);
            const double nx = static_cast<double>(wx) + e.point.x.value - grabX_;
            const double ny = static_cast<double>(wy) + e.point.y.value - grabY_;
            glfwSetWindowPos(win_, static_cast<int>(nx), static_cast<int>(ny));
            return;   // 拖动期间光标早就离开原来那个控件了，别再派发移动事件
        }
#endif
        Application::onMouseMove(e);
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
        // 退出时 LoppeRelayService::Stop() 要在主线程 join 剪贴板 / 发现 / accept / dial
        // 几个后台线程（最长约 400ms + 200ms + 200ms + 100ms），窗口会"卡一下"才消失。
        // 先把窗口隐藏掉：消失是瞬时的，清理在窗口看不见之后继续，用户感知不到等待。
        if (win_) glfwHideWindow(win_);
        requestClose();
    }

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

    // 顶栏可用作拖动的那一段：右侧窗口按钮 + 左侧"设置"按钮都让给控件，
    // 剩下的整条都能拖。豁免区按控件实测矩形取（TitlebarButtonSpans），
    // 不再写死坐标——写死的 [150,215] 在布局挪动后会把"设置"整个吞进拖拽区。
    bool IsCaptionArea(double x, double y) const
    {
        if (win_ == nullptr) return false;
        int w = 0;
        int h = 0;
        glfwGetWindowSize(win_, &w, &h);
        if (w <= 0 || h <= 0) return false;
        if (y >= kTitlebarHeight) return false;
        if (auto s = scene_.lock()) {
            for (const auto& span : s->TitlebarButtonSpans()) {
                if (x >= span.first && x <= span.first + span.second) return false;
            }
        }
        return true;
    }

    // Linux 拖动：按下时记下光标在客户区里的位置，移动时按它反推窗口该去哪儿。
    void BeginDrag(double x, double y)
    {
        dragging_ = true;
        grabX_ = x;
        grabY_ = y;
    }

#if defined(_WIN32)
    // 客户区坐标 → 系统命中码。顺序：四边缩放 > 标题栏拖动 > 客户区。
    int HitTestChrome(double x, double y) const
    {
        int w = 0, h = 0;
        glfwGetWindowSize(win_, &w, &h);
        if (w <= 0 || h <= 0) return HTCLIENT;

        const bool maximized = glfwGetWindowAttrib(win_, GLFW_MAXIMIZED) != 0;
        if (!maximized) {
            constexpr double kEdge = 5.0;
            const bool left = x < kEdge;
            const bool right = x > w - kEdge;
            const bool top = y < kEdge;
            const bool bottom = y > h - kEdge;
            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
        }

        // 标题栏：右侧给两个自绘窗口按钮留位（42×2 + 5×2 间距 + 10px 右内边距 = 104，
        // 留到 130 富余），其余整条都能拖。这段判定和 Linux 拖动共用 IsCaptionArea。
        if (IsCaptionArea(x, y)) return HTCAPTION;
        return HTCLIENT;
    }
#endif

    // 双击标题栏 = 最大化/还原。两个平台共用：必须在**按下**这一下判，
    // 拖动会把后续事件接管走，等抬起再判永远判不到。
    bool IsCaptionDoubleClick(double x, double y)
    {
        const double now = glfwGetTime();
        const bool same = (now - lastClickTime_) < 0.35
                          && (x - lastClickX_) < 6.0 && (x - lastClickX_) > -6.0
                          && (y - lastClickY_) < 6.0 && (y - lastClickY_) > -6.0;
        lastClickTime_ = now;
        lastClickX_ = x;
        lastClickY_ = y;
        return same;
    }

    static constexpr double kTitlebarHeight = 52.0;

    loppe::LaunchOptions options_;
    std::weak_ptr<loppe::AppMainScene> scene_;
    bool          checkOnly_ = false;
    GLFWwindow*   win_ = nullptr;
    double        lastClickTime_ = -10.0;
    double        lastClickX_ = 0.0;
    double        lastClickY_ = 0.0;

    // Linux 手动拖动（Windows 交给系统，不用这两个）
    bool          dragging_ = false;
    double        grabX_ = 0.0;
    double        grabY_ = 0.0;
};
