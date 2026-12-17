#pragma once
// ═══════════════════════════════════════════════════════════════════
// lopperelay_installer/driver_post.h — 安装器收尾步骤：静默安装随包虚拟麦克风驱动
//
// 在安装器进程内执行（安装器启动时已自行提权），直接把进度回传给向导：
//   report(0..100, 状态文案) → 进度页的「虚拟麦克风驱动」进度条与状态行
// 返回 0 = 已装或无需安装，3010 = 已安装、需要重启，其他 = 失败（err 填原因）。
//
// 驱动来源 www.vb-cable.com（VB-CABLE，donationware），安装程序随包放在
// <安装目录>/driver/VBCABLE_Setup_x64.exe；-i -h = 无界面安装。
// ═══════════════════════════════════════════════════════════════════

#include <functional>
#include <string>

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <mmdeviceapi.h>
#include <objbase.h>

#include <cmath>
#include <cstdio>

namespace loppe_install {

namespace driver_post_detail {

inline std::wstring Utf8ToWide(const std::string& s)
{
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

inline bool UseZh()
{
    wchar_t lang[32] = { 0 };
    if (GetEnvironmentVariableW(L"LOPPE_INSTALLER_LANG", lang, 32) > 0) {
        return _wcsnicmp(lang, L"zh", 2) == 0;
    }
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
}

inline bool IsProcessElevated()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation = {};
    DWORD size = sizeof(elevation);
    const bool ok = GetTokenInformation(token, TokenElevation, &elevation, size, &size)
                 && elevation.TokenIsElevated != 0;
    CloseHandle(token);
    return ok;
}

// MinGW 不导出这些符号，本地定义（与 lopperelay-desktop/src/mic_driver_win.cpp 一致）
inline const CLSID kClsEnumerator = {
    0xbcde0395, 0xe52f, 0x467c, { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e }
};
inline const IID kIidEnumerator = {
    0xa95664d2, 0x9614, 0x4f35, { 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6 }
};
inline const PROPERTYKEY kFriendlyName = {
    { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14
};

// 是否已存在 CABLE Input 渲染端点（已装过驱动就没必要再跑安装程序）
inline bool HasCableEndpoint()
{
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comInit = SUCCEEDED(hr);
    if (!comInit && hr != RPC_E_CHANGED_MODE) return false;

    bool found = false;
    IMMDeviceEnumerator* enumerator = nullptr;
    if (SUCCEEDED(CoCreateInstance(kClsEnumerator, nullptr, CLSCTX_ALL, kIidEnumerator,
                                   reinterpret_cast<void**>(&enumerator))) && enumerator) {
        IMMDeviceCollection* devices = nullptr;
        if (SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)) && devices) {
            UINT count = 0;
            devices->GetCount(&count);
            for (UINT i = 0; i < count && !found; ++i) {
                IMMDevice* device = nullptr;
                if (FAILED(devices->Item(i, &device)) || !device) continue;
                IPropertyStore* props = nullptr;
                if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) && props) {
                    PROPVARIANT name;
                    PropVariantInit(&name);
                    if (SUCCEEDED(props->GetValue(kFriendlyName, &name)) && name.pwszVal) {
                        std::wstring lower(name.pwszVal);
                        for (wchar_t& c : lower) if (c >= L'A' && c <= L'Z') c += 32;
                        found = lower.find(L"cable input") != std::wstring::npos;
                    }
                    PropVariantClear(&name);
                    props->Release();
                }
                device->Release();
            }
            devices->Release();
        }
        enumerator->Release();
    }
    if (comInit) CoUninitialize();
    return found;
}

// 驱动文件已落到 System32\drivers（安装程序跑完后会出现；用来判断进度与结果）
inline bool DriverFilePresent()
{
    wchar_t sysDir[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    static const wchar_t* kNames[] = {
        L"vbaudio_cable64_win7.sys", L"vbaudio_cable64_vista.sys", L"vbaudio_cable64_2003.sys",
    };
    for (const wchar_t* name : kNames) {
        std::wstring p(sysDir, n);
        p += L"\\drivers\\";
        p += name;
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    }
    return false;
}

inline bool ServiceRegistered()
{
    HKEY key = nullptr;
    const bool ok = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\VBAudioVACMME",
                                  0, KEY_READ, &key) == ERROR_SUCCESS;
    if (key) RegCloseKey(key);
    return ok;
}

}  // namespace driver_post_detail

