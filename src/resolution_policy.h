#pragma once
#include <algorithm>
#include <cmath>
#include <chrono>
#include <optional>
#include <cstdint>
namespace swresolution {
inline unsigned pixels(unsigned extent, double scale) { return static_cast<unsigned>(std::max(1., std::round(extent * scale))); }
// The configured scale is the maximum. Prefer quality reductions to sustained FPS
// reductions, but leave the existing FPS budget controller as the fallback.
struct Policy {
    using Clock = std::chrono::steady_clock;
    double ceiling = .5, current = .5;
    unsigned expensive = 0, cheap = 0;
    Clock::time_point next{};
    uint64_t last = 0;
    bool seen = false, blocked = false;
    void reset(double scale, Clock::time_point now) {
        ceiling = current = scale;
        expensive = cheap = 0;
        next = now;
        seen = blocked = false;
        last = 0;
    }
    void changed(double scale, Clock::time_point now) {
        current = scale;
        expensive = cheap = 0;
        next = now + std::chrono::seconds(5);
    }
    void failed() {
        blocked = true;
        expensive = cheap = 0;
    }
    double minimum() const { return std::max(.1, ceiling * .5); }
    std::optional<double> observe(uint64_t frame, double ms, double limit, double fps, Clock::time_point now) {
        if (blocked || !std::isfinite(ms) || ms < 0 || limit <= 0 || fps <= 0 || (seen && frame <= last)) return {};
        seen = true;
        last = frame;
        if (now < next) return {};
        const double demand = ms * fps;
        if (demand > limit * 1.15) {
            cheap = 0;
            if (current > minimum() + 1e-6 && ++expensive >= 4) return std::max(minimum(), current * .8);
        } else if (demand < limit * .45) {
            expensive = 0;
            if (current < ceiling - 1e-6 && ++cheap >= 60) return std::min(ceiling, current * 1.25);
        } else
            expensive = cheap = 0;
        return {};
    }
};
}
