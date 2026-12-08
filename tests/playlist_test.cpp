#include "playlist.h"
#include <cstdlib>
#include <iostream>
using namespace swplaylist;
using namespace std::chrono_literals;
static unsigned checks = 0;
#define CHECK(x)                                                               \
    do {                                                                       \
        ++checks;                                                              \
        if (!(x)) {                                                            \
            std::cerr << "Failure at line " << __LINE__ << ": " << #x << '\n'; \
            std::exit(1);                                                      \
        }                                                                      \
    } while (false)
static Entry entry(std::string id, std::string wallpaper, Conditions conditions = {}) {
    return {std::move(id), {std::move(wallpaper), {}}, {}, conditions, {}};
}
int main() {
    const auto t = Clock::time_point{};
    const Conditions day{127, TimeRange{420, 1140}}, night{127, TimeRange{1140, 420}};
    const Conditions friday{1u << 4, TimeRange{1320, 120}}, weekdays{31, {}}, always{};
    CHECK(!next_boundary(always, {0, 0}));
    CHECK(next_boundary(day, {0, 419}) == 1);
    CHECK(next_boundary(night, {0, 420}) == 720);
    CHECK(next_boundary(friday, {4, 1320}) == 240);
    CHECK(matches(friday, {5, 119}) && !matches(friday, {5, 120}));
    CHECK(!matches(friday, {4, 60}));
    CHECK(next_boundary(weekdays, {0, 0}) == 7200);
    // Independent brute-force reference: check every minute of a whole week,
    // including overnight and weekend rollover. Compare the next transition.
    for (const auto& c : {day, night, friday, weekdays, Conditions{64, TimeRange{1320, 60}}, Conditions{127, TimeRange{0, 1440}}, Conditions{127, TimeRange{60, 0}}}) {
        std::vector<bool> truth(minutesPerWeek);
        const auto from = c.time ? c.time->from : 0u;
        const auto until = c.time ? c.time->until : minutesPerDay;
        const unsigned length = from < until ? until - from : minutesPerDay - from + until;
        for (unsigned d = 0; d < 7; ++d)
            if (c.days & (1u << d))
                for (unsigned i = 0; i < length; ++i) truth[(d * minutesPerDay + from + i) % minutesPerWeek] = true;
        std::vector<unsigned> transitions;
        for (unsigned i = 0; i < minutesPerWeek; ++i)
            if (truth[i] != truth[(i + minutesPerWeek - 1) % minutesPerWeek]) transitions.push_back(i);
        for (unsigned i = 0; i < minutesPerWeek; ++i) {
            const CivilMinute civil{i / minutesPerDay, i % minutesPerDay};
            CHECK(matches(c, civil) == truth[i]);
            auto next = std::upper_bound(transitions.begin(), transitions.end(), i);
            const auto expected = transitions.empty() ? std::optional<unsigned>{} : std::optional<unsigned>{next == transitions.end() ? transitions.front() + minutesPerWeek - i : *next - i};
            CHECK(next_boundary(c, civil) == expected);
        }
    }
    Playlist p{Order::Sequential, 30s, {entry("day", "bundled:horizon", day), entry("night", "bundled:aurora", night)}};
    p.items[1].selection.preset = {swselection::PresetKind::Authored, "Night"};
    Session s(p, 1);
    auto r = s.poll(t, {0, 420}, true);
    CHECK(r && r->entry.id == "day");
    CHECK(!s.active());
    CHECK(s.complete(r->token, true, t));
    CHECK(s.active()->id == "day");
    CHECK(!s.deadline());
    CHECK(!s.poll(t + 2h, {0, 540}, true));
    CHECK(!s.deadline());
    CHECK(s.eligible_count() == 1 && s.active_eligible() && !s.can_next());
    CHECK(!s.poll(t + 12h, {0, 1140}, true, true)); // editing pins the active selection
    CHECK(s.active()->id == "day" && !s.active_eligible());
    CHECK(!s.deadline());
    r = s.poll(t + 12h + 1s, {0, 1140}, true);
    CHECK(r && r->entry.id == "night");
    auto old = r->token;
    CHECK(s.complete(old, true, t + 12h + 1s));
    CHECK(!s.complete(old, true, t + 12h + 1s));
    CHECK(!s.can_previous());
    CHECK(!s.poll(t + 12h + 2s, {0, 1140}, true));
    CHECK(!s.deadline());
    CHECK(!s.poll(t + 24h, {1, 420}, false));
    r = s.poll(t + 24h + 1s, {1, 420}, true);
    CHECK(r && r->entry.id == "day");
    CHECK(s.cancel(r->token, t + 24h + 1s));
    r = s.poll(t + 24h + 2s, {1, 420}, true);
    CHECK(r && r->entry.id == "day");
    CHECK(s.complete(r->token, true, t + 24h + 2s));
    // No eligible item: retain the actual current selection, no auto retry.
    auto gap = p;
    gap.items[1].conditions = {127, TimeRange{1200, 420}};
    s.configure(gap, t + 25h);
    CHECK(!s.poll(t + 25h, {1, 1170}, true));
    CHECK(s.active()->id == "day" && !s.active_eligible());
    CHECK(s.eligible_count() == 0 && !s.deadline());
    r = s.poll(t + 26h, {1, 1200}, true);
    CHECK(r && r->entry.id == "night");
    CHECK(s.complete(r->token, false, t + 26h));
    CHECK(!s.deadline());
    CHECK(!s.poll(t + 27h, {1, 1260}, true));
    CHECK(!s.poll(t + 36h, {2, 420}, true));
    CHECK(!s.poll(t + 48h, {2, 1200}, true)); // quarantine survived eligibility changes
    s.retry("night");
    r = s.poll(t + 48h, {2, 1200}, true);
    CHECK(r && r->entry.id == "night");
    CHECK(s.complete(r->token, true, t + 48h));
    // Multiple eligible items; ordinary order, duration and history survive edits.
    Playlist q{Order::Sequential, 30s, {entry("a", "bundled:aurora"), entry("b", "bundled:aurora"), entry("c", "bundled:paper")}};
    q.items[1].selection.preset = {swselection::PresetKind::User, "{abcd0000-0000-0000-0000-000000000001}"};
    q.items[0].parameters = {{"gain", .5f}};
    Session v(q, 2);
    r = v.poll(t, {0, 0}, true);
    CHECK(r && r->entry.id == "a");
    CHECK(v.complete(r->token, true, t));
    CHECK(v.deadline() == t + 30s);
    CHECK(!v.poll(t + 5s, {0, 0}, true));
    auto edit = q;
    edit.items[0].duration = 40s;
    std::swap(edit.items[1], edit.items[2]);
    v.configure(edit, t + 10s);
    CHECK(!v.poll(t + 10s, {0, 0}, true));
    CHECK(v.active()->id == "a" && v.deadline() == t + 40s);
    v.set_paused(true, t + 15s);
    CHECK(!v.poll(t + 1h, {0, 60}, true));
    CHECK(!v.deadline());
    v.next();
    r = v.poll(t + 1h, {0, 60}, true);
    CHECK(r && r->entry.id == "c");
    CHECK(v.complete(r->token, true, t + 1h));
    CHECK(v.can_previous());
    v.previous();
    CHECK(!v.poll(t + 1h + 1s, {0, 60}, true, true));
    r = v.poll(t + 1h + 2s, {0, 60}, true);
    CHECK(r && r->entry.id == "a");
    CHECK(v.complete(r->token, true, t + 1h + 2s));
    v.set_paused(false, t + 1h + 3s);
    CHECK(!v.poll(t + 1h + 3s, {0, 60}, true));
    CHECK(v.deadline() == t + 1h + 43s);
    edit.items[0].parameters = {{"gain", .7f}};
    v.configure(edit, t + 1h + 4s);
    CHECK(v.active() && v.active()->id == "a");
    r = v.poll(t + 1h + 4s, {0, 60}, true);
    CHECK(r && r->entry.id == "a" && r->entry.parameters == edit.items[0].parameters);
    bool busy = false;
    try {
        v.configure(q, t + 1h + 4s);
    } catch (const std::logic_error&) {
        busy = true;
    }
    CHECK(busy);
    CHECK(v.complete(r->token, true, t + 1h + 4s));
    // Editing the active occurrence must reactivate it, not jump to an unrelated
    // entry. Occurrence identity (the entry ID) is separate from appearance.
    {
        Playlist e{Order::Sequential, 30s, {entry("a", "bundled:aurora"), entry("b", "bundled:paper"), entry("c", "bundled:horizon")}};
        Session x(e, 7);
        auto r0 = x.poll(t, {0, 0}, true);
        CHECK(r0 && r0->entry.id == "a");
        CHECK(x.complete(r0->token, true, t));
        CHECK(x.deadline() == t + 30s);
        // A preset change on the active occurrence keeps it active and restarts its
        // deadline, because the timer described the previous appearance.
        auto presetEdit = e;
        presetEdit.items[0].selection.preset = {swselection::PresetKind::Authored, "Boreal"};
        x.configure(presetEdit, t + 10s);
        CHECK(x.active() && x.active()->id == "a");
        CHECK(x.active()->selection.preset.key == "Boreal");
        auto r1 = x.poll(t + 10s, {0, 0}, true);
        CHECK(r1 && r1->entry.id == "a");
        CHECK(x.complete(r1->token, true, t + 10s));
        CHECK(x.deadline() == t + 40s);
        // A duration-only edit preserves elapsed time instead of restarting it.
        auto durationEdit = presetEdit;
        durationEdit.items[0].duration = 40s;
        x.configure(durationEdit, t + 15s);
        CHECK(x.active() && x.active()->id == "a");
        // The timer is charged on the poll, as it is in the real loop. Five seconds
        // have elapsed since the republication, so the longer interval keeps 35 of
        // its 40 seconds rather than restarting or expiring.
        CHECK(!x.poll(t + 15s, {0, 0}, true));
        CHECK(x.deadline() == t + 50s);
        // Editing an inactive occurrence leaves the active one untouched.
        auto otherEdit = durationEdit;
        otherEdit.items[1].selection.preset = {swselection::PresetKind::Authored, "Boreal"};
        // A configure clears the civil-time observation, so the deadline is only
        // meaningful again after the next poll, exactly as in the runtime loop.
        x.configure(otherEdit, t + 16s);
        CHECK(x.active() && x.active()->id == "a");
        CHECK(!x.poll(t + 16s, {0, 0}, true));
        CHECK(x.deadline() == t + 50s);
        // Removing the active occurrence is the only edit that leaves no active
        // entry; it must not silently promote a neighbour without a poll.
        auto removed = durationEdit;
        removed.items.erase(removed.items.begin());
        x.configure(removed, t + 17s);
        CHECK(!x.active());
    }
    // Overlapping rules admit ordinary sequential/shuffle alternatives, not priorities.
    Playlist overlap{Order::Sequential, 10s, {entry("a", "bundled:aurora", day), entry("b", "bundled:paper", {127, TimeRange{600, 1200}}), entry("c", "bundled:horizon", night)}};
    Session w(overlap, 5);
    r = w.poll(t, {0, 600}, true);
    CHECK(r && r->entry.id == "a");
    CHECK(w.complete(r->token, true, t));
    CHECK(w.eligible_count() == 2);
    r = w.poll(t + 10s, {0, 600}, true);
    CHECK(r && r->entry.id == "b");
    CHECK(w.complete(r->token, true, t + 10s));
    CHECK(w.can_previous());
    r = w.poll(t + 11s, {0, 1200}, true);
    CHECK(r && r->entry.id == "c");
    CHECK(w.complete(r->token, true, t + 11s));
    CHECK(!w.can_previous() && !w.deadline());
    // One entry does not cycle, even after its nominal duration expires.
    Playlist single;
    single.items = {entry("one", "bundled:paper")};
    Session one(single, 3);
    r = one.poll(t, {0, 0}, true);
    CHECK(r && one.complete(r->token, true, t));
    CHECK(!one.deadline());
    CHECK(!one.poll(t + 100h, {4, 0}, true));
    auto rejects = [](const Playlist& x) {try{validate(x);return false;}catch(const std::exception&){return true;} };
    auto invalid = p;
    invalid.items.clear();
    CHECK(rejects(invalid));
    invalid = p;
    invalid.items[1].id = "day";
    CHECK(rejects(invalid));
    invalid = p;
    invalid.items[0].conditions.days = 0;
    CHECK(rejects(invalid));
    invalid = p;
    invalid.items[0].conditions.time = TimeRange{1, 1};
    CHECK(rejects(invalid));
    invalid = p;
    invalid.items[0].conditions.time = TimeRange{1440, 0};
    CHECK(rejects(invalid));
    invalid = p;
    invalid.duration = 1500ms;
    CHECK(rejects(invalid));
    invalid = p;
    invalid.items[0].selection.wallpaper = "instance:obsolete";
    CHECK(rejects(invalid));
    invalid = p;
    invalid.items[0].selection.preset = {swselection::PresetKind::User, "Night"};
    CHECK(rejects(invalid));
    invalid = p;
    invalid.items[0].parameters = {{"gain", .5f}, {"gain", .6f}};
    CHECK(rejects(invalid));
    CHECK(same(p, p));
    CHECK(!same(p, gap));
    std::cout << "Playlist: " << checks << " assertions passed\n";
}
