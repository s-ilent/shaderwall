#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <exception>
#include <stdexcept>
#include <utility>
#include "recovery_policy.h"
#include "refresh_win.h"
struct Monitor {
    RECT area{}, work{};
    std::wstring name, id;
    bool primary = false;
    double refreshHz = 0;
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
struct MonitorEnumerationError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct MonitorEnumeration {
    std::vector<Monitor> displays;
    std::exception_ptr failure;
};
static BOOL CALLBACK monitorCb(HMONITOR h, HDC, LPRECT, LPARAM p) noexcept {
    auto& result = *reinterpret_cast<MonitorEnumeration*>(p);
    try {
        MONITORINFOEXW i{};
        i.cbSize = sizeof i;
        if (!GetMonitorInfoW(h, reinterpret_cast<MONITORINFO*>(&i))) throw MonitorEnumerationError("Cannot read monitor information");
        result.displays.push_back({i.rcMonitor, i.rcWork, i.szDevice, monitor_id(i.szDevice), (i.dwFlags & MONITORINFOF_PRIMARY) != 0});
        return TRUE;
    } catch (...) {
        result.failure = std::current_exception();
        return FALSE;
    }
}
static std::vector<Monitor> monitors() {
    MonitorEnumeration result;
    const BOOL ok = EnumDisplayMonitors(nullptr, nullptr, monitorCb, reinterpret_cast<LPARAM>(&result));
    if (result.failure) std::rethrow_exception(result.failure);
    if (!ok) throw MonitorEnumerationError("Cannot enumerate displays");
    const auto rates = swrefresh::active_rates();
    for (auto& display : result.displays) display.refreshHz = swrefresh::rate_for(rates, display.name.c_str());
    return std::move(result.displays);
}
static int select_monitor(const std::vector<Monitor>& displays, const std::wstring& target) {
    return swrecovery::unique_index(displays, [&](const Monitor& m) { return target == L"primary" ? m.primary : (!target.empty() && !m.id.empty() && CompareStringOrdinal(m.id.c_str(), -1, target.c_str(), -1, TRUE) == CSTR_EQUAL); });
}
