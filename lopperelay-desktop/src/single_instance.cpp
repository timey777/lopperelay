#include "single_instance.h"

#if defined(_WIN32)
#include <windows.h>

#include <string>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <cstdlib>
#include <string>
#endif

namespace app {
namespace {

#if defined(_WIN32)
// Local\ = 当前登录会话：多用户同时登录（RDP / 快速切换）时各跑一个，互不干扰。
// 换成 Global\ 会让"切到另一个用户"也开不了。
const wchar_t kMutexPrefix[] = L"Local\\LoppeRelay.SingleInstance.";
HANDLE g_mutex = nullptr;
#else
int g_fd = -1;
#endif

}  // namespace

bool AcquireSingleInstance(int port)
{
#if defined(_WIN32)
    if (g_mutex != nullptr) return true;   // 已经拿过

    // 端口进名字：同端口才是真打架（抢配置 / 抢监听 / 两个同身份抢同一张设备卡）
    std::wstring name = kMutexPrefix;
    name += std::to_wstring(port);

    ::SetLastError(0);   // 别让上一次调用的错误码冒充"已存在"
    HANDLE mutex = ::CreateMutexW(nullptr, TRUE, name.c_str());
    if (mutex == nullptr) {
        // 建不出来（沙箱/权限）就不要拦人：宁可多开一个，也别让程序根本起不来
        return true;
    }
    if (::GetLastError() == ERROR_ALREADY_EXISTS) {
        // 已有实例：把它的窗口提上来（最小化过就还原），让"再点一次图标"有反应
        if (HWND window = ::FindWindowW(nullptr, L"LoppeRelay")) {
            if (::IsIconic(window)) ::ShowWindow(window, SW_RESTORE);
            ::SetForegroundWindow(window);
        }
        ::CloseHandle(mutex);
        return false;
    }
    g_mutex = mutex;
    return true;
#else
    if (g_fd >= 0) return true;

    const char* runtimeDir = std::getenv("XDG_RUNTIME_DIR");
    const std::string dir = (runtimeDir != nullptr && runtimeDir[0] != '\0')
                                ? std::string(runtimeDir) : std::string("/tmp");
    const std::string path = dir + "/lopperelay-" + std::to_string(port) + ".lock";

    const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return true;   // 打不开锁文件也别拦人（同上）

    // LOCK_NB：拿不到立刻返回，不在这里等——调用方要的是"能不能开窗口"的答案
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return false;
    }
    g_fd = fd;
    return true;
#endif
}

void ReleaseSingleInstance()
{
#if defined(_WIN32)
    if (g_mutex != nullptr) {
        ::CloseHandle(g_mutex);
        g_mutex = nullptr;
    }
#else
    if (g_fd >= 0) {
        ::close(g_fd);   // 关文件即释放 flock；进程崩溃时内核也会收回
        g_fd = -1;
    }
#endif
}

}  // namespace app
