#pragma once
#include "refresh_policy.h"
#include <windows.h>
#include <string>
#include <vector>

namespace swrefresh {
struct SourceRate {
    std::wstring name;
    double hz = 0;
};
inline bool same_source(const wchar_t* a, const wchar_t* b) noexcept { return CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL; }
// Query once per existing topology refresh, not per frame. DisplayConfig reports
// rational refresh rates (e.g. 60000/1001); GDI's integer rate is a fallback.
inline std::vector<SourceRate> active_rates() {
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || !pathCount || pathCount > 4096 || modeCount > 16384) return {};
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        const LONG result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr);
        if (result == ERROR_INSUFFICIENT_BUFFER) continue;
        if (result != ERROR_SUCCESS) return {};
        std::vector<SourceRate> rates;
        for (UINT32 i = 0; i < pathCount; ++i) {
            const auto& path = paths[i];
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            source.header.size = sizeof source;
            source.header.adapterId = path.sourceInfo.adapterId;
            source.header.id = path.sourceInfo.id;
            if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || !source.viewGdiDeviceName[0]) continue;
            const auto r = path.targetInfo.refreshRate;
            const auto hz = rational(r.Numerator, r.Denominator);
            if (!known(hz)) continue;
            const auto found = std::find_if(rates.begin(), rates.end(), [&](const SourceRate& item) { return same_source(item.name.c_str(), source.viewGdiDeviceName); });
            if (found == rates.end())
                rates.push_back({source.viewGdiDeviceName, hz});
            else
                found->hz = merge(found->hz, hz);
        }
        return rates;
    }
    return {};
}
inline double rate_for(const std::vector<SourceRate>& rates, const wchar_t* name) {
    if (!name || !*name) return 0.;
    for (const auto& rate : rates)
        if (same_source(rate.name.c_str(), name)) return rate.hz;
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    if (EnumDisplaySettingsW(name, ENUM_CURRENT_SETTINGS, &mode) && (mode.dmFields & DM_DISPLAYFREQUENCY) && mode.dmDisplayFrequency > 1) return double(mode.dmDisplayFrequency);
    return 0.;
}
}
