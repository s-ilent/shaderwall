#pragma once
#include "playback_policy.h"
#include "wallpaper_selection.h"
#include "parameter_profile.h"
#include <limits>
#include <set>

namespace swplaylist {
using swplayback::Clock;
using swplayback::Duration;
using swplayback::Order;
inline constexpr unsigned minutesPerDay = 1440, minutesPerWeek = 7 * minutesPerDay;
inline constexpr size_t maxItems = 128;
struct CivilMinute { unsigned day, minute; }; // Monday = 0
inline bool valid(CivilMinute t) { return t.day < 7 && t.minute < minutesPerDay; }
inline bool same(CivilMinute a, CivilMinute b) { return a.day == b.day && a.minute == b.minute; }
struct TimeRange { unsigned from, until; }; // half-open; 24:00 allowed only as end
struct Conditions {
    unsigned days = 127; // selected start days; all days by default
    std::optional<TimeRange> time;
};
inline bool valid(const Conditions& c) {
    return c.days && !(c.days & ~127u) && (!c.time || (c.time->from < minutesPerDay && c.time->until <= minutesPerDay && c.time->from != c.time->until));
}
inline bool same(const Conditions& a, const Conditions& b) {
    return a.days == b.days && bool(a.time) == bool(b.time) && (!a.time || (a.time->from == b.time->from && a.time->until == b.time->until));
}
// Overnight intervals belong to their start day. Overlap between entries is legal.
inline bool matches(const Conditions& c, CivilMinute t) {
    if (!valid(c) || !valid(t)) return false;
    const auto day = [&](unsigned d) { return (c.days & (1u << d)) != 0; };
    if (!c.time) return day(t.day);
    const auto [from, until] = *c.time;
    if (from < until) return day(t.day) && t.minute >= from && t.minute < until;
    return (day(t.day) && t.minute >= from) || (day((t.day + 6) % 7) && t.minute < until);
}
// Candidate boundaries only: no full-week minute scan or per-frame timer.
// Return minutes from the start of the observed civil minute to the next
// actual predicate transition; the host subtracts seconds and handles DST.
inline std::optional<unsigned> next_boundary(const Conditions& c, CivilMinute now) {
    if (!valid(c) || !valid(now)) throw std::invalid_argument("Invalid playlist condition/time");
    std::optional<unsigned> best;
    const unsigned current = now.day * minutesPerDay + now.minute;
    auto at = [](unsigned m) { return CivilMinute{m / minutesPerDay, m % minutesPerDay}; };
    auto consider = [&](unsigned boundary) {
        boundary %= minutesPerWeek;
        if (matches(c, at((boundary + minutesPerWeek - 1) % minutesPerWeek)) == matches(c, at(boundary))) return;
        const unsigned delta = (boundary + minutesPerWeek - current) % minutesPerWeek;
        const unsigned distance = delta ? delta : minutesPerWeek;
        if (!best || distance < *best) best = distance;
    };
    for (unsigned d = 0; d < 7; ++d) {
        if (!(c.days & (1u << d))) continue;
        const auto start = c.time ? c.time->from : 0;
        const auto end = c.time ? c.time->until : minutesPerDay;
        consider(d * minutesPerDay + start);
        consider(d * minutesPerDay + end + (start > end ? minutesPerDay : 0));
    }
    return best;
}
struct Entry {
    std::string id; // occurrence identity local to the playlist, not a wallpaper instance
    swselection::Selection selection;
    std::optional<Duration> duration;
    Conditions conditions;
    // Preserve explicit assignment-local edits, including migrated single
    // wallpaper overrides. The multi-entry editor need not expose these.
    swparam::Overrides parameters;
};
struct Playlist {
    Order order = Order::Sequential;
    Duration duration{std::chrono::minutes(30)};
    std::vector<Entry> items;
};
inline bool valid_id(std::string_view id) {
    return !id.empty() && id.size() <= 64 && std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}
inline bool valid_duration(Duration d) { return d >= std::chrono::seconds(1) && d <= std::chrono::hours(24) && d.count() % 1000 == 0; }
inline void validate(const Playlist& p) {
    if ((p.order != Order::Sequential && p.order != Order::Shuffle) || !valid_duration(p.duration) || p.items.empty() || p.items.size() > maxItems) throw std::invalid_argument("Invalid playlist");
    std::set<std::string> ids;
    for (const auto& item : p.items) {
        if (!valid_id(item.id) || !ids.insert(item.id).second || (item.duration && !valid_duration(*item.duration)) || !valid(item.conditions)) throw std::invalid_argument("Invalid playlist entry");
        swselection::validate(item.selection, swparam::label_valid);
        swparam::validate_overrides(item.parameters);
    }
}
inline bool same_appearance(const Entry& a, const Entry& b) {
    return swselection::same(a.selection, b.selection) && swparam::same_overrides(a.parameters, b.parameters);
}
inline bool same(const Entry& a, const Entry& b) {
    return a.id == b.id && same_appearance(a, b) && a.duration == b.duration && same(a.conditions, b.conditions);
}
inline bool same(const Playlist& a, const Playlist& b) {
    return a.order == b.order && a.duration == b.duration && a.items.size() == b.items.size() && std::equal(a.items.begin(), a.items.end(), b.items.begin(), [](const auto& x, const auto& y) { return same(x, y); });
}
inline std::optional<size_t> find(const Playlist& p, std::string_view id) {
    for (size_t i = 0; i < p.items.size(); ++i) if (p.items[i].id == id) return i;
    return {};
}
inline std::vector<Duration> durations(const Playlist& p) {
    std::vector<Duration> out;
    out.reserve(p.items.size());
    for (const auto& item : p.items) out.push_back(item.duration.value_or(p.duration));
    return out;
}
inline std::optional<unsigned> next_boundary(const Playlist& p, CivilMinute now) {
    std::optional<unsigned> best;
    for (const auto& item : p.items) {
        auto boundary = next_boundary(item.conditions, now);
        if (boundary && (!best || *boundary < *best)) best = boundary;
    }
    return best;
}
struct Request { uint64_t token; Entry entry; };
// A playlist has no independent global identity and belongs to its display.
// The same Session handles one entry, multiple entries and timed conditions.
class Session {
    Playlist playlist;
    swplayback::Policy policy;
    std::optional<CivilMinute> observed;
    std::vector<bool> mask;
    std::optional<uint64_t> inFlight;
    uint64_t sequence = 0;
    bool cyclingPaused = false;
    bool lastEligible = false;
    static Playlist checked(Playlist p) { validate(p); return p; }
    void update_mask(CivilMinute civil, Clock::time_point now) {
        if (observed && same(*observed, civil)) return;
        mask.clear();
        for (const auto& item : playlist.items) mask.push_back(matches(item.conditions, civil));
        policy.set_allowed(mask, now);
        observed = civil;
    }
public:
    explicit Session(Playlist p, unsigned seed) : playlist(checked(std::move(p))), policy(durations(playlist), playlist.order, seed) {}
    void configure(Playlist next, Clock::time_point now) {
        validate(next);
        if (inFlight) throw std::logic_error("Drain pending playback switch before editing playlist");
        if (same(playlist, next)) return;
        std::vector<std::optional<size_t>> mapping;
        for (const auto& old : playlist.items) {
            auto index = find(next, old.id);
            if (index && !same_appearance(old, next.items[*index])) index.reset();
            mapping.push_back(index);
        }
        policy = policy.remapped(durations(next), next.order, mapping, now);
        playlist = std::move(next);
        observed.reset();
        mask.clear();
    }
    const Entry* active() const { return policy.active() ? &playlist.items[*policy.active()] : nullptr; }
    size_t eligible_count() const { return static_cast<size_t>(std::count(mask.begin(), mask.end(), true)); }
    bool active_eligible() const { return policy.active() && *policy.active() < mask.size() && mask[*policy.active()]; }
    bool cycling_paused() const { return cyclingPaused; }
    bool can_next() const { return observed && policy.can_next(); }
    bool can_previous() const { return observed && policy.can_previous(); }
    void next() { if (observed) policy.next(); }
    void previous() { if (observed) policy.previous(); }
    void retry(std::string_view id) { if (auto index = find(playlist, id)) policy.retry(*index); }
    void suspend(Clock::time_point now) { policy.observe(now, false); lastEligible = false; }
    void set_paused(bool pause, Clock::time_point now) {
        if (pause != cyclingPaused) {
            if (pause && lastEligible) policy.observe(now, true);
            suspend(now);
        }
        cyclingPaused = pause;
    }
    std::optional<Request> poll(Clock::time_point now, CivilMinute civil, bool outputEligible, bool editing = false) {
        if (!valid(civil)) throw std::invalid_argument("Invalid civil time");
        if (inFlight) return {}; // host must drain before changing eligibility
        if (!outputEligible || editing) suspend(now);
        update_mask(civil, now);
        lastEligible = outputEligible && !editing && !cyclingPaused;
        auto index = policy.poll(now, outputEligible && !editing, cyclingPaused);
        if (!index) return {};
        if (sequence == std::numeric_limits<uint64_t>::max()) { policy.cancel(now); throw std::overflow_error("Playback request ID exhausted"); }
        inFlight = ++sequence;
        return Request{*inFlight, playlist.items[*index]};
    }
    bool complete(uint64_t token, bool published, Clock::time_point now) {
        if (inFlight != token) return false;
        policy.complete(*policy.requested(), published, now);
        inFlight.reset();
        return true;
    }
    bool cancel(uint64_t token, Clock::time_point now) {
        if (inFlight != token) return false;
        policy.cancel(now);
        inFlight.reset();
        return true;
    }
    std::optional<Clock::time_point> deadline() const { return observed && lastEligible ? policy.deadline() : std::nullopt; }
    std::optional<unsigned> boundary(CivilMinute now) const { return next_boundary(playlist, now); }
};
}
