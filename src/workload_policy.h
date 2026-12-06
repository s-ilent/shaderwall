#pragma once
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string_view>
namespace swperf {
// WDDM GPU Engine instance names are pid_<decimal>_luid_..._engtype_<type>.
// Ignore copy/video engines: ordinary media playback must not trigger by itself.
inline uint32_t rendering_pid(std::wstring_view name) noexcept {
    if (name.substr(0, 4) != L"pid_") return 0;
    uint32_t pid = 0;
    size_t pos = 4;
    for (; pos < name.size() && name[pos] >= L'0' && name[pos] <= L'9'; ++pos) {
        auto digit = static_cast<uint32_t>(name[pos] - L'0');
        if (pid > (std::numeric_limits<uint32_t>::max() - digit) / 10) return 0;
        pid = pid * 10 + digit;
    }
    if (pos == 4 || name.substr(pos, 6) != L"_luid_") return 0;
    auto type = name.find(L"_engtype_", pos + 6);
    if (type == name.npos) return 0;
    auto kind = name.substr(type + 9);
    auto matches = [&](std::wstring_view prefix) { return kind.substr(0, prefix.size()) == prefix && (kind.size() == prefix.size() || kind[prefix.size()] == L'_' || kind[prefix.size()] == L'#'); };
    return matches(L"3D") || matches(L"Compute") || matches(L"CUDA") || matches(L"Graphics") ? pid : 0;
}
// One engine, not the sum/average of unrelated engines. A lower bar applies to the
// foreground window because contending with what the user is looking at is worse.
inline constexpr double foreground_threshold = 3.0;
inline constexpr double background_threshold = 15.0;
inline bool competing_engine(double percent, double threshold) noexcept {
    return std::isfinite(percent) && percent >= threshold && percent <= 100.01;
}
struct WorkloadLatch {
    using Time = std::chrono::steady_clock::time_point;
    bool active = false, validSeen = false;
    Time lastBusy{}, lastValid{};
    bool update(bool valid, bool busy, Time now) noexcept {
        using namespace std::chrono;
        if (valid) {
            validSeen = true;
            lastValid = now;
            if (busy) {
                lastBusy = now;
                active = true;
            } else if (active && now - lastBusy >= seconds(8))
                active = false;
        } else if (active && validSeen && now - lastValid >= seconds(10))
            active = false;
        return active;
    }
};
}
