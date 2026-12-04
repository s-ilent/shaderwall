#pragma once
#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <stdexcept>
#include <iostream>
#include "version.h"
namespace swtray {
inline constexpr UINT callback = WM_APP + 17;
inline constexpr UINT pause_all = 1, reload = 2, retry = 3, edit = 4, startup = 5, quit = 6, first_monitor = 100;
struct Item {
    std::wstring name;
    bool paused = false;
};
class Tray {
    NOTIFYICONDATAW icon{};
    bool added = false, v4 = false, inMenu = false;

  public:
    bool dirty = true, allPaused = false, canEdit = false, canStartup = false, startupEnabled = false;
    unsigned action = 0;
    std::vector<Item> items;
    explicit Tray(HWND w) {
        icon.cbSize = sizeof icon;
        icon.hWnd = w;
        icon.uID = 1;
        icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        icon.uCallbackMessage = callback;
        icon.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(SW_ICON_TRAY_ID));
        if (!icon.hIcon) icon.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wcscpy_s(icon.szTip, L"ShaderWall");
    }
    ~Tray() {
        if (added) Shell_NotifyIconW(NIM_DELETE, &icon);
    }
    bool refresh() {
        if (!dirty) return added;
        dirty = false;
        added = Shell_NotifyIconW(NIM_ADD, &icon) != FALSE || Shell_NotifyIconW(NIM_MODIFY, &icon) != FALSE;
        if (added) {
            icon.uVersion = NOTIFYICON_VERSION_4;
            v4 = Shell_NotifyIconW(NIM_SETVERSION, &icon) != FALSE;
        }
        return added;
    }
    void menu(LPARAM lp) {
        UINT event = v4 ? LOWORD(lp) : static_cast<UINT>(lp);
        if (inMenu || (v4 ? (event != WM_CONTEXTMENU && event != NIN_KEYSELECT && event != NIN_SELECT) : (event != WM_RBUTTONUP && event != WM_LBUTTONUP))) return;
        // Only an explicit tray interaction may activate the menu owner.
        HMENU m = CreatePopupMenu();
        if (!m) return;
        inMenu = true;
        AppendMenuW(m, MF_STRING | (allPaused ? MF_CHECKED : 0), pause_all, L"Pause all wallpapers");
        if (!items.empty()) {
            HMENU sub = CreatePopupMenu();
            if (sub) {
                for (size_t i = 0; i < items.size(); ++i) {
                    auto label = items[i].name;
                    size_t pos = 0;
                    while ((pos = label.find(L'&', pos)) != std::wstring::npos) {
                        label.insert(pos, L"&");
                        pos += 2;
                    }
                    AppendMenuW(sub, MF_STRING | (items[i].paused ? MF_CHECKED : 0), first_monitor + static_cast<UINT>(i), label.c_str());
                }
                if (!AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), L"Pause individual monitor")) DestroyMenu(sub);
            }
        }
        AppendMenuW(m, MF_STRING, reload, L"Reload shaders");
        AppendMenuW(m, MF_STRING, retry, L"Retry unavailable monitors");
        AppendMenuW(m, MF_STRING | (canEdit ? 0 : MF_GRAYED), edit, L"Settings...");
        AppendMenuW(m, MF_STRING | (canStartup ? 0 : MF_GRAYED) | (startupEnabled ? MF_CHECKED : 0), startup, L"Start at sign-in");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, quit, L"Exit ShaderWall");
        POINT pt{};
        GetCursorPos(&pt);
        SetForegroundWindow(icon.hWnd);
        UINT result = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, icon.hWnd, nullptr);
        DestroyMenu(m);
        PostMessageW(icon.hWnd, WM_NULL, 0, 0);
        Shell_NotifyIconW(NIM_SETFOCUS, &icon);
        inMenu = false;
        if (result) action = result;
    }
};
inline constexpr wchar_t run_key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline constexpr wchar_t run_value[] = L"ShaderWall";
inline std::wstring registered_command() {
    DWORD bytes = 0;
    auto status = RegGetValueW(HKEY_CURRENT_USER, run_key, run_value, RRF_RT_REG_SZ, nullptr, nullptr, &bytes);
    if (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND) return {};
    if (status != ERROR_SUCCESS || bytes > 65536) throw std::runtime_error("Cannot read ShaderWall autostart entry");
    std::wstring value(bytes / sizeof(wchar_t), L'\0');
    status = RegGetValueW(HKEY_CURRENT_USER, run_key, run_value, RRF_RT_REG_SZ, nullptr, value.data(), &bytes);
    if (status != ERROR_SUCCESS) throw std::runtime_error("Cannot read ShaderWall autostart command");
    while (!value.empty() && value.back() == L'\0') value.pop_back();
    return value;
}
inline void set_startup(const std::wstring& cmd, bool enable) {
    HKEY key = nullptr;
    LSTATUS status = enable ? RegCreateKeyExW(HKEY_CURRENT_USER, run_key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) : RegOpenKeyExW(HKEY_CURRENT_USER, run_key, 0, KEY_SET_VALUE, &key);
    if (!enable && (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND)) return;
    if (status != ERROR_SUCCESS) throw std::runtime_error("Cannot open current-user Run key");
    status = enable ? RegSetValueExW(key, run_value, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()), static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t))) : RegDeleteValueW(key, run_value);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS && !(status == ERROR_FILE_NOT_FOUND && !enable)) throw std::runtime_error("Cannot update ShaderWall autostart entry");
}
}
