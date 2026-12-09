#pragma once
// Bounded, versioned diagnostics data and editor-owned history. No platform dependencies.
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <type_traits>
#include "message_marker.h"
namespace swdiag {
constexpr unsigned maxOutputs = 16;
constexpr uint64_t historyMs = 120000, leaseMs = 3500, freshnessMs = 5000;
inline bool fresh(uint64_t tick, uint64_t now) { return tick && now >= tick && now - tick <= freshnessMs; }
enum class State : uint32_t { Rendering,
    Static,
    Occluded,
    GlobalPause,
    ManualPause,
    Locked,
    DisplayOff,
    Disconnected,
    Recovering };
inline const char* state_name(State s) {
    switch (s) {
    case State::Rendering: return N_("Rendering");
    case State::Static: return N_("Static");
    case State::Occluded: return N_("Occluded");
    case State::GlobalPause: return N_("Global pause");
    case State::ManualPause: return N_("Manual pause");
    case State::Locked: return N_("Session locked");
    case State::DisplayOff: return N_("Display off");
    case State::Disconnected: return N_("Disconnected");
    case State::Recovering: return N_("Recovering/unavailable");
    }
    return N_("Unknown");
}
struct Row {
    uint32_t slot = 0;
    State state = State::Recovering;
    char label[256]{};
    double fps = 0, target = 0, configured = 0, gpuMean = -1, gpuMax = -1, intervalMean = -1, intervalMax = -1;
    uint32_t gpuSamples = 0, intervalSamples = 0;
};
struct Frame {
    uint64_t tick = 0, session = 0;
    uint32_t pid = 0, count = 0, reasons = 0, collecting = 0;
    std::array<Row, maxOutputs> rows{};
};
static_assert(std::is_trivially_copyable_v<Frame>);
inline bool metric(double v) { return std::isfinite(v) && v >= 0 && v <= 1e9; }
inline bool pair_valid(double a, double b, uint32_t n) { return n ? metric(a) && metric(b) && a <= b : a == -1 && b == -1; }
inline bool valid(const Frame& f) {
    if (!f.pid || !f.session || !f.tick || f.count > maxOutputs || f.collecting > 1) return false;
    std::array<bool, maxOutputs> seen{};
    for (uint32_t i = 0; i < f.count; ++i) {
        const auto& r = f.rows[i];
        if (r.slot >= maxOutputs || seen[r.slot] || static_cast<uint32_t>(r.state) > static_cast<uint32_t>(State::Recovering) || !std::memchr(r.label, 0, sizeof r.label) || !metric(r.fps) || !metric(r.target) || !metric(r.configured) || !pair_valid(r.gpuMean, r.gpuMax, r.gpuSamples) || !pair_valid(r.intervalMean, r.intervalMax, r.intervalSamples)) return false;
        seen[r.slot] = true;
    }
    return true;
}
struct Lease {
    uint64_t last = 0;
    bool requested = false;
    void renew(uint64_t now) {
        last = now;
        requested = true;
    }
    bool active(uint64_t now) const { return requested && now >= last && now - last < leaseMs; }
};
struct Aggregate {
    double sum = 0, max = 0;
    uint32_t count = 0;
    void add(double v) {
        if (metric(v) && count < 1000000) {
            sum += v;
            max = std::max(max, v);
            ++count;
        }
    }
    double mean() const { return count ? std::min(max, sum / count) : -1; }
    double peak() const { return count ? max : -1; }
    void clear() { *this = {}; }
};
struct Sample {
    uint64_t tick = 0;
    Row row;
    uint32_t reasons = 0;
};
struct History {
    uint64_t session = 0, last = 0;
    uint32_t pid = 0;
    std::array<std::deque<Sample>, maxOutputs> series;
    void clear() {
        session = last = 0;
        pid = 0;
        for (auto& s : series) s.clear();
    }
    bool ingest(const Frame& f) {
        if (!valid(f)) return false;
        if (pid != f.pid || session != f.session) {
            clear();
            pid = f.pid;
            session = f.session;
        }
        if (f.tick <= last) return false;
        last = f.tick;
        for (auto& s : series)
            while (!s.empty() && (last - s.front().tick > historyMs || s.size() >= 120)) s.pop_front();
        for (uint32_t i = 0; i < f.count; ++i) {
            auto& r = f.rows[i];
            series[r.slot].push_back({f.tick, r, f.reasons});
        }
        return true;
    }
};
inline bool contiguous(uint64_t a, uint64_t b) { return b > a && b - a <= 2500; }
}
