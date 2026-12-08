#include "library_model.h"
#include "utf8_path.h"
#include <cassert>
#include <iostream>
namespace lib = swlibrary;
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    auto root = lib::fs::path(swutf8::widen(argv[1]));
    if (lib::fs::exists(root)) return 2;
    struct Cleanup {
        lib::fs::path p;
        ~Cleanup() {
            std::error_code ec;
            lib::fs::remove_all(p, ec);
        }
    } cleanup{root};
    unsigned checks = 0;
    auto expect = [&](bool b) {if(!b)throw std::runtime_error("Library assertion failed: "+std::to_string(checks+1));++checks; };
    auto reject = [&](auto fn) {bool failed=false;try{fn();}catch(const std::exception&){failed=true;}expect(failed); };
    // Availability is a filesystem question, not a library-membership one: a
    // shader that reads is present even with no library card, and only an
    // absent payload is reported.
    lib::fs::create_directories(root);
    const std::string unicode = "\xe6\x98\x9f\xf0\x9f\x8c\x8c.hlsl";
    expect(swutf8::bytes(u8"\u661f\U0001f30c.hlsl") == unicode);
    expect(swutf8::path(lib::fs::path(u8"\u661f\U0001f30c.hlsl")) == unicode);
    expect(swutf8::bytes({}).empty());
    expect(swutf8::path(lib::fs::path{}) == "");
    // The two conversions are deliberately different. path() returns the stored
    // separators, so a path written with a backslash keeps it; generic() always
    // reports forward slashes for text another program parses. On Windows a '/'
    // is already a separator, so that spelling is the one that distinguishes them.
    const lib::fs::path native("mixed\\dir");
    expect(swutf8::path(native) == "mixed\\dir");
    expect(swutf8::generic(native) == "mixed/dir");
    const auto external = root / L"external.hlsl";
    lib::write(external, "source");
    expect(lib::assignment_problem(external, false, false) == nullptr);
    expect(lib::assignment_problem({}, false, false) == nullptr);
    expect(std::string(lib::assignment_problem(root / L"absent.hlsl", false, false)) == "Wallpaper file missing");
    expect(std::string(lib::assignment_problem(root / L"absent.hlsl", true, true)) == "Wallpaper payload missing");
    expect(std::string(lib::assignment_problem(root / L"absent.hlsl", true, false)) == "Wallpaper no longer bundled");
    const std::string id = "{01234567-1234-ABCD-9876-0123456789ab}", id2 = "{01234567-1234-ABCD-9876-0123456789ac}";
    expect(lib::scan(root).empty());
    expect(lib::valid_id(id));
    for (const char* name : {"Oil Slick", "Newton", "Fire", "Plasma", "Biolume", "Ferro"}) {
        const auto old = std::string("SPECTRA: ") + name;
        expect(lib::display_title(old, "wallpaper.hlsl") == name);
        expect(lib::display_title(old, "wallpaper.swp") == old);
        expect(lib::display_title(name, "wallpaper.hlsl") == name);
    }
    expect(lib::display_title("SPECTRA: Custom", "wallpaper.hlsl") == "SPECTRA: Custom");
    expect(!lib::valid_id("../escape"));
    expect(lib::output_extension("x.GLSL") == ".swp");
    expect(lib::output_extension("x.json") == ".swp");
    expect(lib::output_extension("x.HLSL") == ".hlsl");
    expect(lib::output_extension("x.dxbc") == ".dxbc");
    expect(lib::output_extension("x.swp") == ".swp");
    reject([&] { lib::output_extension("x.exe"); });
    reject([&] { lib::validate_title(""); });
    reject([&] { lib::validate_title("bad\nname"); });
    reject([&] { lib::validate_title(std::string(1025, 'x')); });
    reject([&] { lib::validate_title("\xff"); });
    {
        lib::Stage s(root, id);
        lib::write(s.path / "wallpaper.hlsl", "source");
        expect(lib::scan(root).empty());
        auto e = s.commit(swutf8::bytes(u8"\u661f\u7a7a"), false);
        expect(e.title == swutf8::bytes(u8"\u661f\u7a7a"));
        reject([&] { s.commit("already published", false); });
        expect(e.payload == root / id / "wallpaper.hlsl");
        expect(lib::ordinary(e.payload));
        expect(!e.hdr);
        expect(lib::scan(root).size() == 1);
        reject([&] { lib::Stage duplicate(root, id); });
        reject([&] { lib::thumbnail(e.folder); });
        expect(!lib::has_thumbnail(e.folder));
        lib::write(e.folder / "thumbnail.rgba", "bad");
        reject([&] { lib::thumbnail(e.folder); });
        expect(!lib::has_thumbnail(e.folder));
        lib::write(e.folder / "thumbnail.rgba", std::string(lib::thumbBytes, 'a'));
        expect(lib::thumbnail(e.folder).size() == lib::thumbBytes);
        expect(lib::has_thumbnail(e.folder));
    }
    {
        lib::Stage s(root, id2);
        auto p = s.path;
        lib::write(p / "wallpaper.dxbc", "invalid");
        reject([&] { s.commit("bad", true); });
        expect(lib::scan(root).size() == 1);
    }
    expect(!lib::fs::exists(root / (".pending-" + id2)));
    expect(!lib::fs::exists(root / id2));
    {
        lib::Stage s(root, id2);
        lib::write(s.path / "wallpaper.hlsl", "other");
        lib::write(s.path / "wallpaper.dxbc", std::string(32, 'x'));
        reject([&] { s.commit("ambiguous", false); });
    }
    expect(lib::scan(root).size() == 1);
    {
        lib::Stage s(root, id2);
        lib::write(s.path / "wallpaper.hlsl", "// @shaderwall hdr\nother");
        auto e = s.commit("A second", true);
        expect(e.hdr);
        expect(lib::scan(root).front().title == "A second");
    }
    expect(lib::scan(root).size() == 2);
    lib::write(root / id2 / "mode.txt", "bad");
    expect(lib::scan(root).size() == 1);
    // Minimal structurally valid Image-only HDR package (dummy DXBC; no execution).
    std::string package = "SWP7";
    auto u32 = [&](uint32_t v) {for(unsigned i=0;i<4;++i)package.push_back(static_cast<char>((v>>(8*i))&255)); };
    u32(0);
    u32(1);
    u32(1); // current HDR output flag
    u32(4);
    u32(1000);
    u32(0); // host-owned Image format
    u32(0);
    u32(0);
    for (unsigned i = 0; i < 16; ++i) u32(0);
    u32(32);
    package += "DXBC" + std::string(28, '\0');
    auto pkg = root / "mode-test.swp";
    lib::write(pkg, package);
    lib::validate_payload(pkg, true);
    ++checks;
    {
        const auto get = [](const lib::InspectorRows& rows, const std::string& key) {
            for (const auto& item : rows)
                if (item.first == key) return item.second;
            return std::string{};
        };
        expect(std::string(lib::inspector_source(pkg)) == "SWP");
        const auto rows = lib::inspector_metadata({root, pkg, "Package", true});
        expect(get(rows, "Package version") == "SWP7");
        expect(get(rows, "Passes") == "1");
        expect(get(rows, "Assets").empty());
        expect(get(rows, "Encoding") == "Linear");
        expect(get(rows, "Parameters").empty());
        reject([&] { (void)lib::inspector_metadata({root, pkg, "Package", false}); });
        const std::string wire = "// @shaderwall param float gain .5 0 1 \"Gain\"\n";
        std::string v8 = package;
        v8[3] = '8';
        std::string length(4, '\0');
        for (unsigned i = 0; i < 4; ++i) length[i] = static_cast<char>((wire.size() >> (8 * i)) & 255);
        v8.insert(16, length + wire);
        const auto pkg8 = root / "metadata-test.swp";
        lib::write(pkg8, v8);
        const auto rows8 = lib::inspector_metadata({root, pkg8, "Package v8", true});
        expect(get(rows8, "Package version") == "SWP8");
        expect(get(rows8, "Parameters") == "1");
        expect(get(rows8, "Presets").empty());
        lib::write(pkg8, v8.substr(0, 19));
        reject([&] { (void)lib::inspector_metadata({root, pkg8, "Truncated", true}); });
        lib::write(pkg8, v8.substr(0, 21));
        reject([&] { (void)lib::inspector_metadata({root, pkg8, "Truncated metadata", true}); });
        const auto native = root / "inspector.hlsl";
        lib::write(native, "// @shaderwall encoding linear\n// @shaderwall param float gain .5 0 1 \"Gain\"\nsource");
        const auto hlsl = lib::inspector_metadata({root, native, "Native", false});
        expect(get(hlsl, "Encoding") == "Linear");
        expect(get(hlsl, "Colour gamut") == "Rec. 709");
        expect(get(hlsl, "Parameters") == "1");
        expect(get(hlsl, "Cursor input").empty());
        expect(lib::inspector_metadata({root, root / "raw.dxbc", "Raw", false}).empty());
        lib::write(native, "// @shaderwall unknown\nsource");
        reject([&] { (void)lib::inspector_metadata({root, native, "Native", false}); });
    }
    reject([&] { lib::validate_payload(pkg, false); });
    package.pop_back();
    lib::write(pkg, package);
    reject([&] { lib::validate_payload(pkg, true); });
    reject([&] { lib::read(root / id / "wallpaper.hlsl", 1); });
    reject([&] { lib::read(root / "missing", 100); });
    // Shared reader: exact bounds, binary bytes and Unicode paths.
    const auto binary = root / lib::fs::path(u8"test-\u661f.bin");
    const std::string data("a\0b\r\n", 5);
    lib::write(binary, data);
    expect(swfile::read(binary, 5, "test data") == data);
    expect(swfile::read(binary, 6, "test data") == data);
    reject([&] { swfile::read(binary, 4, "test data"); });
    reject([&] { swfile::read(root, 100, "test data"); });
    reject([&] { swfile::read(root / "absent", 100, "test data"); });
    lib::write(binary, "");
    expect(swfile::read(binary, 0, "test data").empty());
    lib::write(binary, std::string(65537, 'x'));
    reject([&] { swfile::read(binary, 65536, "test data"); });
    auto entries = lib::scan(root);
    expect(lib::find_folder(entries, root / id) == 0);
    expect(lib::find_folder(entries, root / id2) == -1);
    expect(lib::find_folder(entries, {}) == -1);
    // A linked entry records a catalogue id and resolves its payload from the
    // install tree, so a bundled update needs no library rewrite. This fixture
    // uses its own root: Stage() bounds a whole root, and the capacity test
    // below must see an untouched directory count.
    {
        const auto linkedRoot = root / "linked-root";
        lib::fs::create_directories(linkedRoot);
        const auto install = linkedRoot / "install";
        lib::fs::create_directories(install / "shaders");
        lib::write(install / "shaders" / "aurora.hlsl", "void mainImage(out float4 c,float2 p){c=1;}");
        // The HDR declaration must be on its own line, as in the real sources.
        lib::write(install / "shaders" / "hdr-aurora.hlsl", "// @shaderwall hdr\nvoid mainImage(out float4 c,float2 p){c=float4(1,1,1,1);}");
        const auto catalog = swdefaults::parse(std::string("version = 1\n[default]\nsdr = 'aurora'\nhdr = 'hdr-aurora'\n") + "[[bundled]]\nid = 'aurora'\nfile = 'aurora.hlsl'\ntitle = 'Aurora'\n" + "[[bundled]]\nid = 'hdr-aurora'\nfile = 'hdr-aurora.hlsl'\ntitle = 'Aurora HDR'\n");
        const std::string linkedId = "{01234567-1234-ABCD-9876-0123456789ad}";
        {
            lib::Stage s(linkedRoot, linkedId);
            s.commit_linked("Aurora", false, "aurora", lib::Entry{s.final, install / "shaders" / "aurora.hlsl", "Aurora", false, "aurora"});
        }
        const auto scanned = lib::scan(linkedRoot, catalog, install);
        expect(scanned.size() == 1);
        expect(scanned[0].bundledId == "aurora");
        expect(scanned[0].payload == install / "shaders" / "aurora.hlsl");
        expect(scanned[0].title == "Aurora" && !scanned[0].hdr);
        expect(lib::linked(scanned[0].folder));
        const auto revised = swdefaults::parse(std::string("version = 1\n[default]\nsdr = 'aurora'\nhdr = 'aurora'\n") + "[[bundled]]\nid = 'aurora'\nfile = 'aurora.hlsl'\ntitle = 'Soft Ribbon'\n" + "[[bundled]]\nid = 'aurora-space'\nfile = 'aurora-space.hlsl'\ntitle = 'Aurora'\n" + "[[bundled]]\nid = 'hdr-aurora'\nfile = 'hdr-aurora.hlsl'\ntitle = 'Filament Ribbon'\n");
        lib::write(install / "shaders" / "aurora.hlsl", "// @shaderwall hdr\nvoid mainImage(out float4 c,float2 p){c=1;}");
        const auto upgraded = lib::entry(linkedRoot / linkedId, revised, install);
        expect(upgraded.title == "Soft Ribbon" && upgraded.hdr && upgraded.bundledId == "aurora");
        expect(lib::read(linkedRoot / linkedId / "title.txt", 1024) == "Aurora");
        expect(lib::read(linkedRoot / linkedId / "mode.txt", 4) == "sdr");
        expect(lib::already_offered(*revised.find("aurora"), {}, {"Aurora"}));
        expect(lib::already_offered(*revised.find("hdr-aurora"), {}, {"Aurora HDR"}));
        expect(!lib::already_offered(*revised.find("aurora-space"), scanned, {"Aurora"}));
        expect(lib::already_offered(*revised.find("aurora-space"), {}, {"bundled:aurora-space"}));
        lib::write(linkedRoot / linkedId / "title.txt", "My Ribbon");
        expect(lib::entry(linkedRoot / linkedId, revised, install).title == "My Ribbon");
        lib::write(linkedRoot / linkedId / "title.txt", "Aurora");
        lib::write(install / "shaders" / "aurora.hlsl", "void mainImage(out float4 c,float2 p){c=1;}");
        // Without a catalogue a linked folder is not an entry, so a missing
        // shipped file cannot surface a broken card.
        expect(lib::scan(linkedRoot).empty());
        // An id that left the catalogue, and a catalogue file that vanished, are
        // both skipped rather than fatal.
        lib::write(linkedRoot / linkedId / "bundled.txt", "retired");
        expect(lib::scan(linkedRoot, catalog, install).empty());
        lib::write(linkedRoot / linkedId / "bundled.txt", "hdr-aurora");
        lib::fs::remove(install / "shaders" / "hdr-aurora.hlsl");
        expect(lib::scan(linkedRoot, catalog, install).empty());
        lib::write(install / "shaders" / "hdr-aurora.hlsl", "// @shaderwall hdr\nvoid mainImage(out float4 c,float2 p){c=float4(1,1,1,1);}");
        lib::write(linkedRoot / linkedId / "mode.txt", "hdr");
        const auto restored = lib::scan(linkedRoot, catalog, install);
        expect(restored.size() == 1 && restored[0].hdr && restored[0].bundledId == "hdr-aurora");
        const auto& seed = *catalog.find("aurora");
        expect(lib::entry(linkedRoot / linkedId, catalog, install).payload == restored[0].payload);
        expect(!lib::already_offered(seed, {}, {}));
        expect(lib::already_offered(seed, restored, {}));
        expect(lib::already_offered(seed, {}, {"Aurora"}));
        expect(lib::already_offered(seed, {}, {"bundled:aurora"}));
        expect(!lib::already_offered(seed, {}, {"aurora"}));
        lib::Stage legacy(linkedRoot, "{01234567-1234-ABCD-9876-0123456789ae}");
        lib::write(legacy.path / "wallpaper.hlsl", "old artwork");
        const auto copy = legacy.commit("Aurora", false);
        expect(lib::already_offered(seed, {copy}, {}));
        expect(lib::read(copy.payload, 1024) == "old artwork");
        expect(lib::already_offered(*catalog.find("hdr-aurora"), restored, {}));
        reject([&] { lib::Stage s(linkedRoot, id2); s.commit_linked("Bad", false, "../escape", {}); });
        expect(lib::scan(linkedRoot, catalog, install).size() == 2);
    }
    // The last admissible import must remain visible, and the next one must
    // fail before creating a staging directory that exceeds the scan bound.
    const auto capacityRoot = root / "capacity";
    lib::fs::create_directory(capacityRoot);
    for (size_t i = 0; i < lib::maxEntries - 1; ++i) lib::fs::create_directory(capacityRoot / std::to_string(i));
    {
        lib::Stage s(capacityRoot, id);
        lib::write(s.path / "wallpaper.hlsl", "source");
        s.commit("Last entry", false);
    }
    expect(lib::scan(capacityRoot).size() == 1);
    reject([&] { lib::Stage s(capacityRoot, id2); });
    expect(!lib::fs::exists(capacityRoot / (".pending-" + id2)));
    expect(lib::scan(capacityRoot).size() == 1);
    lib::fs::remove(capacityRoot / "0");
    {
        lib::Stage s(capacityRoot, id2);
        lib::write(s.path / "wallpaper.hlsl", "source");
        s.commit("After freeing a slot", false);
    }
    expect(lib::scan(capacityRoot).size() == 2);
    std::cout << "PASS: " << checks << " library assertions\n";
}
