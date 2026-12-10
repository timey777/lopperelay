#include "autostart.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

namespace lopperelay {
namespace {

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"LoppeRelay";
constexpr wchar_t kPrefKey[] = L"Software\\LoppeRelay";
constexpr wchar_t kPrefValue[] = L"StartHidden";
constexpr wchar_t kHiddenFlag[] = L" --start-hidden";

std::wstring ExePath()
{
    wchar_t path[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return std::wstring();
    return std::wstring(path, n);
}

std::wstring RunCommand(bool hidden)
{
    const std::wstring path = ExePath();
    if (path.empty()) return std::wstring();
    return L"\"" + path + L"\"" + (hidden ? kHiddenFlag : L"");
}

std::wstring ReadRunValue()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return std::wstring();
    wchar_t buf[1024] = {};
    DWORD size = sizeof(buf) - sizeof(wchar_t);
    const LONG r = RegQueryValueExW(key, kRunValue, nullptr, nullptr,
                                    reinterpret_cast<BYTE*>(buf), &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS) return std::wstring();
    return std::wstring(buf);
}

bool WriteRunValue(const std::wstring& value)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return false;
    const LONG r = value.empty()
        ? RegDeleteValueW(key, kRunValue)
        : RegSetValueExW(key, kRunValue, 0, REG_SZ,
                         reinterpret_cast<const BYTE*>(value.c_str()),
                         static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

bool WritePrefKey(bool hidden)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kPrefKey, 0, nullptr, 0,
                        KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return false;
    const DWORD value = hidden ? 1 : 0;
    const LONG r = RegSetValueExW(key, kPrefValue, 0, REG_DWORD,
                                  reinterpret_cast<const BYTE*>(&value), sizeof(value));
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

}  // namespace

bool AutostartSupported() { return true; }

bool AutostartEnabled()
{
    const std::wstring path = ExePath();
    if (path.empty()) return false;
    const std::wstring quoted = L"\"" + path + L"\"";
    const std::wstring value = ReadRunValue();
    return value == quoted || value == quoted + kHiddenFlag;
}

bool SetAutostart(bool enabled)
{
    if (!enabled) return WriteRunValue(std::wstring());
    return WriteRunValue(RunCommand(AutostartHidden()));
}

bool AutostartHidden()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kPrefKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LONG r = RegQueryValueExW(key, kPrefValue, nullptr, nullptr,
                                    reinterpret_cast<BYTE*>(&value), &size);
    RegCloseKey(key);
    return r == ERROR_SUCCESS && value != 0;
}

bool SetAutostartHidden(bool hidden)
{
    if (!WritePrefKey(hidden)) return false;
    if (AutostartEnabled()) WriteRunValue(RunCommand(hidden));
    return true;
}

}  // namespace lopperelay

#else  // !_WIN32

namespace lopperelay {

bool AutostartSupported() { return false; }
bool AutostartEnabled() { return false; }
bool SetAutostart(bool) { return false; }
bool AutostartHidden() { return false; }
bool SetAutostartHidden(bool) { return false; }

}  // namespace lopperelay

#endif
