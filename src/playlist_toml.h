#pragma once
#include "playlist.h"
#include "parameter_toml.h"

namespace swplaylist {
inline unsigned read_minute(const toml::node& n, bool end) {
    const auto s = swconfig::exact<std::string>(n, end ? "until" : "from");
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    if (s.size() != 5 || s[2] != ':' || !digit(s[0]) || !digit(s[1]) || !digit(s[3]) || !digit(s[4])) throw std::runtime_error("Time must be HH:MM");
    const unsigned hour = (s[0] - '0') * 10 + s[1] - '0';
    const unsigned minute = (s[3] - '0') * 10 + s[4] - '0';
    if (minute >= 60 || hour > 24 || (hour == 24 && (!end || minute))) throw std::runtime_error("Playlist time out of range");
    return hour * 60 + minute;
}
inline std::string write_minute(unsigned minute) {
    const unsigned h = minute / 60, m = minute % 60;
    return std::string{char('0' + h / 10), char('0' + h % 10), ':', char('0' + m / 10), char('0' + m % 10)};
}
inline Duration read_duration(const toml::node& n) {
    const auto seconds = swconfig::exact<int64_t>(n, "duration_seconds");
    if (seconds < 1 || seconds > 86400) throw std::runtime_error("Playlist duration must be 1..86400 seconds");
    return std::chrono::seconds(seconds);
}
inline swselection::PresetRef read_preset(const toml::node& n) {
    const auto value = swconfig::exact<std::string>(n, "preset");
    using swselection::PresetKind;
    if (value == "default") return {};
    if (value.rfind("authored:", 0) == 0) return {PresetKind::Authored, value.substr(9)};
    if (value.rfind("user:", 0) == 0) return {PresetKind::User, value.substr(5)};
    throw std::runtime_error("Invalid playlist preset reference");
}
inline std::string write_preset(const swselection::PresetRef& p) {
    using swselection::PresetKind;
    switch (p.kind) {
    case PresetKind::Default: return "default";
    case PresetKind::Authored: return "authored:" + p.key;
    case PresetKind::User: return "user:" + swidentity::guid_key(p.key);
    }
    throw std::runtime_error("Invalid playlist preset reference");
}
inline constexpr std::string_view dayNames[] = {"mon", "tue", "wed", "thu", "fri", "sat", "sun"};
inline unsigned read_days(const toml::node& n) {
    const auto* a = n.as_array();
    if (!a || a->empty() || a->size() > 7) throw std::runtime_error("Playlist days must be a nonempty array of weekday names");
    unsigned mask = 0;
    for (const auto& node : *a) {
        auto day = swconfig::exact<std::string>(node, "days");
        unsigned i = 0;
        while (i < 7 && day != dayNames[i]) ++i;
        if (i == 7 || (mask & (1u << i))) throw std::runtime_error("Invalid or duplicate playlist day");
        mask |= 1u << i;
    }
    return mask;
}
inline Playlist read_playlist(const toml::node& node) {
    const auto* t = node.as_table();
    if (!t) throw std::runtime_error("playlist must be a table");
    // Start empty: the decoded items are the whole list, and the default value of
    // Playlist already holds the single follow-catalogue assignment.
    Playlist p{Order::Sequential, Duration{std::chrono::minutes(30)}, {}};
    for (const auto& [key, n] : *t) {
        if (key.str() == "order") {
            auto order = swconfig::exact<std::string>(n, "order");
            if (order == "sequential")
                p.order = Order::Sequential;
            else if (order == "shuffle")
                p.order = Order::Shuffle;
            else
                throw std::runtime_error("Unknown playlist order");
        } else if (key.str() == "duration_seconds")
            p.duration = read_duration(n);
        else if (key.str() != "items")
            swconfig::unknown(key.str());
    }
    const auto* items = swconfig::required(*t, "items").as_array();
    if (!items || items->empty() || items->size() > maxItems) throw std::runtime_error("Playlist items must be a nonempty array of tables");
    for (const auto& n : *items) {
        const auto* t = n.as_table();
        if (!t) throw std::runtime_error("Playlist item must be a table");
        Entry item;
        item.id = swconfig::exact<std::string>(swconfig::required(*t, "id"), "id");
        item.selection.wallpaper = swconfig::exact<std::string>(swconfig::required(*t, "wallpaper"), "wallpaper");
        std::optional<unsigned> from, until;
        for (const auto& [key, value] : *t) {
            if (key.str() == "preset")
                item.selection.preset = read_preset(value);
            else if (key.str() == "duration_seconds")
                item.duration = read_duration(value);
            else if (key.str() == "from")
                from = read_minute(value, false);
            else if (key.str() == "until")
                until = read_minute(value, true);
            else if (key.str() == "days")
                item.conditions.days = read_days(value);
            else if (key.str() == "parameters")
                item.parameters = swparam::read_overrides(value);
            else if (key.str() != "id" && key.str() != "wallpaper")
                swconfig::unknown(key.str());
        }
        if (bool(from) != bool(until)) throw std::runtime_error("Playlist time condition requires both from and until");
        if (from) item.conditions.time = TimeRange{*from, *until};
        p.items.push_back(std::move(item));
    }
    validate(p);
    return p;
}
inline toml::table write_playlist(const Playlist& p) {
    validate(p);
    toml::table t;
    if (p.order != Order::Sequential) t.insert("order", "shuffle");
    if (p.duration != std::chrono::minutes(30)) t.insert("duration_seconds", std::chrono::duration_cast<std::chrono::seconds>(p.duration).count());
    toml::array items;
    for (const auto& item : p.items) {
        toml::table entry;
        entry.insert("id", item.id);
        entry.insert("wallpaper", item.selection.wallpaper);
        if (item.selection.preset.kind != swselection::PresetKind::Default) entry.insert("preset", write_preset(item.selection.preset));
        if (item.duration) entry.insert("duration_seconds", std::chrono::duration_cast<std::chrono::seconds>(*item.duration).count());
        if (item.conditions.time) {
            entry.insert("from", write_minute(item.conditions.time->from));
            entry.insert("until", write_minute(item.conditions.time->until));
        }
        if (item.conditions.days != 127) {
            toml::array days;
            for (unsigned i = 0; i < 7; ++i)
                if (item.conditions.days & (1u << i)) days.push_back(std::string(dayNames[i]));
            entry.insert("days", std::move(days));
        }
        if (!item.parameters.empty()) entry.insert("parameters", swparam::write_overrides(item.parameters));
        items.push_back(std::move(entry));
    }
    t.insert("items", std::move(items));
    return t;
}
}
