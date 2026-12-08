#include "playlist_migration.h"
#include <cstdlib>
#include <iostream>
using namespace swplaylist;
static unsigned checks;
#define CHECK(x)                                                               \
    do {                                                                       \
        ++checks;                                                              \
        if (!(x)) {                                                            \
            std::cerr << "Failure at line " << __LINE__ << ": " << #x << '\n'; \
            std::exit(1);                                                      \
        }                                                                      \
    } while (false)
int main() {
    namespace fs = std::filesystem;
    const auto profile = fs::absolute(fs::path("fixture-dir") / "profile.toml");
    const swparam::Overrides overrides{{"gain", .5f}, {"mode", std::string("Two-colour")}};
    const auto unknown = [](const fs::path&) -> std::optional<std::string> { return {}; };
    auto p = migrate_legacy("", overrides, profile, unknown);
    CHECK(p.items.size() == 1 && p.items[0].selection.wallpaper == "default");
    CHECK(swparam::same_overrides(p.items[0].parameters, overrides));
    p = migrate_legacy("bundled:aurora", overrides, profile, unknown);
    CHECK(p.items[0].selection.wallpaper == "bundled:aurora");
    const std::string old = swutf8::bytes(u8"../壁紙/missing.hlsl");
    const auto expected = (profile.parent_path() / swutf8::widen(old)).lexically_normal();
    p = migrate_legacy(old, overrides, profile, unknown);
    CHECK(p.items[0].selection.wallpaper == "file:" + swutf8::path(expected));
    CHECK(swparam::same_overrides(p.items[0].parameters, overrides));
    const std::string guid = "library:{abcd0000-0000-0000-0000-000000000001}";
    p = migrate_legacy(old, overrides, profile, [&](const fs::path& path) -> std::optional<std::string> { return path == expected ? std::optional<std::string>{guid} : std::nullopt; });
    CHECK(p.items[0].selection.wallpaper == guid);
    CHECK(swparam::same_overrides(p.items[0].parameters, overrides));
    CHECK(same(p, migrate_legacy(old, overrides, profile, [&](const fs::path&) -> std::optional<std::string> { return guid; })));
    std::cout << "Playlist legacy migration: " << checks << " assertions passed\n";
}
