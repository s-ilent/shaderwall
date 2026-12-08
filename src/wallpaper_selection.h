#pragma once
#include "wallpaper_identity.h"
namespace swselection {
// A preset reference selects values, not another wallpaper or an application mode.
inline constexpr std::string_view defaultWallpaper = "default";
enum class PresetKind { Default,
    Authored,
    User };
struct PresetRef {
    PresetKind kind = PresetKind::Default;
    std::string key; // exact authored label or stable user GUID
};
struct Selection {
    std::string wallpaper; // concrete asset or explicit follow-default assignment
    PresetRef preset;
};
// The caller supplies the existing swparam::label_valid predicate at the
// authored-schema boundary rather than duplicating its metadata limits here.
template <class LabelValid>
inline void validate(const Selection& selection, LabelValid label_valid) {
    // The default follows the catalogue for the output mode. It is an
    // assignment choice, never a preset-store asset identity.
    if (selection.wallpaper == defaultWallpaper) {
        if (selection.preset.kind != PresetKind::Default || !selection.preset.key.empty())
            throw std::runtime_error("Resolve the default wallpaper before choosing a preset");
        return;
    }
    (void)swidentity::wallpaper_key(selection.wallpaper);
    const auto& ref = selection.preset;
    switch (ref.kind) {
    case PresetKind::Default:
        if (!ref.key.empty()) throw std::runtime_error("Default preset cannot have a key");
        return;
    case PresetKind::Authored:
        if (!label_valid(ref.key)) throw std::runtime_error("Invalid authored preset label");
        return;
    case PresetKind::User:
        (void)swidentity::guid_key(ref.key);
        return;
    }
    throw std::runtime_error("Invalid preset reference kind");
}
// Validated keys compare semantically; invalid draft equality is also safe
// and must not throw during dirty-state detection.
inline bool same_guid(std::string_view a, std::string_view b) {
    if (!swidentity::valid_guid(a) || !swidentity::valid_guid(b)) return a == b;
    auto fold = [](char c) { return c >= 'A' && c <= 'F' ? char(c - 'A' + 'a') : c; };
    return std::equal(a.begin(), a.end(), b.begin(), [&](char x, char y) { return fold(x) == fold(y); });
}
inline bool same_wallpaper(std::string_view a, std::string_view b) {
    const auto prefix = swidentity::libraryPrefix;
    if (a.rfind(prefix, 0) == 0 && b.rfind(prefix, 0) == 0)
        return same_guid(a.substr(prefix.size()), b.substr(prefix.size()));
    return a == b;
}
inline bool same(const PresetRef& a, const PresetRef& b) {
    return a.kind == b.kind && (a.kind == PresetKind::User ? same_guid(a.key, b.key) : a.key == b.key);
}
inline bool same(const Selection& a, const Selection& b) {
    return same_wallpaper(a.wallpaper, b.wallpaper) && same(a.preset, b.preset);
}
}
