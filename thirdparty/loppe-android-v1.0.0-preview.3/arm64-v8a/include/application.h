/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

// Application.h
#pragma once

#include <memory>
#include <string>
#include <atomic>
#include <cstddef>
#include "loppe_export.h"
#include "engine/core/coordinate_types.h"
#include "engine/platform/pointer_ledger.h"
#include "engine/view_slot_manager.h"
#include "components/input/input_event.h"
struct GLFWwindow;

class Window;
class IDrawer;

struct ASTNode;

namespace loppe {
    class Scene;
    class Compositor;
    class ViewCoordinator;
    class Panel;
    class Input;
    class MainScene;
    class DisplayList;
    class RenderLoop;
    class Stage;
    class Renderer;
    class ITextRenderer;
}
class DocumentRuntime;
class LOPPE_API Application {
public:
    Application(std::string title,
    float winW,
    float winH);
    virtual ~Application();
    int run(int argc, char* argv[]);

    // 请求关闭窗口：主循环随之退出（供 --selftest 等自动退出）。
    void requestClose();

    // 窗口视图槽管理器：附加视图的注册/移除与窗口级操作的入口。
    loppe::ViewSlotManager& views();

    // ── 窗口级绘图资源（建附加文档 / 追加绘制用）── 仅在 run() 主循环期间有效。
    struct RenderServices {
        IDrawer* drawer = nullptr;                    // 2D 绘制入口（自绘叠层用）
        loppe::ITextRenderer* textRenderer = nullptr; // 文本测量/绘制（建文本栈用）
        loppe::Renderer* renderer = nullptr;          // 场景渲染入口（各槽共用）
    };
    RenderServices renderServices() const;

    // GLFW callback wrappers
    static void framebuffer_size_callback(GLFWwindow* window, int width, int height);
    static void mouse_button_callback(GLFWwindow* window, int button, int action, int mods);
    static void cursor_pos_callback(GLFWwindow* window, double xpos, double ypos);
    static void cursor_enter_callback(GLFWwindow* window, int entered);
    static void scroll_callback(GLFWwindow* window, double xoffset, double yoffset);
    static void key_callback(GLFWwindow* window, int key, int scancode, int action, int mods);
    static void char_callback(GLFWwindow* window, unsigned int codepoint);
    static void ime_preedit_callback(GLFWwindow* window, const char* utf8, int caretCp);
    static void window_focus_callback(GLFWwindow* window, int focused);
    static void window_content_scale_callback(GLFWwindow* window, float xscale, float yscale);
    static void drop_callback(GLFWwindow* window, int count, const char** paths);
    // Windows 原生指针：action = 1 按下 / 0 抬起 / -1 移动 / 2 取消
    static void pointer_callback(int pointerId, int action, double x, double y,
                                 loppe::InputSource source);

    // 以给定窗口坐标投递一次鼠标移动。
    static void deliverMouseMove(GLFWwindow* window, double xd, double yd);
    // 每帧调用一次：补齐漏投递的指针按下 / 抬起。
    void syncPointer();

private:
    static Application* s_instance;
    friend class loppe::RenderLoop;
    // non-copyable
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;
    std::string m_Title;
    float m_winW;
    float m_winH;
    float m_scaleX{ 1.0f };
    float m_scaleY{ 1.0f };

    loppe::PointerLedger m_pointerLedger;
    DocumentRuntime* g_documentRuntime;
    std::unique_ptr<class IGraphicsContext> m_graphicsContext;
    std::shared_ptr<ASTNode> m_ast;
    std::unique_ptr<loppe::Renderer> m_renderer;

    // 壳（第 0 个视图槽）的一整套：四件套引擎 + 文档运行时 + present 标志 + 合成器 + 协调器。
    struct ShellSlot;
    std::unique_ptr<ShellSlot> m_shell;

    std::unique_ptr<loppe::RenderLoop> m_renderLoop;

    bool m_pendingResize = false;
    bool m_closeRequested = false;
    loppe::ViewportSizeDp m_pendingViewportSize{ { 0.0f }, { 0.0f } };

    void applyViewport(const loppe::FramebufferSizePx& framebufferSize,
                       const loppe::ContentScale& contentScale);

    void syncViewportWithWindow();
    // 把当前焦点控件的插入点报给输入法（候选窗/组字窗据此贴住光标）。
    void syncImeCaretRect();

    bool tryApplyLiveResize();
    void presentFrame();

protected:
    std::atomic<bool>* m_pendingPresent = nullptr;

    std::unique_ptr<Window> m_window;

    // 取附加视图共用的 present 标志；仅 build() 之后、run() 主循环期间有效。
    std::atomic<bool>* pendingPresentFlag() const;

    // 视图槽管理器（与 views() 返回同一对象）。
    loppe::ViewSlotManager m_views;

    // 建窗前引擎向宿主询问的初始窗口状态（窗口尺寸的唯一来源）。
    struct StartupWindowState {
        int width = 0;          // 客户区宽（屏幕坐标）
        int height = 0;         // 客户区高
        bool maximized = false; // 创建即最大化
        bool visible = false;   // 默认隐藏：首帧画完由引擎显示
    };
    // 初始窗口状态：尺寸 / 是否最大化 / 初始是否可见。默认 = 构造函数的尺寸、不最大化、隐藏。
    // 覆写时窗口还没建，但 GLFW 已初始化（可以查显示器工作区）。**最大化窗口的还原尺寸也是这里给的**：
    // 返回的宽高就是用户点「还原」时回到的大小。
    virtual StartupWindowState startupWindow();

    virtual bool build(DocumentRuntime& runtime, loppe::Compositor& compositor, float width, float height);

    // 创建每帧渲染循环。默认返回内置实现；子类可覆写以叠加额外渲染（例如 Dear ImGui 属性检查器）。
    virtual std::unique_ptr<loppe::RenderLoop> createRenderLoop();

    // 暴露窗口句柄，便于叠加层初始化（例如 ImGui 需要 GLFWwindow*）。
    GLFWwindow* getWindowHandle() const;

    // 设置窗口图标：传 PNG 字节（一般来自 loppe-cli `embed` 生成的内嵌资源），在 build() 里调用。
    // 失败（不是 PNG / 窗口还没建）返回 false，窗口保持原图标。
    bool setWindowIcon(const void* pngData, std::size_t size);

    // 子类覆写以拦截/扩展窗口与输入事件；事件坐标为逻辑坐标(DIP)。
    // 鼠标两个钩子返回 true = 本次输入已被宿主消费，不再派发给场景；默认不消费。
    virtual bool onMouseButton(const loppe::MouseButtonEvent& e);
    virtual bool onMouseMove(const loppe::MouseMoveEvent& e);
    virtual void onMouseEnter(int entered);
    virtual void onScroll(const loppe::ScrollEvent& e);
    virtual void onKey(const loppe::KeyEvent& e);
    virtual void onChar(const loppe::CharEvent& e);
    // 输入法组字串变化（Text 为空 = 组字结束/取消）。默认空实现；需要自己画组字就覆写。
    virtual void onPreedit(const loppe::PreeditEvent& e);
    virtual void onFocusChanged(int focused);
    virtual void onContentScaleChanged(float xscale, float yscale);
    virtual void onFramebufferResized(int widthPx, int heightPx);
    // 文件拖进窗口：内核默认已注册 GLFW drop 回调，逐个路径调用本钩子。
    // 默认空实现；需要处理文件的应用覆写它。内核不解析文件、不改文档。
    virtual void onDropFiles(const std::string& path);
};