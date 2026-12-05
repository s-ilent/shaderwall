#pragma once
#include "settings.h"
#include <windows.h>
#include <shlobj.h>
#include <objbase.h>
namespace swsettings {
inline std::filesystem::path default_path() {
    PWSTR raw = nullptr;
    HRESULT hr = SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw);
    if (FAILED(hr) || !raw) {
        if (raw) CoTaskMemFree(raw);
        throw std::runtime_error("Cannot find LocalAppData; use --config or --no-config");
    }
    std::filesystem::path base;
    try {
        base = raw;
    } catch (...) {
        CoTaskMemFree(raw);
        throw;
    }
    CoTaskMemFree(raw);
    return base / L"ShaderWall" / L"settings.toml";
}
inline void atomic_save_bytes(const std::filesystem::path& path, const std::string& bytes) {
    auto dir = path.parent_path();
    if (!dir.empty()) std::filesystem::create_directories(dir);
    GUID id{};
    if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("Cannot create settings temporary name");
    wchar_t name[40]{};
    if (!StringFromGUID2(id, name, 40)) throw std::runtime_error("Cannot format settings temporary name");
    auto temp = path;
    temp += L".";
    temp += name;
    temp += L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create settings temporary file");
    DWORD written = 0;
    bool ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) != FALSE && written == bytes.size();
    if (ok) ok = FlushFileBuffers(file) != FALSE;
    bool closed = CloseHandle(file) != FALSE;
    if (!ok || !closed) {
        DeleteFileW(temp.c_str());
        throw std::runtime_error("Cannot write/flush settings file; original retained");
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        throw std::runtime_error("Cannot replace settings file; original retained");
    }
}
inline void atomic_save(const std::filesystem::path& path, const Settings& s) { atomic_save_bytes(path, serialize(s)); }
}
