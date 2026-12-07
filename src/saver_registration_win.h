#pragma once
// Registering the screensaver with Windows.
//
// A screensaver is not installed by being built: Windows runs whatever
// SCRNSAVE.EXE names, and Screen Saver Settings lists only the .scr files in
// System32. Both facts are easy to lose track of, and a rebuild that replaces the
// registered file silently clears the selection, leaving the saver configured but
// never launched. The editor offers the registration as an explicit action for
// that reason.
//
// The per-user part needs no elevation. Copying into System32 does, so it is a
// separate, clearly labelled action that fails softly when the prompt is declined.
#include <windows.h>
#include <shellapi.h>
#include <string>
#include "win_handle.h"

namespace swsaverreg {
inline constexpr wchar_t keyPath[] = L"Control Panel\\Desktop";

// The path Windows launches on idle, or empty when no saver is selected.
inline std::wstring registered() {
    wchar_t buffer[32768]{};
    DWORD bytes = sizeof buffer;
    if (RegGetValueW(HKEY_CURRENT_USER, keyPath, L"SCRNSAVE.EXE", RRF_RT_REG_SZ, nullptr, buffer, &bytes) != ERROR_SUCCESS) return {};
    if (!bytes) return {};
    // The stored value is NUL-terminated; drop it.
    return std::wstring(buffer);
}

// Select the given saver for the current user without elevation. This is what
// makes Windows launch it; it does not add it to the Screen Saver list.
inline void select(const std::filesystem::path& saver) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, keyPath, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        throw std::runtime_error("Cannot open the desktop settings key");
    // A registry key is closed with RegCloseKey, not CloseHandle, so it is not a
    // swwin::Handle.
    struct Key {
        HKEY h;
        ~Key() { RegCloseKey(h); }
    } owner{key};
    const std::wstring path = saver.wstring();
    const auto store = [&](const wchar_t* name, const wchar_t* text, DWORD bytes) {
        if (RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(text), bytes) != ERROR_SUCCESS)
            throw std::runtime_error("Cannot update the screensaver setting");
    };
    store(L"SCRNSAVE.EXE", path.c_str(), static_cast<DWORD>((path.size() + 1) * sizeof(wchar_t)));
    store(L"ScreenSaveActive", L"1", 2 * sizeof(wchar_t));
}

// Whether Windows is currently pointed at this saver. Paths compare
// case-insensitively and need not be normalised, because the value is whatever
// Windows stored.
inline bool is_selected(const std::filesystem::path& saver) {
    auto current = registered();
    if (current.empty()) return false;
    auto a = current;
    auto b = saver.wstring();
    if (a.size() != b.size()) return false;
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

// Whether Screen Saver Settings would list it, which needs the System32 copy.
inline bool listed(const std::filesystem::path& saver) {
    wchar_t windows[MAX_PATH]{};
    if (!GetWindowsDirectoryW(windows, MAX_PATH)) return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(std::filesystem::path(windows) / L"System32" / saver.filename(), ec);
}

// Copy into System32 so Screen Saver Settings offers it. Requires elevation; the
// caller sees a UAC prompt and a declined one is reported rather than thrown as a
// crash. The elevated copy is the only reason the list ever shows ShaderWall.
inline std::filesystem::path install_system(const std::filesystem::path& saver) {
    wchar_t windows[MAX_PATH]{};
    if (!GetWindowsDirectoryW(windows, MAX_PATH)) throw std::runtime_error("Cannot locate the Windows directory");
    const std::filesystem::path target = std::filesystem::path(windows) / L"System32" / saver.filename();
    // cmd's copy keeps this free of a helper binary; arguments are quoted so a
    // path containing spaces cannot split into a second command.
    std::wstring args = L"/c copy /y \"" + saver.wstring() + L"\" \"" + target.wstring() + L"\"";
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = L"cmd.exe";
    info.lpParameters = args.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info)) {
        const DWORD error = GetLastError();
        if (error == ERROR_CANCELLED) throw std::runtime_error("Elevation was cancelled; the saver was not copied into System32");
        throw std::runtime_error("Cannot copy the saver into System32");
    }
    swwin::Handle process(info.hProcess);
    if (WaitForSingleObject(process.h, 30000) != WAIT_OBJECT_0) throw std::runtime_error("Copying the saver into System32 timed out");
    DWORD code = 1;
    if (!GetExitCodeProcess(process.h, &code) || code != 0) throw std::runtime_error("Windows refused the copy into System32");
    if (!std::filesystem::is_regular_file(target)) throw std::runtime_error("The saver is not in System32 after copying");
    return target;
}
} // namespace swsaverreg
