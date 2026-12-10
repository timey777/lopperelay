#include "tray_icon.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <GLFW/glfw3.h>
#ifndef GLFW_EXPOSE_NATIVE_WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#endif
#include <GLFW/glfw3native.h>

namespace lopperelay {
namespace {

constexpr UINT kTrayMsg  = WM_APP + 1;
constexpr UINT_PTR kTraySubclassId = 0x4C52;  // 不能是 1：引擎 Window.cpp 占用
constexpr UINT kTrayId   = 1;                 // Shell 通知里的图标 id，与子类 id 无关
constexpr UINT kShowItem = 1;
constexpr UINT kExitItem = 2;

LRESULT CALLBACK TraySubclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                              UINT_PTR, DWORD_PTR ref)
{
    auto* self = reinterpret_cast<TrayIcon*>(ref);
    if (msg == kTrayMsg) {
        const UINT ev = LOWORD(lp);
        if (ev == WM_LBUTTONUP || ev == WM_LBUTTONDBLCLK) {
            self->fireOpen();
        } else if (ev == WM_RBUTTONUP) {
            POINT pt{};
            GetCursorPos(&pt);
            HMENU menu = CreatePopupMenu();
            if (menu) {
                AppendMenuW(menu, MF_STRING, kShowItem, L"显示窗口");
                AppendMenuW(menu, MF_STRING, kExitItem, L"退出");
                SetForegroundWindow(hwnd);
                const UINT cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                                  pt.x, pt.y, hwnd, nullptr);
                PostMessageW(hwnd, WM_NULL, 0, 0);
                DestroyMenu(menu);
                if (cmd == kShowItem) self->fireOpen();
                else if (cmd == kExitItem) self->fireExit();
            }
        }
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void SetTrayIcon(HWND hwnd, bool add, HICON icon)
{
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = hwnd;
    data.uID = kTrayId;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    data.uCallbackMessage = kTrayMsg;
    data.hIcon = icon;
    wcscpy_s(data.szTip, L"LoppeRelay");
    Shell_NotifyIconW(add ? NIM_ADD : NIM_DELETE, &data);
}

}  // namespace

// 私有回调入口：由友元子类化过程调用（见 .h 中 Callback 用法说明）。
TrayIcon::TrayIcon(GLFWwindow* window) : window_(window) {}

TrayIcon::~TrayIcon()
{
    hide();
}

void TrayIcon::attach(GLFWwindow* window, Callback onOpen, Callback onExit)
{
    hide();
    window_ = window;
    hwnd_ = nullptr;
#if defined(_WIN32)
    if (window_ != nullptr) hwnd_ = glfwGetWin32Window(window_);
#endif
    onOpen_ = std::move(onOpen);
    onExit_ = std::move(onExit);
}

void TrayIcon::show()
{
#if defined(_WIN32)
    if (installed_ || hwnd_ == nullptr) return;
    HWND hwnd = static_cast<HWND>(hwnd_);
    HICON icon = LoadIconW(GetModuleHandleW(nullptr), L"IDI_ICON1");
    if (icon == nullptr) icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    if (icon == nullptr) icon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
    // 子类化必须挂在图标创建之前：回调消息由 Shell 投给 hwnd。
    SetWindowSubclass(hwnd, TraySubclass, kTraySubclassId, reinterpret_cast<DWORD_PTR>(this));
    SetTrayIcon(hwnd, true, icon);
    installed_ = true;
#endif
}

void TrayIcon::hide()
{
    if (!installed_ || hwnd_ == nullptr) return;
#if defined(_WIN32)
    HWND hwnd = static_cast<HWND>(hwnd_);
    SetTrayIcon(hwnd, false, nullptr);
    RemoveWindowSubclass(hwnd, TraySubclass, kTraySubclassId);
#endif
    installed_ = false;
}

}  // namespace lopperelay

#else  // !_WIN32

namespace lopperelay {

TrayIcon::TrayIcon(GLFWwindow*) {}
TrayIcon::~TrayIcon() {}
void TrayIcon::attach(GLFWwindow*, Callback, Callback) {}
void TrayIcon::show() {}
void TrayIcon::hide() {}

}  // namespace lopperelay

#endif
