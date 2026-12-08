#include "wallpaper_selection.h"
#include <cstdlib>
#include <iostream>
using namespace swselection;
static unsigned checks = 0;
#define CHECK(x)                                                          \
    do {                                                                  \
        ++checks;                                                         \
        if (!(x)) {                                                       \
            std::cerr << "Failure at " << __LINE__ << ": " << #x << '\n'; \
            std::exit(1);                                                 \
        }                                                                 \
    } while (false)
int main() {
    const std::string upper = "{ABCD0000-0000-0000-0000-000000000001}";
    const std::string lower = "{abcd0000-0000-0000-0000-000000000001}";
    const std::string other = "{abcd0000-0000-0000-0000-000000000002}";
    // This isolated test uses the UTF-8 rule; production passes the existing
    // shader parameter label validator, including its metadata size bound.
    auto label = [](const std::string& s) { return !s.empty() && swidentity::utf8(s); };
    auto good = [&](const Selection& s) { try { validate(s, label); return true; } catch (const std::runtime_error&) { return false; } };
    Selection plain{"bundled:aurora", {}};
    Selection authored{"bundled:aurora", {PresetKind::Authored, "Night"}};
    Selection user{"bundled:aurora", {PresetKind::User, upper}};
    CHECK(good({"default", {}}));
    CHECK(!good({"default", {PresetKind::Authored, "Night"}}));
    CHECK(!swidentity::valid_wallpaper("default"));
    CHECK(good(plain));
    CHECK(good(authored));
    CHECK(good(user));
    CHECK(!same(plain, authored));
    CHECK(!same(authored, user));
    auto changed = user;
    changed.preset.key = lower;
    CHECK(same(user, changed));
    changed.preset.key = other;
    CHECK(!same(user, changed));
    changed = authored;
    changed.preset.key = "night";
    CHECK(!same(authored, changed));
    changed = user;
    changed.wallpaper = "bundled:horizon";
    CHECK(!same(user, changed));
    Selection imported{"library:" + upper, {}};
    CHECK(good(imported));
    changed = imported;
    changed.wallpaper = "library:" + lower;
    CHECK(same(imported, changed));
    changed.wallpaper = "library:" + other;
    CHECK(!same(imported, changed));
    CHECK(good({"file:C:/shaders/a.hlsl", {}}));
    CHECK(good({"file:/tmp/a.hlsl", {}}));
    CHECK(!good({"file:relative.hlsl", {}}));
    CHECK(!good({"instance:night", {}}));
    CHECK(!good({"", {}}));
    CHECK(!good({"bundled:Aurora", {}}));
    CHECK(!good({"library:invalid", {}}));
    CHECK(!good({plain.wallpaper, {PresetKind::Default, "unexpected"}}));
    CHECK(!good({plain.wallpaper, {PresetKind::Authored, ""}}));
    CHECK(!good({plain.wallpaper, {PresetKind::Authored, "bad\nlabel"}}));
    CHECK(!good({plain.wallpaper, {PresetKind::User, "Night"}}));
    CHECK(!good({plain.wallpaper, {static_cast<PresetKind>(99), ""}}));
    CHECK(same(Selection{"library:broken", {}}, Selection{"library:broken", {}}));
    CHECK(!same(Selection{"library:broken", {}}, Selection{"library:BROKEN", {}}));
    CHECK(swidentity::wallpaper_key(imported.wallpaper) == "library:" + lower);
    CHECK(swidentity::guid_key(upper) == lower);
    std::cout << checks << " selection assertions passed\n";
}
