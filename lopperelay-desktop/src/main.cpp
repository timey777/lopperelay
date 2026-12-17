#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <string>
#include <typeinfo>
#include <vector>

#include "app_delegate.h"
#include "engine_clipboard.h"   // 剪贴板接到引擎（三端统一，文本 + 文件）
#include "mic_driver.h"
#include "single_instance.h"
#include "lopperelay_core.h"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <shellapi.h>
#endif

namespace {

#if defined(_WIN32)
// Windows 的 argv 是 ANSI（中文系统上是 GBK），界面和界面文本都是 UTF-8，
// 直接拿过来中文会变方块。这里走宽字符命令行，逐条转成 UTF-8。
std::vector<std::string> Utf8Args()
{
    std::vector<std::string> args;
    int count = 0;
    LPWSTR* wide = ::CommandLineToArgvW(::GetCommandLineW(), &count);
    if (wide == nullptr) return args;

    for (int i = 0; i < count; ++i) {
        const int len = ::WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        std::string s;
        if (len > 1) {
            s.resize(static_cast<std::size_t>(len - 1));
            ::WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, &s[0], len, nullptr, nullptr);
        }
        args.push_back(s);
    }
    ::LocalFree(wide);
    return args;
}
#else
std::vector<std::string> Utf8Args(int argc, char* argv[])
{
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) args.push_back(argv[i]);
    return args;
}
#endif

// --name=笔记本  --password=xxx  --port=47811  --group=239.255.42.99  --demo
// --start-hidden        启动后隐藏窗口只留托盘（开机自启静默用，手点不加）
// --inbox=D:/收件箱     收件目录（默认 用户目录/Downloads/LoppeRelay）
// --send=D:/a.pdf       启动后等第一台设备认证完成就把这个文件发过去（可重复，测试用）
loppe::LaunchOptions ParseOptions(const std::vector<std::string>& args)
{
    loppe::LaunchOptions options;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& arg = args[i];
        auto value = [&arg](const char* key) {
            const std::string prefix = std::string(key) + "=";
            return arg.compare(0, prefix.size(), prefix) == 0 ? arg.substr(prefix.size())
                                                             : std::string();
        };
        if (arg == "--demo") {
            options.demo = true;
        } else if (arg == "--start-hidden") {
            options.startHidden = true;
        } else if (!value("--name").empty()) {
            options.deviceName = value("--name");
        } else if (!value("--password").empty()) {
            options.password = value("--password");
        } else if (!value("--group").empty()) {
            options.group = value("--group");
        } else if (!value("--port").empty()) {
            options.port = std::atoi(value("--port").c_str());
        } else if (!value("--inbox").empty()) {
            options.inboxDir = value("--inbox");
        } else if (!value("--send").empty()) {
            options.dropFiles.push_back(value("--send"));
        }
    }
    return options;
}

// 崩溃兜底：未捕获的异常最终走到 std::terminate，默认出口直接 abort，事件日志里
// 只剩 ucrtbase 的 0xc0000409，看不出是哪抛的。这里把异常类型名和 what() 落到
// exe 旁边，再照常 abort —— 保留原来的 BEX64 事件，符号排查仍然可用。
void InstallTerminateHandler()
{
    std::set_terminate([] {
        std::string type = "<no current exception>";
        std::string what;
        if (std::exception_ptr ep = std::current_exception()) {
            // std::exception 有虚析构，typeid(e) 拿到的是动态类型（MSVC 输出修饰名，
            // 事后可以再 demangle）；exception_ptr 本身没有可移植的 operator*。
            try {
                std::rethrow_exception(ep);
            } catch (const std::exception& e) {
                type = typeid(e).name();
                try { what = e.what(); } catch (...) { what = "<what() threw>"; }
            } catch (...) {
                type = "<non-std exception>";
                what = "<no std::what()>";
            }
        }

        std::time_t now = std::time(nullptr);
        std::tm local = {};
#if defined(_WIN32)
        ::localtime_s(&local, &now);
#else
        ::localtime_r(&now, &local);
#endif
        char stamp[32] = {};
        std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local);

#if defined(_WIN32)
        wchar_t modulePath[MAX_PATH] = {};
        const DWORD len = ::GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
        std::wstring logPath;
        if (len > 0 && len < MAX_PATH) {
            logPath.assign(modulePath, len);
            const std::wstring::size_type slash = logPath.find_last_of(L"\\/");
            logPath.resize(slash == std::wstring::npos ? 0 : slash + 1);
        }
        logPath += L"loppe-relay-crash.log";
        FILE* file = nullptr;
        if (::_wfopen_s(&file, logPath.c_str(), L"a") == 0 && file != nullptr) {
#else
        FILE* file = std::fopen("loppe-relay-crash.log", "a");
        if (file != nullptr) {
#endif
            std::fprintf(file, "[%s] std::terminate\n", stamp);
            std::fprintf(file, "  type: %s\n", type.c_str());
            std::fprintf(file, "  what: %s\n", what.c_str());
            std::fflush(file);
            std::fclose(file);
        }
        // terminate handler 不允许返回；abort 保留原来的 BEX64 事件供 WER 收集。
        std::abort();
    });
}

}  // namespace