// 安装随包 VB-CABLE 驱动；返回 0（无需安装/已装过）、3010（已装，需重启）、其他（失败）
inline int InstallBundledMicDriver(const std::string& installDir,
                                   const std::function<void(int, const std::string&)>& report,
                                   std::string* err)
{
    using namespace driver_post_detail;
    const bool zh = UseZh();
    auto say = [&](int pct, const char* z, const char* e) {
        if (report) report(pct, zh ? z : e);
    };

    say(0, "正在检查虚拟麦克风设备…", "Checking for a virtual microphone device…");
    if (HasCableEndpoint()) {
        say(100, "已检测到虚拟麦克风设备，无需重复安装", "Virtual microphone already present");
        return 0;
    }

    const std::wstring dir = Utf8ToWide(installDir);
    const std::wstring setup = dir + L"\\driver\\VBCABLE_Setup_x64.exe";
    if (GetFileAttributesW(setup.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (err) *err = zh ? "安装包里缺少 driver/VBCABLE_Setup_x64.exe"
                           : "driver/VBCABLE_Setup_x64.exe is missing from the package";
        return 1;
    }

    say(4, "正在准备驱动安装程序…", "Preparing the driver installer…");

    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.lpVerb = IsProcessElevated() ? L"open" : L"runas";
    info.lpFile = setup.c_str();
    info.lpParameters = L"-i -h";
    info.lpDirectory = dir.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info) || !info.hProcess) {
        const DWORD e = GetLastError();
        if (err) {
            *err = (zh ? "无法启动驱动安装程序（错误码 " : "cannot start the driver installer (error ")
                 + std::to_string(e) + ")";
        }
        return 1;
    }
    HANDLE proc = info.hProcess;

    // VB-CABLE 的 setup 没有进度输出：按耗时平滑推进（停在 94%），并结合驱动文件/服务
    // 注册情况切换阶段文案；进程退出后若驱动尚未落盘就继续轮询到注册完成（setup 可能
    // 派生别的进程，退出不等于装完），最后跳 100%。
    const ULONGLONG start = GetTickCount64();
    int lastPct = -1;
    std::string lastStatus;
    auto emit = [&](int pct, const std::string& status) {
        if (pct == lastPct && status == lastStatus) return;
        lastPct = pct;
        lastStatus = status;
        if (report) report(pct, status);
    };
    auto elapsedSec = [&]() {
        return static_cast<double>(GetTickCount64() - start) / 1000.0;
    };

    DWORD exitCode = 0;
    bool exited = false;
    for (;;) {
        const DWORD w = WaitForSingleObject(proc, 100);
        if (w == WAIT_OBJECT_0) {
            GetExitCodeProcess(proc, &exitCode);
            exited = true;
            break;
        }
        if (w == WAIT_FAILED) break;
        const double sec = elapsedSec();
        int pct = 8 + static_cast<int>(84.0 * (1.0 - std::exp(-sec / 4.5)));
        if (pct > 94) pct = 94;
        const bool registered = DriverFilePresent() || ServiceRegistered();
        std::string status;
        if (sec < 0.8) {
            status = zh ? "正在启动驱动安装程序…" : "Starting the driver installer…";
        } else if (registered) {
            status = zh ? "正在注册音频设备…" : "Registering the audio device…";
            if (pct < 80) pct = 80;
        } else if (sec > 10.0) {
            status = zh ? "正在等待 Windows 确认驱动安装（如有提示请选择“安装”）…"
                        : "Waiting for Windows to confirm the driver installation (choose Install if prompted)…";
        } else {
            status = zh ? "正在安装 VB-CABLE 虚拟音频设备…"
                        : "Installing the VB-CABLE virtual audio device…";
        }
        emit(pct, status);
    }
    CloseHandle(proc);

    if (!exited) {
        if (err) *err = zh ? "驱动安装程序没有正常结束" : "the driver installer did not finish";
        return 1;
    }

    // setup 退出后可能还有子进程在收尾：轮询到驱动文件/服务出现（最多 60 秒）
    bool registered = DriverFilePresent() || ServiceRegistered();
    const ULONGLONG afterExit = GetTickCount64();
    while (!registered && GetTickCount64() - afterExit < 60000) {
        const double waited = static_cast<double>(GetTickCount64() - afterExit) / 1000.0;
        emit(94 + static_cast<int>(4.0 * (1.0 - std::exp(-waited / 3.0))),
             zh ? "正在完成驱动安装…" : "Finishing the driver installation…");
        Sleep(150);
        registered = DriverFilePresent() || ServiceRegistered();
    }
    if (!registered) registered = HasCableEndpoint();

    const bool installed = registered || exitCode == 0;
    if (!installed) {
        if (err) {
            *err = (zh ? "驱动安装程序返回错误码 " : "the driver installer returned exit code ")
                 + std::to_string(exitCode);
        }
        return 1;
    }
    say(100, "虚拟麦克风驱动安装完成（重启后生效）",
        "Virtual microphone driver installed (takes effect after restart)");
    return 3010;   // ERROR_SUCCESS_REBOOT_REQUIRED：完成页显示「立即重启」勾选框
}

}  // namespace loppe_install

#else   // !_WIN32

namespace loppe_install {

inline int InstallBundledMicDriver(const std::string&,
                                   const std::function<void(int, const std::string&)>&,
                                   std::string*)
{
    return 0;   // 虚拟麦克风驱动只有 Windows 需要
}

}  // namespace loppe_install

#endif  // _WIN32
