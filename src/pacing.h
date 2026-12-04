#pragma once
#include <chrono>
#include <cmath>
#include <algorithm>
// Skip missed deadlines rather than rendering a burst of catch-up frames.
using Clock = std::chrono::steady_clock;
inline Clock::time_point next_frame(Clock::time_point start, Clock::time_point now, Clock::duration period) {
    return std::max(start + period, now);
}
inline unsigned wait_ms(Clock::time_point due, Clock::time_point now) {
    return static_cast<unsigned>(std::clamp(std::ceil(std::chrono::duration<double, std::milli>(due - now).count()), 0.0, 1000.0));
}