int main(int argc, char* argv[])
{
    InstallTerminateHandler();
    // core 的剪贴板换成引擎实现（Windows = CF_HDROP，Linux = X11 selection）。
    // 必须在第一次创建服务（InitDefault → ClipboardSync）之前。
    InstallEngineClipboard();
#if defined(_WIN32)
    const std::vector<std::string> args = Utf8Args();
#else
    const std::vector<std::string> args = Utf8Args(argc, argv);
#endif
    const std::string first = args.size() > 1 ? args[1] : std::string();

    // 自检：不开窗口，验证 SHA-256 / HMAC / PBKDF2、身份派生、广播包编解码。
    //   lopperelay_desktop.exe --selftest
    if (first == "--selftest") {
        std::string report;
        if (!lopperelay::RunSelfTest(&report)) {
            std::printf("[selftest] FAIL\n%s\n", report.c_str());
            return 1;
        }
        const lopperelay::Identity id = lopperelay::Identity::FromPassword("lopperelay-demo-2026");
        std::printf("[selftest] OK\n");
        std::printf("[identity] tag=%s  fingerprint=%s\n",
                    id.tag().c_str(), id.fingerprint().c_str());
        return 0;
    }

    // 吞吐基准：不开窗口，量一遍加密 / 哈希 / 回环字节流各多快（排查"传得慢"用）
    //   lopperelay_desktop.exe --bench
    if (first == "--bench") {
        std::printf("%s\n", lopperelay::RunBenchmark().c_str());
        return 0;
    }

    // 手动重装虚拟麦克风驱动（跳过"已忽略"记忆，强制弹 UAC）
    //   LoppeRelay.exe --install-mic-driver [--quiet]
    // --quiet：安装向导收尾时调用——不弹提示框；退出码 3010 = 驱动已装但需重启，
    // 向导完成页据此显示「立即重启」。
    if (first == "--install-mic-driver") {
        bool quiet = false;
        for (const std::string& a : args) if (a == "--quiet") quiet = true;
        std::string err;
        bool needsReboot = false;
        const bool ok = lopperelay::mic_driver::InstallNow(&err, quiet, &needsReboot);
        if (!quiet) {
            std::printf("[mic-driver] %s\n",
                        ok ? (needsReboot ? "已安装，重启电脑后生效" : "已装或无需安装") : err.c_str());
        }
        if (ok && needsReboot) return 3010;   // ERROR_SUCCESS_REBOOT_REQUIRED
        return ok ? 0 : 1;
    }

    // 界面自检：开窗、装场景、立刻退出，只为看 .lui 能不能解析。
    //   lopperelay_desktop.exe --check
    // 解析器依赖 run() 里的引擎初始化，所以这里不能像 --selftest 那样完全无头。
    const bool checkOnly = (first == "--check");

    const loppe::LaunchOptions options = ParseOptions(args);

    // 单实例：同一发现端口只允许开一个窗口进程。两个实例会抢同一份 device.cfg/groups.cfg、
    // 抢同一个 UDP/TCP 端口，还会向对端宣告同一个身份 —— 对端看到两台"同名不同端口"的设备
    // 反复抢占，现象是设备卡片闪烁、传文件传到一半断掉。
    // 名字里带端口：README 的"同机开两个进程互测"用不同 --port，仍然可以并存。
    // 自检/基准/界面检查是开发工具，不拦（要能在程序开着的时候单独跑）。
    if (!checkOnly && !app::AcquireSingleInstance(options.port)) {
        std::fprintf(stderr, "[lopperelay] 已经有一个实例在运行（端口 %d）\n", options.port);
        return 0;
    }

    // Windows：首次启动若没装虚拟音频驱动，提权静默装上（装过或用户忽略过就不再弹）。
    // 必须在建窗前、主线程做：ShellExecuteEx(runas) + 等待 + 重启提示都是模态的。
    if (!checkOnly) {
        std::string driverErr;
        lopperelay::mic_driver::EnsureInstalled(&driverErr);
    }

    // 渲染后端：默认 OpenGL（显卡驱动）。build.lpj 的 define 里加上 LOPPE_RENDER_CPU
    // 就编成纯 CPU 渲染（不加载显卡驱动，内存小很多；详见 README「渲染后端」）。
    // 必须在 run() 之前设：建窗时就要知道用不用 GL。
#if defined(LOPPE_RENDER_CPU)
    SetRenderBackend(RenderBackend::Cpu);
#endif

    // 窗口尺寸对齐设计稿（1120×720）；无边框，标题栏由 ui/main.lui 自绘
    AppDelegate app("LoppeRelay", 1120, 720, checkOnly, options);
    return app.run(argc, argv);
}
