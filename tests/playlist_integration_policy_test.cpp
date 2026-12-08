#include "playlist.h"
#include <iostream>
#include <stdexcept>
using namespace swplaylist;
int main() {
    unsigned checks = 0;
    auto check = [&](bool value) {
        ++checks;
        if (!value) throw std::runtime_error("Integration policy assertion " + std::to_string(checks));
    };
    const auto start = Clock::time_point{};
    const CivilMinute noon{0, 720};
    const auto seconds = [](int n) { return std::chrono::seconds(n); };
    auto make = [] {
        Playlist p;
        p.items[0].id = "day";
        p.items[0].selection.wallpaper = "bundled:aurora";
        p.items[0].conditions.time = TimeRange{420, 1140};
        p.items.push_back({"night", {"bundled:horizon", {}}, {}, {127, TimeRange{1140, 420}}, {}});
        return p;
    };
    {
        auto p = make();
        Session session(p, 42);
        auto day = session.poll(start, noon, true);
        check(day && day->entry.id == "day");
        check(session.complete(day->token, true, start));
        check(!session.deadline());
        p.items[0].selection.preset = {swselection::PresetKind::Authored, "Night"};
        session.configure(p, start + seconds(1));
        session.suspend(start + seconds(2));
        check(!session.poll(start + seconds(10), noon, false));
        check(!session.poll(start + seconds(11), noon, true, true));
        session.set_paused(true, start + seconds(12));
        auto updated = session.poll(start + seconds(13), noon, true);
        check(updated && updated->entry.id == "day" && updated->entry.selection.preset.key == "Night");
        check(session.cancel(updated->token, start + seconds(14)));
        auto retry = session.poll(start + seconds(15), noon, true);
        check(retry && retry->entry.id == "day");
        check(session.complete(retry->token, true, start + seconds(15)));
        session.set_paused(false, start + seconds(16));
        auto night = session.poll(start + seconds(17), CivilMinute{0, 1140}, true);
        check(night && night->entry.id == "night");
        check(session.complete(night->token, true, start + seconds(17)));
    }
    {
        auto p = make();
        p.items[0].conditions = {};
        p.items[1].conditions = {};
        p.duration = seconds(30);
        Session session(p, 2);
        auto day = session.poll(start, noon, true);
        check(day && session.complete(day->token, true, start));
        auto night = session.poll(start + seconds(30), noon, true);
        check(night && night->entry.id == "night");
        check(session.complete(night->token, false, start + seconds(30)));
        check(!session.poll(start + seconds(31), noon, true));
        p.items[1].selection.preset = {swselection::PresetKind::Authored, "Repaired"};
        session.configure(p, start + seconds(32));
        auto repaired = session.poll(start + seconds(33), noon, true);
        check(repaired && repaired->entry.id == "night");
    }
    {
        Playlist p;
        Session session(p, 1);
        auto initial = session.poll(start, noon, true);
        check(initial && session.complete(initial->token, true, start));
        session.refresh_default(start + seconds(1));
        auto again = session.poll(start + seconds(2), noon, true);
        check(again && again->entry.id == initial->entry.id);
    }
    {
        Playlist p;
        const std::string id = "{00000000-0000-0000-0000-000000000001}";
        p.items[0].selection = {"bundled:aurora", {swselection::PresetKind::User, id}};
        Session session(p, 1);
        auto initial = session.poll(start, noon, true);
        check(initial && session.complete(initial->token, true, start));
        session.refresh_presets({"{00000000-0000-0000-0000-000000000002}"}, start + seconds(1));
        check(!session.poll(start + seconds(2), noon, true));
        session.refresh_presets({id}, start + seconds(3));
        auto refreshed = session.poll(start + seconds(4), noon, true);
        check(refreshed && refreshed->entry.id == initial->entry.id);
    }
    std::cout << "Playlist integration policy: " << checks << " assertions passed\n";
}
