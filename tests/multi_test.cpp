#include "multi_settings.h"
#include "playlist_toml.h"
#include "utf8_path.h"
#include <cassert>
#include <iostream>
int main() {
    using namespace swmulti;
    unsigned n = 0;
    auto test = [&](bool yes) {assert(yes);++n; };
    try {
        auto reject = [&](const std::string& s) {try{(void)parse(s);return false;}catch(const std::runtime_error&){return true;} };
        auto c = parse("version=2\nmode='all'\n[defaults]\nfps=20\nscale=0.5\n[[monitors]]\nname='dell'\ndevice='\\\\?\\DELL'\nhdr=true\nshader='hdr.hlsl'\n[[monitors]]\nname='spectrum'\ndevice='\\\\?\\EVE'\nfps=10\nscale=0.25\n");
        test(c.all && c.outputs.size() == 2);
        auto cursors = parse("version=2\nmode='all'\n[defaults]\ncursor_input=true\n[[monitors]]\nname='left'\ndevice='\\\\?\\LEFT'\ncursor_input=false\n[[monitors]]\nname='right'\ndevice='\\\\?\\RIGHT'\n");
        test(cursors.defaults.cursorInput && !cursors.outputs[0].settings.cursorInput && cursors.outputs[1].settings.cursorInput);
        test(same(cursors, parse(serialize(cursors))));
        auto parameters = parse("version=2\nmode='all'\n[defaults]\nshader='a.hlsl'\n[defaults.parameters]\ngain=0.5\n[[monitors]]\nname='a'\ndevice='\\\\?\\A'\n[[monitors]]\nname='b'\ndevice='\\\\?\\B'\nshader='b.hlsl'\n[[monitors]]\nname='c'\ndevice='\\\\?\\C'\n[monitors.parameters]\n");
        test(parameters.outputs[0].playlist.items[0].parameters.size() == 1);
        test(parameters.outputs[1].playlist.items[0].parameters.empty());
        test(parameters.outputs[2].playlist.items[0].parameters.empty());
        test(parameters.outputs[0].settings.parameters.empty() && parameters.defaults.parameters.empty());
        test(same(parameters, parse(serialize(parameters))));
        test(c.defaults.packedHDR && c.outputs[0].settings.packedHDR && c.outputs[1].settings.packedHDR);
        test(c.outputs[0].settings.hdr);
        auto precision = parse("version=2\nmode='all'\n[defaults]\nhigh_precision_sdr=true\n[[monitors]]\nname='standard'\ndevice='\\\\?\\STANDARD'\nhigh_precision_sdr=false\n");
        test(precision.defaults.highPrecisionSDR && !precision.outputs[0].settings.highPrecisionSDR);
        auto packed = parse("version=2\nmode='all'\n[defaults]\npacked_hdr=true\n[[monitors]]\nname='fp16'\ndevice='\\\\?\\FP16'\npacked_hdr=false\n");
        test(packed.defaults.packedHDR && !packed.outputs[0].settings.packedHDR);
        test(same(packed, parse(serialize(packed))));
        test(serialize(parse(serialize(precision))) == serialize(precision));
        test(c.outputs[1].settings.hdr);
        test(c.outputs[1].settings.fps == 10 && c.outputs[1].settings.scale == .25);
        test(c.outputs[0].settings.fps == 20);
        test(c.outputs[0].playlist.items[0].selection.wallpaper == std::string(swidentity::filePrefix) + swutf8::path(std::filesystem::absolute("hdr.hlsl").lexically_normal()));
        test(c.outputs[1].playlist.items[0].selection.wallpaper == swselection::defaultWallpaper);
        test(c.outputs[0].settings.shader.empty());
        test(serialize(parse(serialize(c))) == serialize(c));
        auto old = parse("version=1\nshader='old.glsl'\nmonitor='primary'\nfps=17\nhdr=true\n");
        test(!old.all && old.outputs.size() == 1);
        test(old.outputs[0].settings.monitor == "primary" && old.outputs[0].settings.fps == 17 && old.outputs[0].settings.hdr);
        test(old.defaults.monitor == "primary" && old.defaults.shader.empty());
        test(old.defaultPlaylist.items[0].selection.wallpaper == std::string(swidentity::filePrefix) + swutf8::path(std::filesystem::absolute("old.glsl").lexically_normal()));
        test(serialize(parse(serialize(old))) == serialize(old));
        auto uni = parse(swutf8::bytes(u8"\uFEFFversion=2\r\nmode='independent'\r\n[[monitors]]\nname='星'\r\ndevice='\\\\?\\DELL'\r\nshader='星/壁.glsl'\r\n"));
        test(uni.outputs[0].name == swutf8::bytes(u8"星"));
        test(uni.outputs[0].playlist.items[0].selection.wallpaper == std::string(swidentity::filePrefix) + swutf8::path(std::filesystem::absolute(swutf8::widen(swutf8::bytes(u8"星/壁.glsl"))).lexically_normal()));
        test(uni.outputs[0].settings.shader.empty() && std::filesystem::path(swutf8::widen(uni.outputs[0].playlist.items[0].selection.wallpaper.substr(swidentity::filePrefix.size()))).is_absolute());
        std::string base = "version=2\nmode='all'\n";
        for (auto bad : {"[defaults]\nfps=nan", "[defaults]\nscale=1.1", "[defaults]\ndevice='primary'", "[defaults]\nunknown=1", "[defaults]\nhdr=1", "[defaults]\nfps=20\nfps=21", "[defaults]\n[defaults]", "[[monitors]]\nname='x'\nhdr=true", "[[monitors]]\nname='x'\ndevice='primary'", "[[monitors]]\nname=''\ndevice='\\\\?\\X'", "[[monitors]]\nname='x'\ndevice='\\\\?\\X'\n[[monitors]]\nname='X'\ndevice='\\\\?\\Y'", "[[monitors]]\nname='x'\ndevice='\\\\?\\X'\n[[monitors]]\nname='y'\ndevice='\\\\?\\x'", "[[monitors]]\nname='x'\ndevice='DISPLAY1'", "[bogus]", "[[monitors]]\nname='x'\ndevice='\\\\?\\X'\nshader='\xc0\x80'"}) test(reject(base + bad + "\n"));
        test(reject("version=2\nmode='independent'\n"));
        test(reject("version=2\nmode='span'\n"));
        test(reject("version=3\nmode='all'\n"));
        test(reject(std::string(65537, 'x')));
        {
            // The renderer preference is part of a monitor override, not just of the
            // single-settings file. It used to be rejected as an unknown key on load
            // and dropped on save, so a profile silently fell back to "auto".
            auto pinned = parse("version=2\nmode=\"all\"\n[defaults]\nbackend=\"d3d11\"\n[[monitors]]\nname=\"x\"\ndevice=\"\\\\\\\\?\\\\X\"\nbackend=\"d3d12\"\n");
            test(pinned.defaults.backend == "d3d11" && pinned.outputs[0].settings.backend == "d3d12");
            auto roundTrip = parse(serialize(pinned));
            test(roundTrip.defaults.backend == "d3d11" && roundTrip.outputs[0].settings.backend == "d3d12");
            test(serialize(roundTrip) == serialize(pinned));
            // The preference is a closed set; a typo must not persist.
            test(reject("version=2\nmode=\"all\"\n[defaults]\nbackend=\"direct3d12\"\n"));
            test(reject("version=2\nmode=\"all\"\n[defaults]\nbackend=1\n"));
        }
        test(same(c, parse(serialize(c))));
        {
            // The profile bound must admit the capacity the playlist schema declares.
            // Sixteen displays of 128 entries with a full local parameter set each is
            // legal configuration; it used to exceed the single-settings 64 KiB bound
            // and fail to save at all.
            Config wide;
            wide.all = false;
            for (size_t i = 0; i < maxOutputs; ++i) {
                Profile out;
                out.name = "display-" + std::to_string(i);
                out.settings.monitor = "\\\\?\\DISPLAY" + std::to_string(i);
                wide.outputs.push_back(std::move(out));
            }
            validate(wide);
            swplaylist::Playlist heavy{swplaylist::Order::Sequential, std::chrono::minutes(30), {}};
            for (size_t i = 0; i < swplaylist::maxItems; ++i) {
                swplaylist::Entry entry;
                entry.id = "occurrence-" + std::to_string(i);
                entry.selection.wallpaper = "library:{abcd0000-0000-0000-0000-000000000001}";
                for (size_t k = 0; k < swparam::maxParams; ++k)
                    entry.parameters.emplace_back("key" + std::to_string(k), swparam::Color{.123456f, .654321f, .987654f});
                heavy.items.push_back(std::move(entry));
            }
            swplaylist::validate(heavy);
            const auto size = swconfig::serialize(swplaylist::write_playlist(heavy), 32u * 1024u * 1024u).size();
            // A maximal profile is far beyond the single-settings bound and inside the
            // desktop bound, which is the reconciliation item 5 asked for.
            test(size * maxOutputs > swsettings::max_bytes);
            test(size * maxOutputs < maxDesktopProfileBytes);
            // The bound is still a hard limit rather than a truncation point.
            test(reject(std::string(maxDesktopProfileBytes + 1, 'x')));
        }
        auto changed = c;
        changed.defaults.gpuBudget = 12;
        test(!same(c, changed));
        changed = c;
        changed.adapterBudget = 12;
        test(!same(c, changed));
        changed = c;
        changed.outputs[0].settings.adaptiveResolution = true;
        test(!same(c, changed));
        changed = c;
        changed.outputs[0].name = "different";
        test(!same(c, changed));
        changed = c;
        std::swap(changed.outputs[0], changed.outputs[1]);
        test(!same(c, changed));
        changed = c;
        changed.outputs.pop_back();
        test(!same(c, changed));
        changed = c;
        changed.all = false;
        test(!same(c, changed));
        test(reject(base + "[defaults]\nmonitor='primary'\n"));
        test(reject(base + "[[monitors]]\nname='x'\ndevice='\\\\?\\X'\nmonitor='primary'\n"));
        test(same(Config{}, parse(serialize(Config{}))));
        std::string full = base;
        for (size_t i = 0; i < maxOutputs; ++i) {
            const auto name = std::to_string(i);
            full += "[[monitors]]\nname='" + name + "'\ndevice='\\\\?\\display-" + name + "'\n";
        }
        test(parse(full).outputs.size() == maxOutputs);
        test(parse(serialize(parse(full))).outputs.size() == maxOutputs);
        test(reject(full + "[[monitors]]\nname='extra'\ndevice='\\\\?\\extra'\n"));
        test(lookup({"a", "B"}, "b") == 1);
        test(lookup({"B", "b"}, "b") == -1);
        test(lookup({"A"}, "b") == -1);
        test(lookup({""}, "") == -1);
        test(startup_command(L"C:\\Program Files\\ShaderWall.exe") == L"\"C:\\Program Files\\ShaderWall.exe\"");
        for (auto exe : {std::wstring(), std::wstring(L"bad\"path"), std::wstring(261, L'x')}) {
            bool failed = false;
            try {
                (void)startup_command(exe);
            } catch (...) {
                failed = true;
            }
            test(failed);
        }
        {
            // A version-2 profile migrates to a version-3 profile whose assignment is
            // a one-entry playlist, so saving after load is a deliberate format
            // upgrade rather than a rewrite of the appearance.
            auto v2 = parse("version=2\nmode=\"all\"\n[defaults]\nshader=\"bundled:aurora\"\n[defaults.parameters]\ngain=0.8\n[[monitors]]\nname=\"x\"\ndevice=\"\\\\\\\\?\\\\X\"\nshader=\"bundled:horizon\"\n");
            test(v2.defaultPlaylist.items.size() == 1 && v2.defaultPlaylist.items[0].selection.wallpaper == "bundled:aurora");
            test(v2.defaultPlaylist.items[0].parameters.size() == 1);
            test(v2.outputs[0].playlist.items.size() == 1 && v2.outputs[0].playlist.items[0].selection.wallpaper == "bundled:horizon");
            test(v2.outputs[0].playlist.items[0].parameters.empty());
            const auto upgraded = serialize(v2);
            test(upgraded.find("version = 3") != std::string::npos);
            test(upgraded.find("[[defaults.playlist.items]]") != std::string::npos);
            const auto wire = swconfig::parse(upgraded, maxDesktopProfileBytes);
            test(!wire["defaults"].as_table()->contains("shader") && !wire["defaults"].as_table()->contains("parameters"));
            auto profile = std::filesystem::absolute("profile-dir/multi.toml");
            auto relative = parse("version=1\nshader='relative.hlsl'\n", profile);
            test(relative.defaultPlaylist.items[0].selection.wallpaper == std::string(swidentity::filePrefix) + swutf8::path(profile.parent_path() / "relative.hlsl"));
            auto again = parse(upgraded);
            test(again.defaultPlaylist.items[0].selection.wallpaper == "bundled:aurora");
            test(same(v2, again));
            test(serialize(again) == upgraded);
            // A version-3 profile without a playlist is not silently completed.
            test(reject("version=3\nmode=\"all\"\n"));
            // A multi-entry playlist survives the round trip with its conditions.
            auto multi = parse("version=2\nmode=\"all\"\n[defaults]\nshader=\"bundled:aurora\"\n");
            multi.defaultPlaylist.items.clear();
            swplaylist::Entry day;
            day.id = "day";
            day.selection.wallpaper = "bundled:horizon";
            day.conditions.time = swplaylist::TimeRange{420, 1140};
            swplaylist::Entry night;
            night.id = "night";
            night.selection.wallpaper = "bundled:aurora";
            night.selection.preset = {swselection::PresetKind::Authored, "Boreal"};
            night.conditions.time = swplaylist::TimeRange{1140, 420};
            night.conditions.days = 0x1F;
            multi.defaultPlaylist.items.push_back(day);
            multi.defaultPlaylist.items.push_back(night);
            multi.defaultPlaylist.order = swplaylist::Order::Shuffle;
            multi.defaultPlaylist.duration = std::chrono::minutes(45);
            validate(multi);
            auto decoded = parse(serialize(multi));
            test(decoded.defaultPlaylist.items.size() == 2);
            test(decoded.defaultPlaylist.order == swplaylist::Order::Shuffle);
            test(decoded.defaultPlaylist.duration == std::chrono::minutes(45));
            test(decoded.defaultPlaylist.items[1].selection.preset.key == "Boreal");
            test(decoded.defaultPlaylist.items[1].conditions.time->until == 420);
            test(decoded.defaultPlaylist.items[1].conditions.days == 0x1F);
            test(same(multi, decoded));
        }
    } catch (const std::exception& e) {
        std::cerr << "THREW at n=" << n << ": " << e.what() << "\n";
        throw;
    }
    std::cout << "PASS: " << n << " multi-profile and startup command assertions\n";
}
