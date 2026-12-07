#pragma once
// Multi-output submission batching is a Direct3D 12 capability. The switch is named for both
// backends so the controller can report and gate on it without a backend branch.
#include <Windows.h>
namespace swbatch {
inline bool enabled() {
#ifdef SW_D3D12_EXPERIMENT
    wchar_t value[2]{};
    return GetEnvironmentVariableW(L"SHADERWALL_D3D12_BATCH", value, 2) == 1 && value[0] == L'1';
#else
    return false;
#endif
}
} // namespace swbatch
