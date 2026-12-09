#pragma once
// Editor-only language preference and catalogue selection.
//
// Language is a property of the application, not of a wallpaper profile, so it
// lives in its own document and never in multi.toml or appearance.toml. Changing
// it therefore cannot disturb an unsaved profile or appearance draft, which is
// what the "preserve unsaved settings when changing language" rule asks for.
//
// The preference text is never used to build a path. A stored tag is matched
// against the installed manifest and only the matched manifest entry becomes a
// filename, so a hand-edited preference cannot point the loader elsewhere.
#include "swlocale.h"
#include "locale_win.h"
#include "config_toml.h"
#include "file_io.h"
#include "utf8_path.h"
#include <algorithm>
#include <cstddef>
#include <format>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
namespace swlang {
inline constexpr size_t max_bytes = 4096;
inline constexpr const char* system_tag = "system";
// The source language. English strings are compiled in, so this tag needs no
// catalogue file and must resolve even when the machine has no translations.
inline constexpr const char* source_tag = "en";
inline constexpr const char* catalogue_folder = "locales";
// A catalogue name, not a locale object: language, optional script, optional
// region, in that order. It is deliberately narrow because the stem becomes a
// filename in the installed folder.
inline bool valid_tag(std::string_view tag) {
    const auto lower = [](std::string_view s) {
        for (char c : s)
            if (c < 'a' || c > 'z') return false;
        return !s.empty();
    };
    // BCP 47 writes scripts in title case: zh-Hans, zh-Hant.
    const auto script = [&](std::string_view s) { return s.size() == 4 && s[0] >= 'A' && s[0] <= 'Z' && lower(s.substr(1)); };
    const auto region = [](std::string_view s) {
        for (char c : s)
            if (s.size() == 2 ? (c < 'A' || c > 'Z') : (c < '0' || c > '9')) return false;
        return s.size() == 2 || s.size() == 3;
    };
    const auto dash = tag.find('-');
    const auto language = tag.substr(0, dash == std::string_view::npos ? tag.size() : dash);
    if (language.size() < 2 || language.size() > 3 || !lower(language)) return false;
    if (dash == std::string_view::npos) return true;
    const std::string_view rest = tag.substr(dash + 1);
    if (rest.empty()) return false;
    const auto tail = rest.find('-');
    const auto head = rest.substr(0, tail == std::string_view::npos ? rest.size() : tail);
    if (script(head)) return tail == std::string_view::npos || region(rest.substr(tail + 1));
    return tail == std::string_view::npos && region(head);
}
struct Preferences {
    // "system" defers to the OS interface language, an explicit tag names an
    // installed catalogue and is honoured only while that catalogue exists.
    std::string language = system_tag;
};
inline bool same(const Preferences& a, const Preferences& b) { return a.language == b.language; }
inline void validate(const Preferences& p) {
    if (p.language != system_tag && !valid_tag(p.language)) throw std::runtime_error("Invalid language preference");
}
inline std::string serialize(const Preferences& p) {
    validate(p);
    return swconfig::serialize(toml::table{{"version", 1}, {"language", p.language}}, max_bytes);
}
inline Preferences parse(std::string bytes) {
    const auto t = swconfig::parse(bytes, max_bytes);
    swconfig::version(t, 1);
    Preferences p;
    for (const auto& [key, node] : t) {
        const auto k = key.str();
        if (k == "version") continue;
        if (k == "language")
            p.language = swconfig::exact<std::string>(node, k);
        else
            swconfig::unknown(k);
    }
    validate(p);
    return p;
}
inline Preferences load(const std::filesystem::path& path) { return parse(swfile::read(path, max_bytes, "language file")); }
inline std::filesystem::path default_path(const std::filesystem::path& directory) { return directory / L"language.toml"; }

// Formats a translated message, falling back to the source text when a translation
// has a placeholder the arguments cannot satisfy. A catalogue is not allowed to
// turn a render into a crash, and msgfmt --check-format already rejects the obvious
// cases at build time, so this only covers what slips through.
template <class... A>
std::string format_or(std::string_view translated, std::string_view source, const A&... args) {
    try {
        return std::vformat(std::string(translated), std::make_format_args(args...));
    } catch (const std::format_error&) {
        return std::vformat(std::string(source), std::make_format_args(args...));
    }
}
// The trusted catalogue manifest. A catalogue is a regular, non-symlinked
// .mo file whose stem is a valid tag, so a stray or redirected file in the
// folder is ignored rather than loaded. English is always offered and never
// needs a file, which is why it is the first entry.
inline std::vector<std::string> installed(const std::filesystem::path& directory) {
    std::vector<std::string> tags{source_tag};
    const auto folder = directory / swutf8::widen(catalogue_folder);
    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& entry = *it;
        std::error_code stat_error;
        const auto status = entry.symlink_status(stat_error);
        if (stat_error || !std::filesystem::is_regular_file(status)) continue;
        if (entry.path().extension() != L".mo") continue;
        // u8string() is std::u8string in C++20 and later, so the bytes cross the
        // boundary explicitly rather than by an iterator conversion.
        const std::string tag = swutf8::bytes(entry.path().stem().u8string());
        if (tag != source_tag && valid_tag(tag)) tags.push_back(tag);
    }
    std::sort(tags.begin() + 1, tags.end());
    return tags;
}
// Preference plus an ordered preference list, so the resolution rule is
// testable without touching the operating system.
inline std::string resolve(const std::string& preference, const std::vector<std::string>& available, const std::vector<std::string>& preferred) {
    if (preference != system_tag && valid_tag(preference)) {
        if (preference == source_tag) return source_tag;
        if (std::find(available.begin(), available.end(), preference) != available.end()) return preference;
    }
    return swlocale::choose_language(preferred.empty() ? std::vector<std::string>{source_tag} : preferred, available);
}
inline std::string resolve(const std::string& preference, const std::vector<std::string>& available) {
    return resolve(preference, available, swlocale::system_languages());
}
// The live translator. A change is a whole-catalogue swap, so a rejected
// catalogue leaves the previous one serving the frame that is already drawn.
struct Localisation {
    swlocale::Catalog catalog;
    std::string language = source_tag, error;
    std::vector<std::string> available{source_tag};
    bool english() const noexcept { return language == source_tag; }
    // Returns true when the requested language is now active. False means the
    // install has no usable catalogue for it: errorText explains why in English
    // and the previous catalogue stays loaded. The caller must not persist a
    // failed change, and must not overwrite a working preference with it.
    bool apply(const std::filesystem::path& directory, const std::string& preference) {
        error.clear();
        available = installed(directory);
        const auto target = resolve(preference, available);
        if (target == language) return true;
        if (target == source_tag) {
            catalog = swlocale::Catalog{};
            language = target;
            return true;
        }
        try {
            auto next = swlocale::Catalog::load(directory / swutf8::widen(catalogue_folder) / swutf8::widen(target + ".mo"), target);
            catalog = std::move(next);
            language = target;
            return true;
        } catch (const std::exception& e) {
            error = "Could not load the " + target + " translation catalogue: " + e.what();
            return false;
        }
    }
    std::string tr(std::string_view english) const { return catalog.tr(english); }
    // ID-keyed messages: the catalogue is looked up by stable ID, and the source
    // text stays in code as the fallback, so English works with no catalogue.
    std::string tri(std::string_view id, std::string_view english) const {
        const auto result = catalog.lookup(id);
        return result.empty() ? std::string(english) : result;
    }
    std::string trc(std::string_view context, std::string_view english) const { return catalog.trc(context, english); }
    std::string label(std::string_view english, std::string_view id) const { return catalog.label(english, id); }
};
}
