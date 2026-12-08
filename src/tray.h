#pragma once
#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <stdexcept>
#include <iostream>
#include "version.h"
#include "native_text_win.h"
namespace swtray {
inline constexpr UINT callback = WM_APP + 17;
// Cycling controls are deliberately separate ids from the rendering pause, because
// pausing rotation and pausing a display's output are different intents.
inline constexpr UINT pause_all = 1, reload = 2, retry = 3, edit = 4, startup = 5, quit = 6, previous = 7, next = 8, pause_cycling = 9, first_monitor = 100, first_playlist = 200, playlist_stride = 3;
static_assert(first_monitor + 16 <= first_playlist);
enum class Interaction { Ignore,
    Activate,
    Context };
inline Interaction interaction(bool v4, LPARAM lp) noexcept {
    const UINT event = v4 ? LOWORD(lp) : static_cast<UINT>(lp);
    if (v4 ? (event == NIN_SELECT || event == NIN_KEYSELECT) : event == WM_LBUTTONUP) return Interaction::Activate;
    if (v4 ? event == WM_CONTEXTMENU : event == WM_RBUTTONUP) return Interaction::Context;
    return Interaction::Ignore;
}
inline std::wstring registered_command();
struct Item {
    std::wstring name;
    bool paused = false;
    bool hasPlaylist = false, canNext = false, canPrevious = false, cyclingPaused = false;
};
class Tray {
    NOTIFYICONDATAW icon{};
    bool added = false, v4 = false, inMenu = false;

  public:
    bool dirty = true, allPaused = false, canEdit = false, canStartup = false, startupEnabled = false, canRetry = false;
    // Cycling is only offered when some display actually has more than one
    // eligible entry, so a fixed wallpaper never grows controls it cannot use.
    bool canCycle = false, cyclingPaused = false;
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
        wcscpy_s(icon.szTip, swnative::text(swnative::IDS_TRAY_TOOLTIP).c_str());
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
    // The caller owns the menu; tests can inspect it without displaying it.
    HMENU create_menu() const {
        HMENU m = CreatePopupMenu();
        if (!m) return nullptr;
        AppendMenuW(m, MF_STRING | (allPaused ? MF_CHECKED : 0), pause_all, swnative::text(swnative::IDS_TRAY_PAUSE_ALL).c_str());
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
                if (!AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), swnative::text(swnative::IDS_TRAY_PAUSE_DISPLAY).c_str())) DestroyMenu(sub);
            }
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, reload, swnative::text(swnative::IDS_TRAY_RELOAD).c_str());
        AppendMenuW(m, MF_STRING | (canRetry ? 0 : MF_GRAYED), retry, swnative::text(swnative::IDS_TRAY_RETRY).c_str());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        // Rotation controls sit apart from the pause commands above so cycling and
        // rendering pause are never confused for one another.
        AppendMenuW(m, MF_STRING | (canCycle ? 0 : MF_GRAYED), previous, swnative::text(swnative::IDS_TRAY_PREVIOUS).c_str());
        AppendMenuW(m, MF_STRING | (canCycle ? 0 : MF_GRAYED), next, swnative::text(swnative::IDS_TRAY_NEXT).c_str());
        AppendMenuW(m, MF_STRING | (canCycle ? 0 : MF_GRAYED) | (cyclingPaused ? MF_CHECKED : 0), pause_cycling, swnative::text(swnative::IDS_TRAY_PAUSE_CYCLING).c_str());
        if (items.size() > 1) {
            HMENU displayMenu = CreatePopupMenu();
            if (displayMenu) {
                for (size_t i = 0; i < items.size(); ++i) {
                    const auto& item = items[i];
                    if (!item.hasPlaylist) continue;
                    auto commands = CreatePopupMenu();
                    if (!commands) continue;
                    const UINT base = first_playlist + playlist_stride * static_cast<UINT>(i);
                    AppendMenuW(commands, MF_STRING | (item.canPrevious ? 0 : MF_GRAYED), base, swnative::text(swnative::IDS_TRAY_PREVIOUS).c_str());
                    AppendMenuW(commands, MF_STRING | (item.canNext ? 0 : MF_GRAYED), base + 1, swnative::text(swnative::IDS_TRAY_NEXT).c_str());
                    AppendMenuW(commands, MF_STRING | (item.cyclingPaused ? MF_CHECKED : 0), base + 2, swnative::text(swnative::IDS_TRAY_PAUSE_CYCLING).c_str());
                    auto label = item.name;
                    size_t pos = 0;
                    while ((pos = label.find(L'&', pos)) != std::wstring::npos) {
                        label.insert(pos, L"&");
                        pos += 2;
                    }
                    if (!AppendMenuW(displayMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(commands), label.c_str())) DestroyMenu(commands);
                }
                if (!GetMenuItemCount(displayMenu) || !AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(displayMenu), swnative::text(swnative::IDS_TRAY_PLAYBACK_DISPLAY).c_str())) DestroyMenu(displayMenu);
            }
        }
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (canStartup ? 0 : MF_GRAYED) | (startupEnabled ? MF_CHECKED : 0), startup, swnative::text(swnative::IDS_TRAY_STARTUP).c_str());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (canEdit ? 0 : MF_GRAYED), edit, swnative::text(swnative::IDS_TRAY_SETTINGS).c_str());
        SetMenuDefaultItem(m, edit, FALSE);
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, quit, swnative::text(swnative::IDS_TRAY_EXIT).c_str());
        return m;
    }
    void menu(LPARAM lp) {
        if (inMenu) return;
        const auto input = interaction(v4, lp);
        if (input == Interaction::Activate) {
            if (canEdit) action = edit;
            return;
        }
        if (input != Interaction::Context) return;
        try {
            startupEnabled = !registered_command().empty();
        } catch (...) {
            canStartup = false;
        }
        HMENU m = create_menu();
        if (!m) return;
        inMenu = true;
        POINT pt{};
        GetCursorPos(&pt);
        // Keyboard context menus should anchor to the icon, not a distant mouse.
        if (v4) {
            NOTIFYICONIDENTIFIER id{};
            id.cbSize = sizeof id;
            id.hWnd = icon.hWnd;
            id.uID = icon.uID;
            RECT rect{};
            if (SUCCEEDED(Shell_NotifyIconGetRect(&id, &rect))) pt = {rect.left, rect.bottom};
        }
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
