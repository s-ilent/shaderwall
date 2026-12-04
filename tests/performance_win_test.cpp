#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "performance_win.h"
#include <cassert>
int main() {
    using namespace swperf;
    // Ordinary handles are released on reset and on scope exit. Invalid file
    // handles are not passed to CloseHandle (important under a debugger).
    {
        swwin::Handle invalid(INVALID_HANDLE_VALUE);
        assert(!invalid.valid());
        invalid.reset();
        assert(!invalid.valid());
    }
    {
        swwin::Handle owned(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        assert(owned.valid());
        auto raw = owned.h;
        owned.reset(raw);
        assert(owned.valid());
        owned.reset();
        DWORD flags = 0;
        assert(!GetHandleInformation(raw, &flags));
    }
    HANDLE raw = nullptr;
    {
        swwin::Handle owned(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        assert(owned.valid());
        raw = owned.h;
    }
    DWORD flags = 0;
    assert(!GetHandleInformation(raw, &flags));
    RECT m{-3840, 0, 0, 2160};
    assert(fullscreen_rect(m, m));
    assert(fullscreen_rect(RECT{-3842, 0, 0, 2160}, m));
    assert(!fullscreen_rect(RECT{-3840, 0, 0, 2110}, m));
    assert(!fullscreen_rect(RECT{0, 0, 3840, 2160}, m));
    wchar_t path[32768]{};
    DWORD size = GetModuleFileNameW(nullptr, path, 32768);
    assert(size && size < 32768);
    auto name = std::filesystem::path(path).filename().wstring();
    bool matched = false;
    assert(scan({name}, matched) && matched);
    for (auto& ch : name)
        if (ch >= L'a' && ch <= L'z') ch = wchar_t(ch - L'a' + L'A');
    assert(scan({name}, matched) && matched);
    assert(scan({L"ShaderWall-never-running-6eb79f5e.exe"}, matched) && !matched);
    assert(scan({}, matched) && !matched);
    // Private coordination name: no fullscreen saver or desktop state changes.
    auto key = L"Local\\ShaderWall.CoordinationTest." + std::to_wstring(GetCurrentProcessId());
    assert(!swsaver_coord::active(key.c_str()));
    {
        swsaver_coord::Lease preview(false, key.c_str());
        assert(!swsaver_coord::active(key.c_str()));
    }
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr), done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    assert(ready && done);
    std::thread saver([&] {swsaver_coord::Lease lease(true,key.c_str());SetEvent(ready);assert(WaitForSingleObject(done,5000)==WAIT_OBJECT_0); });
    assert(WaitForSingleObject(ready, 5000) == WAIT_OBJECT_0);
    assert(swsaver_coord::active(key.c_str()));
    bool duplicate = false;
    try {
        swsaver_coord::Lease another(true, key.c_str());
    } catch (const std::runtime_error&) {
        duplicate = true;
    }
    assert(duplicate);
    SetEvent(done);
    saver.join();
    assert(!swsaver_coord::active(key.c_str()));
    CloseHandle(ready);
    CloseHandle(done);
    // Simulate abrupt owner-thread termination with a handle still open.
    HANDLE abandoned = nullptr;
    std::thread dead([&] {abandoned=CreateMutexW(nullptr,TRUE,key.c_str());assert(abandoned); });
    dead.join();
    assert(!swsaver_coord::active(key.c_str()));
    CloseHandle(abandoned);
    bool busy = true;
    assert(external_work({{GetCurrentProcessId(), 100.0}}, busy) && !busy);
    // Confirm the vendor-neutral counter actually yields valid 3D/compute instances.
    // A missing WDDM provider is explicitly reported as unverified, not measured idle.
    EngineQuery query;
    std::vector<EngineReading> samples;
    bool available = false;
    if (query.open()) {
        for (int i = 0; i < 3 && !available; ++i) {
            Sleep(1000);
            available = query.read(samples);
        }
    }
    if (available) {
        assert(!samples.empty());
        assert(external_work(samples, busy));
        std::cout << "GPU engine counters available: " << samples.size() << " valid instances; competing work=" << busy << '\n';
    } else {
        std::cerr << "GPU engine counters unavailable: automatic workload detection NOT validated\n";
        return 1;
    }
    {
        GpuWatch watch;
        (void)watch.read();
    } // cancellation during initial warm-up
    std::cout << "PASS: native geometry, process scan, self exclusion, saver coordination, PDH sampling and sampler shutdown (no visible windows)\n";
}
