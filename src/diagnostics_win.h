#pragma once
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
struct Handle {
    HANDLE value = nullptr;
    ~Handle() {
        if (value) CloseHandle(value);
    }
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};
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
        mutex.value = CreateMutexW(nullptr, FALSE, (n + L".Lock").c_str());
        if (!mutex.value) return;
        map.value = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(sizeof(Snapshot)), n.c_str());
        if (!map.value) return;
        view.data = static_cast<Snapshot*>(MapViewOfFile(map.value, FILE_MAP_WRITE, 0, 0, sizeof(Snapshot)));
    }
    void publish(const std::string& s, const Frame& frame = {}) {
        if (!view.data || s.size() > capacity) return;
        Lock l(mutex.value);
        if (!l.held) return;
        auto* d = view.data;
        d->version = 0;
        d->size = static_cast<uint32_t>(s.size());
        std::memcpy(d->text, s.data(), s.size());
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
    mutex.value = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, (n + L".Lock").c_str());
    map.value = OpenFileMappingW(FILE_MAP_READ, FALSE, n.c_str());
    if (!mutex.value || !map.value) return {};
    View view;
    view.data = static_cast<Snapshot*>(MapViewOfFile(map.value, FILE_MAP_READ, 0, 0, sizeof(Snapshot)));
    if (!view.data) return {};
    Lock l(mutex.value);
    if (!l.held) return {};
    auto* d = view.data;
    auto now = GetTickCount64();
    if (d->version != magic || d->size > capacity || d->tick > now || now - d->tick > 5000) return {};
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
    h.value = OpenEventW(EVENT_MODIFY_STATE, FALSE, request_name(p).c_str());
    return h.value && SetEvent(h.value) != FALSE;
}
class RequestLease {
    Handle event;
    Lease lease;

  public:
    explicit RequestLease(const std::filesystem::path& p) { event.value = CreateEventW(nullptr, FALSE, FALSE, request_name(p).c_str()); }
    bool active() {
        auto now = GetTickCount64();
        if (event.value && WaitForSingleObject(event.value, 0) == WAIT_OBJECT_0) lease.renew(now);
        return lease.active(now);
    }
};
}
