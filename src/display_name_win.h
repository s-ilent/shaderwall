#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace swdisplay {
inline std::wstring edid_name(const std::wstring& device) {
    DISPLAY_DEVICEW mon{};
    mon.cb = sizeof mon;
    if (!EnumDisplayDevicesW(device.c_str(), 0, &mon, EDD_GET_DEVICE_INTERFACE_NAME)) return {};
    std::wstring path = mon.DeviceID;
    const std::wstring prefix = L"\\\\?\\DISPLAY#";
    if (path.rfind(prefix, 0) != 0) return {};
    path = path.substr(prefix.size());
    const auto first = path.find(L'#');
    if (first == std::wstring::npos || !first) return {};
    const auto second = path.find(L'#', first + 1);
    if (second == first + 1 || first + 1 == path.size()) return {};
    const auto key = L"SYSTEM\\CurrentControlSet\\Enum\\DISPLAY\\" + path.substr(0, first) + L"\\" + path.substr(first + 1, second == std::wstring::npos ? second : second - first - 1) + L"\\Device Parameters";
    // Only the 128-byte EDID base block contains the display-name descriptor.
    // Bound the registry allocation even for malformed EDID entries.
    DWORD size = 0;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"EDID", RRF_RT_REG_BINARY, nullptr, nullptr, &size) != ERROR_SUCCESS || size < 128 || size > 65536) return {};
    std::vector<unsigned char> edid(size);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"EDID", RRF_RT_REG_BINARY, nullptr, edid.data(), &size) != ERROR_SUCCESS || size < 128) return {};
    for (size_t offset : {54u, 72u, 90u, 108u}) {
        if (edid[offset] || edid[offset + 1] || edid[offset + 3] != 0xFC) continue;
        std::wstring name;
        for (size_t i = offset + 5; i < offset + 18; ++i) {
            const unsigned char c = edid[i];
            if (c == 0x0A || c == 0x00) break;
            if (c < 32 || c > 126) {
                name.clear();
                break;
            }
            name.push_back(static_cast<wchar_t>(c));
        }
        while (!name.empty() && name.back() == L' ') name.pop_back();
        if (!name.empty()) return name;
    }
    return {};
}
inline std::wstring name(const std::wstring& device) {
    auto label = edid_name(device);
    if (!label.empty()) return label;
    DISPLAY_DEVICEW dev{};
    dev.cb = sizeof dev;
    if (EnumDisplayDevicesW(device.c_str(), 0, &dev, 0) && dev.DeviceString[0]) return dev.DeviceString;
    return device;
}
}
