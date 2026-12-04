#pragma once
#include <windows.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>
#include <cstring>
#include "metrics.h"
// Only load driver libraries from System32 or NVIDIA's documented installation directory.
struct Nvml {
    using Dev = void*;
    using Init = int(__cdecl*)();
    using Get = int(__cdecl*)(Dev, unsigned*);
    struct Util {
        unsigned gpu, memory;
    };
    HMODULE lib = nullptr;
    Dev device = nullptr;
    bool initialized = false;
    Init shutdown = nullptr;
    Get power = nullptr, pstate = nullptr;
    int(__cdecl* util)(Dev, Util*) = nullptr;
    int(__cdecl* clock)(Dev, unsigned, unsigned*) = nullptr;
    std::string pci, status = "disabled";
    template <class T>
    static T sym(HMODULE m, const char* n) { return reinterpret_cast<T>(GetProcAddress(m, n)); }
    explicit Nvml(bool enabled, const DXGI_ADAPTER_DESC& desc) {
        if (!enabled) return;
        status = "not NVIDIA";
        if (desc.VendorId != 0x10de) return;
        // CUDA driver enumerates LUIDs without creating a CUDA context. Never guess index zero.
        HMODULE cuda = LoadLibraryExW(L"nvcuda.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        status = "CUDA driver/LUID mapping unavailable";
        if (!cuda) return;
        auto init = sym<int(WINAPI*)(unsigned)>(cuda, "cuInit");
        auto count = sym<int(WINAPI*)(int*)>(cuda, "cuDeviceGetCount");
        auto get = sym<int(WINAPI*)(int*, int)>(cuda, "cuDeviceGet");
        auto luid = sym<int(WINAPI*)(char*, unsigned*, int)>(cuda, "cuDeviceGetLuid");
        auto bus = sym<int(WINAPI*)(char*, int, int)>(cuda, "cuDeviceGetPCIBusId");
        int n = 0, matches = 0;
        if (init && count && get && luid && bus && init(0) == 0 && count(&n) == 0) {
            for (int i = 0; i < n; ++i) {
                int d;
                char id[8]{}, b[32]{};
                unsigned mask = 0;
                if (get(&d, i) == 0 && luid(id, &mask, d) == 0 && std::memcmp(id, &desc.AdapterLuid, 8) == 0) {
                    ++matches;
                    if (bus(b, sizeof b, d) == 0) pci = b;
                }
            }
        }
        FreeLibrary(cuda);
        if (matches != 1 || pci.empty()) return;
        status = "NVML unavailable";
        lib = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!lib) {
            // A 64 KiB environment buffer does not belong on the stack; this
            // constructor can run on a worker thread.
            std::wstring dir(32768, L'\0');
            DWORD len = GetEnvironmentVariableW(L"ProgramW6432", dir.data(), static_cast<DWORD>(dir.size()));
            if (len && len < dir.size()) {
                dir.resize(len);
                std::wstring p = dir + L"\\NVIDIA Corporation\\NVSMI\\nvml.dll";
                lib = LoadLibraryExW(p.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
            }
        }
        if (!lib) return;
        auto start = sym<Init>(lib, "nvmlInit_v2");
        shutdown = sym<Init>(lib, "nvmlShutdown");
        if (!start || !shutdown || start() != 0) return;
        initialized = true;
        auto handle = sym<int(__cdecl*)(const char*, Dev*)>(lib, "nvmlDeviceGetHandleByPciBusId_v2");
        if (!handle || handle(pci.c_str(), &device) != 0) {
            device = nullptr;
            status = "NVML PCI mapping failed";
            return;
        }
        power = sym<Get>(lib, "nvmlDeviceGetPowerUsage");
        pstate = sym<Get>(lib, "nvmlDeviceGetPerformanceState");
        util = sym<decltype(util)>(lib, "nvmlDeviceGetUtilizationRates");
        clock = sym<decltype(clock)>(lib, "nvmlDeviceGetClockInfo");
        status = "matched DXGI LUID via CUDA PCI ID";
    }
    Nvml(const Nvml&) = delete;
    Nvml& operator=(const Nvml&) = delete;
    ~Nvml() {
        if (initialized) shutdown();
        if (lib) FreeLibrary(lib);
    }
    BoardSample sample() const {
        BoardSample s;
        if (!device) return s;
        unsigned x = 0;
        Util u{};
        if (power && power(device, &x) == 0) s.watts = x * .001;
        if (pstate && pstate(device, &x) == 0) s.pstate = x;
        if (util && util(device, &u) == 0) {
            s.gpu = u.gpu;
            s.mem = u.memory;
        }
        if (clock && clock(device, 0, &x) == 0) s.graphics = x;
        if (clock && clock(device, 2, &x) == 0) s.memory = x;
        return s;
    }
};
inline double process_cpu_seconds() {
    FILETIME a, b, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u)) return na();
    auto v = [](FILETIME t) { return (static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    return (v(k) + v(u)) * 1e-7;
}
inline double working_set_mib() {
    PROCESS_MEMORY_COUNTERS p{};
    p.cb = sizeof p;
    return GetProcessMemoryInfo(GetCurrentProcess(), &p, sizeof p) ? double(p.WorkingSetSize) / 1048576. : na();
}
