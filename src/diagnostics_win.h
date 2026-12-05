#pragma once
#include "win_handle.h"
// Profile-scoped, session-local snapshot. No polling worker, disk writes, or commands.
#include "editor_win.h"
#include "diagnostic_model.h"
#include <cstring>
#include <memory>
namespace swdiag {
constexpr size_t capacity = 65536;
constexpr uint32_t magic = 0x32445753; // SWD2
struct Snapshot {
    uint32_t version = 0, size = 0;
    uint64_t tick = 0;
    char text[capacity]{};
    Frame frame{};
};
using Handle = swwin::Handle;
struct View {
    Snapshot* data = nullptr;
    ~View() {
        if (data) UnmapViewOfFile(data);
    }
    View() = default;
    View(const View&) = delete;
    View& operator=(const View&) = delete;
};
struct Lock {
    HANDLE h;
    bool held;
    explicit Lock(HANDLE m) : h(m), held(false) {
        if (h) {
            auto r = WaitForSingleObject(h, 0);
            held = r == WAIT_OBJECT_0 || r == WAIT_ABANDONED;
        }
    }
    ~Lock() {
        if (held) ReleaseMutex(h);
    }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
};
inline std::wstring name(const std::filesystem::path& p) { return sweditor::event_name(p) + L".Diagnostics.v2"; }
class Publisher {
    Handle mutex, map;
    View view;

  public:
    explicit Publisher(const std::filesystem::path& p) {
        auto n = name(p);
        mutex.h = CreateMutexW(nullptr, FALSE, (n + L".Lock").c_str());
        if (!mutex.h) return;
        map.h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(sizeof(Snapshot)), n.c_str());
        if (!map.h) return;
        view.data = static_cast<Snapshot*>(MapViewOfFile(map.h, FILE_MAP_WRITE, 0, 0, sizeof(Snapshot)));
    }
    void publish(const std::string& s, const Frame& frame = {}) {
        if (!view.data) return;
        // A long path or error message must not suppress the structured metrics.
        const std::string_view text =
            s.size() <= capacity ? std::string_view(s)
                                 : std::string_view("Diagnostic details exceed snapshot capacity; structured metrics remain available.");
        Lock l(mutex.h);
        if (!l.held) return;
        auto* d = view.data;
        d->version = 0;
        d->size = static_cast<uint32_t>(text.size());
        std::memcpy(d->text, text.data(), text.size());
        d->tick = GetTickCount64();
        d->frame = frame;
        d->frame.tick = d->tick;
        d->version = magic;
    }
};
struct Packet {
    std::string text;
    Frame frame;
};
inline std::optional<Packet> read_packet(const std::filesystem::path& p) {
    auto n = name(p);
    Handle mutex, map;
    mutex.h = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, (n + L".Lock").c_str());
    map.h = OpenFileMappingW(FILE_MAP_READ, FALSE, n.c_str());
    if (!mutex.h || !map.h) return {};
    View view;
    view.data = static_cast<Snapshot*>(MapViewOfFile(map.h, FILE_MAP_READ, 0, 0, sizeof(Snapshot)));
    if (!view.data) return {};
    Lock l(mutex.h);
    if (!l.held) return {};
    auto* d = view.data;
    auto now = GetTickCount64();
    if (d->version != magic || d->size > capacity || !fresh(d->tick, now)) return {};
    return Packet{std::string(d->text, d->size), d->frame};
}
inline std::optional<std::string> read(const std::filesystem::path& p) {
    auto r = read_packet(p);
    if (!r) return {};
    return std::move(r->text);
}
// Auto-reset heartbeat: only the eligible engine creates the event. No reader can
// leave a permanent request behind after exiting or being killed.
inline std::wstring request_name(const std::filesystem::path& p) { return name(p) + L".TimingRequest"; }
inline bool request(const std::filesystem::path& p) {
    Handle h;
    h.h = OpenEventW(EVENT_MODIFY_STATE, FALSE, request_name(p).c_str());
    return h.h && SetEvent(h.h) != FALSE;
}
class RequestLease {
    Handle event;
    Lease lease;

  public:
    explicit RequestLease(const std::filesystem::path& p) { event.h = CreateEventW(nullptr, FALSE, FALSE, request_name(p).c_str()); }
    bool active() {
        auto now = GetTickCount64();
        if (event.h && WaitForSingleObject(event.h, 0) == WAIT_OBJECT_0) lease.renew(now);
        return lease.active(now);
    }
};
}
