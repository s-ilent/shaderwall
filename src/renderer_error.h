#pragma once
// A failed HRESULT that keeps its code, so a caller can tell device loss apart from an ordinary
// failure without parsing the message. Shared by the host and the multi-output controller.
#include <Windows.h>
#include <dxgi.h>
#include <stdexcept>
struct HrError : std::runtime_error {
    HRESULT code;
    HrError(HRESULT hr, const char* what) : std::runtime_error(what), code(hr) {}
};
inline bool device_lost(HRESULT hr) {
    return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == DXGI_ERROR_ACCESS_LOST;
}
