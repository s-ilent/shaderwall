#pragma once
#include <windows.h>
#include <iostream>
#include "d3d12_dirty_upload.h"
namespace sw12 {
inline bool upload_option(const wchar_t* name) noexcept {
    wchar_t value[2]{};
    return GetEnvironmentVariableW(name, value, 2) == 1 && value[0] == L'1';
}
inline void report_uploads(const char* kind, const UploadTraffic& t, bool enabled) {
    if (!t.blocks) return;
    std::cout << "D3D12 uploads: " << kind << " dirty=" << enabled << " blocks=" << t.blocks
              << " skipped=" << t.skipped << " store_bytes=" << t.written << " reference_store_bytes=" << t.baseline << '\n';
}
}
