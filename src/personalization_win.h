#pragma once
#include "personalization_toml.h"
#include "settings_win.h"
namespace swpersonal {
inline std::filesystem::path default_path() { return swsettings::default_path().parent_path() / L"personalization.toml"; }
inline std::filesystem::path profile_store(const std::filesystem::path& profile, bool custom) {
    if (!custom) return default_path();
    auto path = profile;
    path += L".personalization.toml";
    return path;
}
// Exclusive sharing is enforced across processes and sessions. The sidecar is
// deliberately not deleted: deleting/recreating a lock file can split ownership.
// A crashed writer releases its handle automatically; opening the editor does
// not create the lock or any other file.
struct StoreWriteLease {
    HANDLE handle;
    explicit StoreWriteLease(const std::filesystem::path& path) : handle(INVALID_HANDLE_VALUE) {
        if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
        auto lock = path;
        lock += L".lock";
        handle = CreateFileW(lock.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot acquire personalization write lock; another editor may be saving. Retry or reload presets.");
    }
    ~StoreWriteLease() { CloseHandle(handle); }
    StoreWriteLease(const StoreWriteLease&) = delete;
    StoreWriteLease& operator=(const StoreWriteLease&) = delete;
};
inline std::string save_atomic(const std::filesystem::path& path, const Store& store, const std::optional<std::string>& original) {
    const StoreWriteLease lease(path);
    return save(path, store, original, swsettings::atomic_save_bytes);
}
}
