#include "mic_driver.h"

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <mmdeviceapi.h>
#include <objbase.h>

#include <string>

namespace lopperelay {
namespace mic_driver {
namespace {

const CLSID kClsEnumerator = {
    0xbcde0395, 0xe52f, 0x467c, { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e }
};
const IID kIidEnumerator = {
    0xa95664d2, 0x9614, 0x4f35, { 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6 }
};
const PROPERTYKEY kFriendlyName = {
    { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14
};

const wchar_t* kSkipKey = L"Software\\LoppeRelay";
const wchar_t* kSkipValue = L"VbCableSkipped";

bool IsSkipped()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kSkipKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    DWORD value = 0, type = 0, size = sizeof(value);
    const bool skipped = RegQueryValueExW(key, kSkipValue, nullptr, &type,
                                          reinterpret_cast<BYTE*>(&value), &size) == ERROR_SUCCESS
                      && type == REG_DWORD && value != 0;
    RegCloseKey(key);
    return skipped;
}

void SetSkipped()
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kSkipKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr)
        != ERROR_SUCCESS) return;
    const DWORD value = 1;
    RegSetValueExW(key, kSkipValue, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
    RegCloseKey(key);
}

// 只认 VB-CABLE 自己的 "CABLE Input"：它对应一个随时可录的 "LoppeRelay Output" 虚拟麦克风（随包 INF 改的显示名），
// 不依赖别的软件在跑。VoiceMeeter 的输入端不算——它的输出要靠 Voicemeeter 混音台
// 正在运行且手动路由到 B1 才出声，没开混音台时写进去等于扔进黑洞。
bool HasCableDevice()
{
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comInit = SUCCEEDED(hr);
    if (!comInit && hr != RPC_E_CHANGED_MODE) return false;

    bool found = false;
    IMMDeviceEnumerator* enumerator = nullptr;
    if (SUCCEEDED(CoCreateInstance(kClsEnumerator, nullptr, CLSCTX_ALL,
                                   kIidEnumerator, reinterpret_cast<void**>(&enumerator))) && enumerator) {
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
                    bool isCable = false;
                    if (SUCCEEDED(props->GetValue(kFriendlyName, &name)) && name.pwszVal) {
                        std::wstring lower(name.pwszVal);
                        for (wchar_t& c : lower) if (c >= L'A' && c <= L'Z') c += 32;
                        isCable = lower.find(L"cable input") != std::wstring::npos;
                    }
                    if (isCable) found = true;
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

std::wstring ModuleDir()
{
    wchar_t path[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return std::wstring();
    std::wstring s(path, n);
    const std::size_t slash = s.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : s.substr(0, slash + 1);
}

bool IsProcessElevated()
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

bool RunSetup(std::string* error, bool quiet, bool* ran)
{
    const std::wstring setup = ModuleDir() + L"driver\\VBCABLE_Setup_x64.exe";
    if (GetFileAttributesW(setup.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (error) *error = "未找到随程序附带的 VB-CABLE 驱动包（driver 目录）";
        return false;
    }

    // 已在管理员进程里（安装向导提权后调起本程序）就直接起，不再套一层 runas /
    // 二次 UAC；从普通权限的应用首次启动兜底安装时才用 runas 提权。
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.lpVerb = IsProcessElevated() ? L"open" : L"runas";
    info.lpFile = setup.c_str();
    info.lpParameters = L"-i -h";
    info.nShow = SW_HIDE;

    if (!ShellExecuteExW(&info)) {
        if (error) *error = "无法提权启动驱动安装（用户可能取消了 UAC）";
        if (GetLastError() == ERROR_CANCELLED) SetSkipped();
        return false;
    }
    if (info.hProcess) {
        WaitForSingleObject(info.hProcess, INFINITE);
        CloseHandle(info.hProcess);
    }
    SetSkipped();
    if (ran) *ran = true;
    if (!quiet) {
        MessageBoxW(nullptr,
                    L"VB-CABLE 安装程序已结束。请重启电脑，然后在会议软件里把麦克风选为 "
                    L"\"LoppeRelay Output (VB-Audio Virtual Cable)\"。",
                    L"需要重启", MB_OK | MB_ICONINFORMATION);
    }
    return true;
}

bool DoInstall(std::string* error, bool ignoreSkip, bool quiet, bool* needsReboot)
{
    if (needsReboot) *needsReboot = false;
    if (HasCableDevice()) return true;
    if (!ignoreSkip && IsSkipped()) return false;
    bool ran = false;
    const bool ok = RunSetup(error, quiet, &ran);
    if (ok && ran && needsReboot) *needsReboot = true;
    return ok;
}

}  // namespace

bool EnsureInstalled(std::string* error)
{
    return DoInstall(error, false, false, nullptr);
}

bool InstallNow(std::string* error, bool quiet, bool* needsReboot)
{
    return DoInstall(error, true, quiet, needsReboot);
}

}  // namespace mic_driver
}  // namespace lopperelay

#endif  // _WIN32
