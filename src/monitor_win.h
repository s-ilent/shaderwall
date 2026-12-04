#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "recovery_policy.h"
struct Monitor {
    RECT area{}, work{};
    std::wstring name, id;
    bool primary = false;
};
static std::wstring monitor_id(const wchar_t* name) {
    // A cloned GDI view may represent multiple active physical targets. Do not pin an ambiguous target.
    std::wstring id;
    for (DWORD i = 0;; ++i) {
        DISPLAY_DEVICEW d{};
        d.cb = sizeof d;
        if (!EnumDisplayDevicesW(name, i, &d, EDD_GET_DEVICE_INTERFACE_NAME)) break;
        if ((d.StateFlags & DISPLAY_DEVICE_ACTIVE) && d.DeviceID[0]) {
            if (!id.empty()) return {};
            id = d.DeviceID;
        }
    }
    return id;
}
static BOOL CALLBACK monitorCb(HMONITOR h, HDC, LPRECT, LPARAM p) {
    auto* out = reinterpret_cast<std::vector<Monitor>*>(p);
    MONITORINFOEXW i{};
    i.cbSize = sizeof i;
    if (GetMonitorInfoW(h, reinterpret_cast<MONITORINFO*>(&i))) out->push_back({i.rcMonitor, i.rcWork, i.szDevice, monitor_id(i.szDevice), (i.dwFlags & MONITORINFOF_PRIMARY) != 0});
    return TRUE;
}
static std::vector<Monitor> monitors() {
    std::vector<Monitor> v;
    EnumDisplayMonitors(nullptr, nullptr, monitorCb, reinterpret_cast<LPARAM>(&v));
    return v;
}
static int select_monitor(const std::vector<Monitor>& displays, const std::wstring& target) {
    return swrecovery::unique_index(displays, [&](const Monitor& m) { return target == L"primary" ? m.primary : (!target.empty() && !m.id.empty() && CompareStringOrdinal(m.id.c_str(), -1, target.c_str(), -1, TRUE) == CSTR_EQUAL); });
}
