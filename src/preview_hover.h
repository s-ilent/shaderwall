#pragma once
#include <chrono>
#include <cstdint>
namespace swpreview {
// One visible item may claim the preview each frame. A changed or absent item
// restarts the dwell timer, independent of the render cadence.
class HoverDelay {
    using Clock = std::chrono::steady_clock;
    std::uint32_t id = 0;
    Clock::time_point entered{};
    bool seen = false;

  public:
    void begin_frame() noexcept { seen = false; }
    bool offer(std::uint32_t next, Clock::time_point now) noexcept {
        if (!next || seen) return false;
        seen = true;
        if (id != next || now < entered) {
            id = next;
            entered = now;
        }
        return now - entered >= std::chrono::milliseconds(500);
    }
    void end_frame() noexcept {
        if (!seen) clear();
    }
    void clear() noexcept {
        id = 0;
        seen = false;
        entered = {};
    }
    std::uint32_t target() const noexcept { return id; }
};
}
