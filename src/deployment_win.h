#pragma once
#include <windows.h>
#include <filesystem>
#include <stdexcept>
#include <string>
#include "deployment_names.h"
namespace swdeploy {
inline std::wstring module_filename() {
    std::wstring path(32768, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!n || n >= path.size()) throw std::runtime_error("Cannot identify deployment executable");
    path.resize(n);
    return std::filesystem::path(path).filename().wstring();
}
inline const wchar_t* sibling(std::wstring_view canonicalSelf, const wchar_t* canonical, const wchar_t* experiment) {
    return sibling(module_filename(), canonicalSelf, canonical, experiment);
}
}
