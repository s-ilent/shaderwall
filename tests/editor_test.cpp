#include "../src/editor_model.h"
#include "utf8_path.h"
#include <cassert>
#include <iostream>
int main(int argc, char** argv) {
    using namespace sweditor;
    int n = 0;
    auto check = [&](bool b) {assert(b);++n; };
    auto rejects = [&](auto fn) {bool bad=false;try{fn();}catch(const std::exception&){bad=true;}check(bad); };
    Config c;
    auto id = std::string("\\\\?\\DISPLAY#DELL"), id2 = std::string("\\\\?\\DISPLAY#EVE");
    c.defaults.fps = 17;
    c.defaults.pauseGpu = true;
    c.defaults.gpuBudget = 50;
    c.defaultPlaylist.items[0].selection.wallpaper = "bundled:aurora";
    check(add(c, id) == 0);
    check(c.outputs[0].settings.fps == 17);
    check(swplaylist::same(c.outputs[0].playlist, c.defaultPlaylist));
    check(find(c, "\\\\?\\display#dell") == 0);
    rejects([&] { add(c, id); });
    rejects([&] { add(c, "primary"); });
    check(c.outputs.size() == 1);
    check(add(c, id2) == 1);
    check(c.outputs[1].name != c.outputs[0].name);
    c.outputs[0].settings.hdr = false;
    c.outputs[0].settings.fps = 30;
    c.outputs[0].playlist.items[0].selection.wallpaper = "bundled:horizon";
    reset_override(c, 0);
    check(c.outputs[0].settings.hdr && c.outputs[0].settings.fps == 17 && c.outputs[0].settings.monitor == id);
    check(swplaylist::same(c.outputs[0].playlist, c.defaultPlaylist));
    auto original = c;
    auto changed = c;
    changed.outputs[0].settings.fps = 22;
    changed.defaults.pause = false;
    changed.defaults.gpuBudget = 75;
    check(live_compatible(original, changed));
    changed.outputs[0].settings.scale = .25;
    check(live_compatible(original, changed));
    changed = original;
    changed.outputs[0].settings.hdr = false;
    check(live_compatible(original, changed));
    changed = original;
    changed.defaults.gpuBudget = 0;
    check(live_compatible(original, changed));
    check(live_compatible(changed, original));
    changed = original;
    changed.defaults.pauseGpu = false;
    check(!live_compatible(original, changed));
    changed = original;
    changed.outputs[0].playlist.items[0].selection.wallpaper = "bundled:horizon";
    check(live_compatible(original, changed));
    changed = original;
    changed.all = false;
    check(!live_compatible(original, changed));
    changed = original;
    changed.adapterBudget = 50;
    check(!live_compatible(original, changed));
    check(swmulti::parse(swmulti::serialize(changed)).adapterBudget == 50);
    check(swmulti::serialize(swmulti::parse(swmulti::serialize(c))) == swmulti::serialize(c));
    c.all = false;
    remove(c, 1);
    rejects([&] { remove(c, 0); });
    check(c.outputs.size() == 1);
    c.all = true;
    remove(c, 0);
    check(c.outputs.empty());
    // A bundled assignment resolves through the shipped catalogue; an unknown id
    // is rejected at the save boundary rather than silently drawing nothing.
    {
        const auto catalog = swdefaults::parse(std::string("version = 1\n[default]\nsdr = 'aurora'\nhdr = 'aurora'\n") + "[[bundled]]\nid = 'aurora'\nfile = 'aurora.hlsl'\ntitle = 'Aurora'\n");
        auto paths = Config{};
        paths.all = false;
        paths.defaultPlaylist.items[0].selection.wallpaper = "bundled:aurora";
        paths.outputs.push_back({"original", paths.defaults, paths.defaultPlaylist});
        paths.outputs[0].settings.monitor = id;
        auto rejects_paths = [&] {
            bool rejected = false;
            try {
                validate_paths(paths, fs::path("config/multi.toml"), fs::path("no-such-exe"), catalog);
            } catch (const std::exception&) {
                rejected = true;
            }
            return rejected;
        };
        // Known id: accepted by the catalogue, then failed only because the
        // fixture install has no payload on disk.
        check(rejects_paths());
        paths.defaultPlaylist.items[0].selection.wallpaper = "bundled:missing";
        paths.outputs[0].playlist.items[0].selection.wallpaper = "bundled:missing";
        check(rejects_paths());
        const auto committed = paths;
        paths.outputs[0].playlist.duration = std::chrono::minutes(60);
        validate_paths(paths, fs::path("config/multi.toml"), fs::path("no-such-exe"), catalog, &committed);
        check(true);
        paths.defaultPlaylist.items[0].selection.wallpaper = swselection::defaultWallpaper;
        paths.outputs[0].playlist.items[0].selection.wallpaper = swselection::defaultWallpaper;
        check(rejects_paths());
    }
    check(supported("test.GLSL"));
    check(supported("foo.swp"));
    check(!supported("foo.exe"));
    check(!supported("foo"));
    if (argc != 2) throw std::runtime_error("Pass an unused test file path");
    auto p = fs::path(swutf8::widen(argv[1]));
    if (fs::exists(p)) throw std::runtime_error("Test temp file already exists");
    check(!snapshot(p));
    check(!swfile::regular_file(p));
    check(!swfile::regular_file(p.parent_path()));
    {
        std::ofstream f(p);
        f << swmulti::serialize(c);
    }
    check(swfile::regular_file(p));
    check(!swfile::regular_file(p / "not-a-directory"));
    auto snap = snapshot(p);
    check(snap.has_value());
    assert_unchanged(p, snap);
    {
        std::ofstream f(p);
        f << "changed";
    }
    rejects([&] { assert_unchanged(p, snap); });
    fs::remove(p);
    check(!snapshot(p));
    rejects([&] { assert_unchanged(p, snap); });
    {
        std::ofstream f(p, std::ios::binary);
        f << std::string(swsettings::max_bytes + 1, 'x');
    }
    rejects([&] { snapshot(p); });
    check(snapshot(p, swmulti::maxDesktopProfileBytes)->size() == swsettings::max_bytes + 1);
    rejects([&] { swmulti::load(p); });
    rejects([&] { swsettings::load(p); });
    fs::remove(p);
    std::cout << "PASS editor model: " << n << " assertions\n";
}
