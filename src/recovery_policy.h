#pragma once
#include <chrono>
#include <algorithm>
#include <cstddef>
namespace swrecovery {
// Eight attempts, exponential backoff capped at 8s. A successful attachment
// is not considered healthy until it survives 30 seconds (prevents flapping).
struct Retry {
    static constexpr unsigned max_attempts = 8;
    unsigned attempts = 0;
    bool exhausted() const { return attempts >= max_attempts; }
    unsigned delay_ms() const { return 1000u << std::min(attempts, 3u); }
    void attempted() {
        if (!exhausted()) ++attempts;
    }
    void healthy(std::chrono::steady_clock::duration since_attach) {
        if (since_attach >= std::chrono::seconds(30)) attempts = 0;
    }
};
// Unique selection only: ambiguity is not permission to switch to another monitor.
template <class Range, class Predicate>
int unique_index(const Range& items, Predicate pred) {
    int result = -1;
    for (size_t i = 0; i < items.size(); ++i)
        if (pred(items[i])) {
            if (result != -1) return -1;
            result = static_cast<int>(i);
        }
    return result;
}
}
