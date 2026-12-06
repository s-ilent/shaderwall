#pragma once
#include "win_handle.h"
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <tlhelp32.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>
#include <unordered_set>
#include <algorithm>
#include "workload_policy.h"
namespace swperf {
struct EngineReading {
    uint32_t pid;
    double percent;
};
class EngineQuery {
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER counter = nullptr;
    std::vector<PDH_FMT_COUNTERVALUE_ITEM_W> buffer;

  public:
    EngineQuery() = default;
    EngineQuery(const EngineQuery&) = delete;
    EngineQuery& operator=(const EngineQuery&) = delete;
    ~EngineQuery() { close(); }
    void close() noexcept {
        if (query) PdhCloseQuery(query);
        query = nullptr;
        counter = nullptr;
    }
    bool open() {
        close();
        if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS) return false;
        if (PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &counter) != ERROR_SUCCESS || PdhCollectQueryData(query) != ERROR_SUCCESS) {
            close();
            return false;
        }
        return true;
    }
    bool read(std::vector<EngineReading>& out) {
        out.clear();
        if (!query || PdhCollectQueryData(query) != ERROR_SUCCESS) return false;
        constexpr DWORD maxBytes = 16u * 1024 * 1024;
        for (int retry = 0; retry < 3; ++retry) {
            DWORD bytes = 0, count = 0;
            auto status = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, nullptr);
            if (status == ERROR_SUCCESS && count == 0) return false; // no instances != measured idle
            if (status != PDH_MORE_DATA || !bytes || bytes > maxBytes) return false;
            buffer.resize((size_t(bytes) + sizeof(buffer[0]) - 1) / sizeof(buffer[0]));
            bytes = static_cast<DWORD>(buffer.size() * sizeof(buffer[0]));
            status = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, buffer.data());
            if (status == PDH_MORE_DATA) continue;
            if (status != ERROR_SUCCESS || count > buffer.size()) return false;
            bool any = false;
            for (DWORD i = 0; i < count; ++i) {
                const auto& item = buffer[i];
                auto s = item.FmtValue.CStatus;
                if ((s != PDH_CSTATUS_VALID_DATA && s != PDH_CSTATUS_NEW_DATA) || !item.szName) continue;
                double value = item.FmtValue.doubleValue;
                if (!std::isfinite(value) || value < 0 || value > 100.01) continue;
                auto pid = rendering_pid(item.szName);
                if (pid) {
                    any = true;
                    out.push_back({pid, value});
                }
            }
            return any;
        }
        return false;
    }
};
// Inspect only candidates with appreciable work. Never open or inspect their memory.
inline bool external_work(const std::vector<EngineReading>& samples, bool& busy, double threshold = swperf::background_threshold) {
    busy = false;
    DWORD self = GetCurrentProcessId(), foreground = 0, shell = 0, session = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foreground);
    GetWindowThreadProcessId(GetShellWindow(), &shell);
    if (!ProcessIdToSessionId(self, &session)) return false;
    std::unordered_set<DWORD> candidates;
    for (const auto& r : samples)
        if (r.pid != self && r.pid != shell && competing_engine(r.percent, r.pid == foreground ? swperf::foreground_threshold : threshold)) candidates.insert(r.pid);
    if (candidates.empty()) return true;
    swwin::Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot.valid()) return false;
    PROCESSENTRY32W p{};
    p.dwSize = sizeof p;
    BOOL ok = Process32FirstW(snapshot.h, &p);
    while (ok) {
        if (candidates.count(p.th32ProcessID) && CompareStringOrdinal(p.szExeFile, -1, L"dwm.exe", -1, TRUE) != CSTR_EQUAL) {
            DWORD other = 0;
            if (ProcessIdToSessionId(p.th32ProcessID, &other) && other == session) {
                busy = true;
                return true;
            }
        }
        ok = Process32NextW(snapshot.h, &p);
    }
    DWORD err = GetLastError();
    return err == ERROR_NO_MORE_FILES;
}
// Sampling can block in a performance provider. Keep it off the render thread.
// 2=initial warm-up, 1=busy, 0=idle, -1=unavailable, 3=busy with stale counters.
class GpuWatch {
    std::atomic<int> result{2};
    std::atomic<double> threshold{swperf::background_threshold};
    std::mutex mutex;
    std::condition_variable cv;
    bool stopping = false;
    std::thread worker;
    bool started = false;
    bool wait(std::chrono::seconds interval) {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(lock, interval, [&] { return stopping; });
    }
    void run() {
        using namespace std::chrono;
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        EngineQuery query;
        std::vector<EngineReading> samples;
        WorkloadLatch latch;
        bool opened = query.open();
        if (opened && wait(seconds(1))) return;
        for (;;) {
            bool busy = false;
            bool valid = opened && query.read(samples) && external_work(samples, busy, threshold.load(std::memory_order_relaxed));
            auto now = steady_clock::now();
            bool paused = latch.update(valid, busy, now);
            result.store(valid ? (paused ? 1 : 0) : (paused ? 3 : -1), std::memory_order_relaxed);
            if (!valid) {
                query.close();
                opened = false;
            }
            if (wait(seconds(opened ? 1 : 5))) return;
            if (!opened) {
                opened = query.open();
                if (opened && wait(seconds(1))) return;
            }
        }
    }

  public:
    GpuWatch() = default;
    GpuWatch(const GpuWatch&) = delete;
    GpuWatch& operator=(const GpuWatch&) = delete;
    ~GpuWatch() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        cv.notify_all();
        if (worker.joinable()) worker.join();
    }
    void set_threshold(double percent) noexcept { threshold.store(percent, std::memory_order_relaxed); }
    int read() {
        if (!started) {
            started = true;
            try {
                worker = std::thread([this] {try{run();}catch(...){result.store(-1,std::memory_order_relaxed);} });
            } catch (...) {
                result.store(-1, std::memory_order_relaxed);
            }
        }
        return result.load(std::memory_order_relaxed);
    }
};
}
