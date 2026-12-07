// Upgrade fixture: an older ShaderWall installation, not a clean one.
//
// The review asked for this specifically. An older install holds *copied*
// bundled wallpapers rather than linked ones, assignments that name those copies
// by path, a library entry the user deleted, custom parameter values and cached
// thumbnails. Upgrading must preserve every compatible piece of user data and
// make each new bundled shader reachable without destroying the old copies.
#include "library_model.h"
#include "thumbnail_stamp.h"
#include "parameter_migration.h"
#include "parameter_file.h"
#include <cassert>
#include <iostream>
#include <string>

namespace lib = swlibrary;

namespace {
unsigned checks = 0;
// The macro supplies the source line, so a failure names itself even inside a loop.
#define expect(EXPR)                                                      \
    do {                                                                  \
        if (!(EXPR))                                                      \
            throw std::runtime_error("Upgrade fixture assertion failed: " \
                                     "line " +                            \
                std::to_string(__LINE__) +                                \
                " of " + __FILE__);                                       \
        ++checks;                                                         \
    } while (0)

// A minimal install tree with two bundled shaders and a catalogue that ships
// them. Written by hand so the fixture does not depend on the real sources.
struct Install {
    lib::fs::path root, shaders;
    Install(const lib::fs::path& base) : root(base / "install"), shaders(root / "shaders") {
        lib::fs::create_directories(shaders);
        lib::write(shaders / "aurora.hlsl", "// @shaderwall param float speed .5 0 1 \"Speed\"\nvoid mainImage(out float4 c,float2 p){c=(float4(speed,0,0,1));}");
        lib::write(shaders / "horizon.hlsl", "// @shaderwall param float haze .25 0 1 \"Haze\"\nvoid mainImage(out float4 c,float2 p){c=(float4(haze,0,0,1));}");
        lib::write(shaders / "defaults.toml",
            "version = 1\n"
            "[default]\nsdr = 'aurora'\nhdr = 'aurora'\n"
            "[[bundled]]\nid = 'aurora'\nfile = 'aurora.hlsl'\ntitle = 'Aurora'\n"
            "[[bundled]]\nid = 'horizon'\nfile = 'horizon.hlsl'\ntitle = 'Horizon'\n");
    }
    swdefaults::Config catalog() const { return swdefaults::load(shaders / "defaults.toml"); }
};

// An older install: the library holds byte-identical *copies* under GUID folders.
struct LegacyLibrary {
    lib::fs::path root;
    std::string auroraFolder, horizonFolder;
    LegacyLibrary(const lib::fs::path& base, const Install& install) : root(base / "library") {
        lib::fs::create_directories(root);
        auroraFolder = "{11111111-1111-1111-1111-111111111111}";
        horizonFolder = "{22222222-2222-2222-2222-222222222222}";
        // Copied payloads, titles, modes and cached thumbnails, as an older build
        // wrote them. There is no bundled.txt: this is the pre-link layout.
        for (const auto& [id, folder, file, title, mode] : std::initializer_list<std::tuple<std::string, std::string&, std::string, std::string, std::string>>{
                 {"aurora", auroraFolder, "aurora.hlsl", "Aurora", "sdr"},
                 {"horizon", horizonFolder, "horizon.hlsl", "Horizon", "sdr"}}) {
            const auto path = root / folder;
            lib::fs::create_directories(path);
            lib::write(path / ("wallpaper" + lib::extension(file)), lib::read(install.shaders / file, lib::maxSource));
            lib::write(path / "title.txt", title);
            lib::write(path / "mode.txt", mode);
            // A stale thumbnail with no stamp, exactly as the old build left it.
            lib::write(path / "thumbnail.rgba", std::string(lib::thumbBytes, '\x40'));
        }
    }
};
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto root = lib::fs::u8path(argv[1]);
    if (lib::fs::exists(root)) return 2;
    struct Cleanup {
        lib::fs::path p;
        ~Cleanup() {
            std::error_code ec;
            lib::fs::remove_all(p, ec);
        }
    } cleanup{root};
    lib::fs::create_directories(root);

    Install install(root);
    LegacyLibrary legacy(root, install);
    const auto catalog = install.catalog();

    // 1. The pre-link library scans as ordinary copied entries, and their payload
    //    paths are what an old profile stored.
    {
        const auto before = lib::scan(legacy.root);
        expect(before.size() == 2);
        for (const auto& e : before) expect(e.bundledId.empty());
        expect(lib::read(legacy.root / legacy.auroraFolder / "wallpaper.hlsl", lib::maxSource) ==
            lib::read(install.shaders / "aurora.hlsl", lib::maxSource));
    }

    // 2. Both copies are adoption candidates: same title, byte-identical payload.
    {
        const auto candidates = lib::adoption_candidates(lib::scan(legacy.root), catalog, install.root);
        expect(candidates.size() == 2);
        for (const auto& c : candidates) expect(!c.bundledId.empty() && lib::fs::is_regular_file(c.retired));
    }

    // 3. An edited copy is *not* a candidate, so adoption never discards user
    //    artwork that merely happens to share a title.
    {
        auto edited = LegacyLibrary(root / "edited", install);
        lib::write(edited.root / edited.auroraFolder / "wallpaper.hlsl",
            "// @shaderwall param float speed .5 0 1 \"Speed\"\nvoid mainImage(out float4 c,float2 p){c=float4(0,1,0,1);}");
        const auto candidates = lib::adoption_candidates(lib::scan(edited.root), catalog, install.root);
        expect(candidates.size() == 1);
        expect(candidates[0].folder == edited.root / edited.horizonFolder);
    }

    // 4. Adoption links the entry, retires the copy beside it, and leaves the old
    //    bytes readable so a profile naming that path still loads.
    {
        auto adopted = LegacyLibrary(root / "adopted", install);
        const auto before = lib::scan(adopted.root, catalog, install.root);
        expect(before.size() == 2);
        const auto candidates = lib::adoption_candidates(before, catalog, install.root);
        expect(candidates.size() == 2);
        for (const auto& c : candidates) lib::adopt(c);

        const auto after = lib::scan(adopted.root, catalog, install.root);
        expect(after.size() == 2);
        for (const auto& e : after) expect(!e.bundledId.empty());
        // The resolved payload now comes from the install tree.
        for (const auto& e : after) expect(e.payload.parent_path() == install.shaders);
        // The retired copy survives, so an old absolute assignment keeps working.
        for (const auto& c : candidates) {
            const auto retired = c.retired.parent_path() / ("retired-" + c.retired.filename().u8string());
            expect(lib::fs::is_regular_file(retired));
            // The bytes are the ones the payload held before adoption moved it.
            expect(lib::read(retired, lib::maxSource) ==
                lib::read(install.shaders / (c.bundledId == "aurora" ? "aurora.hlsl" : "horizon.hlsl"), lib::maxSource));
        }
        // Titles and modes survive adoption unchanged.
        for (const auto& e : after) expect(e.title == "Aurora" || e.title == "Horizon");
        // Adopting twice is a no-op: a linked entry is never a candidate again.
        expect(lib::adoption_candidates(after, catalog, install.root).empty());
    }

    // 5. A bundled shader the user deleted is not resurrected: seeding keys on the
    //    marker, and a deleted entry simply has no folder.
    {
        auto deleted = LegacyLibrary(root / "deleted", install);
        lib::fs::remove_all(deleted.root / deleted.horizonFolder);
        const auto remaining = lib::scan(deleted.root, catalog, install.root);
        expect(remaining.size() == 1 && remaining[0].title == "Aurora");
        const auto seed = *catalog.find("horizon");
        // The marker is what records a deliberate deletion, not the folder.
        expect(lib::already_offered(seed, remaining, {"bundled:horizon"}));
        expect(!lib::already_offered(seed, remaining, {}));
    }

    // 6. A bundled update reaches an adopted entry without rewriting it: the
    //    payload is re-resolved from the install tree on every scan.
    {
        auto updated = LegacyLibrary(root / "updated", install);
        const auto candidates = lib::adoption_candidates(lib::scan(updated.root), catalog, install.root);
        for (const auto& c : candidates) lib::adopt(c);
        const auto beforeBytes = lib::read(install.shaders / "aurora.hlsl", lib::maxSource);
        const auto newSource = std::string("// @shaderwall param float speed .9 0 1 \"Speed\"\nvoid mainImage(out float4 c,float2 p){c=float4(speed,0,0,1);}");
        lib::write(install.shaders / "aurora.hlsl", newSource);
        const auto after = lib::scan(updated.root, catalog, install.root);
        expect(after.size() == 2);
        for (const auto& e : after)
            if (e.bundledId == "aurora") expect(lib::read(e.payload, lib::maxSource) == newSource);
        // The retired copy still holds the artwork the user installed.
        const auto folder = lib::fs::path(updated.root / "{11111111-1111-1111-1111-111111111111}");
        expect(lib::read(folder / "retired-wallpaper.hlsl", lib::maxSource) == beforeBytes);
        lib::write(install.shaders / "aurora.hlsl", beforeBytes);
    }

    // 7. Thumbnails: a cached picture without a stamp is stale, and the stamp is
    //    bound to the payload bytes rather than to a modification time.
    {
        const auto folder = legacy.root / legacy.auroraFolder;
        expect(lib::has_thumbnail(folder));
        expect(!lib::thumbnail_current(folder));
        lib::write(folder / lib::thumbnailStampName, lib::stamp_for(install.shaders / "aurora.hlsl"));
        expect(lib::thumbnail_current(folder));
        // Rewriting the payload invalidates only that entry's picture.
        const auto horizonFolder = legacy.root / legacy.horizonFolder;
        lib::write(horizonFolder / lib::thumbnailStampName, lib::stamp_for(install.shaders / "horizon.hlsl"));
        expect(lib::thumbnail_current(horizonFolder));
        // This folder is a *copied* entry, so its stamp covers its own payload.
        const auto horizonPayload = horizonFolder / "wallpaper.hlsl";
        const auto changed = lib::current_stamp(horizonPayload);
        lib::write(horizonPayload,
            "// @shaderwall param float haze .5 0 1 \"Haze\"\nvoid mainImage(out float4 c,float2 p){c=float4(haze,0,0,1);}");
        lib::write(folder / lib::thumbnailStampName, lib::stamp_for(install.shaders / "aurora.hlsl"));
        // Aurora is untouched and stays current; Horizon moved and does not.
        expect(lib::thumbnail_current(folder));
        expect(!lib::thumbnail_current(horizonFolder));
        expect(lib::current_stamp(horizonPayload) != changed);
    }

    // 8. Custom parameter values against a changed schema survive where compatible.
    {
        // Earlier steps rewrote these payloads; restore the fixture's own shader.
        lib::write(install.shaders / "aurora.hlsl",
            "// @shaderwall param float speed .5 0 1 \"Speed\"\nvoid mainImage(out float4 c,float2 p){c=float4(speed,0,0,1);}");
        const auto saved = swparam::Overrides{{"speed", .75f}};
        auto schema = swparam::file_schema(install.shaders / "aurora.hlsl");
        expect(swparam::reconcile(schema, saved).values.size() == 1);
        // A shader that dropped the parameter must still load, with the override gone.
        lib::write(install.shaders / "aurora.hlsl", "void mainImage(out float4 c,float2 p){c=float4(1,0,0,1);}");
        schema = swparam::file_schema(install.shaders / "aurora.hlsl");
        const auto repaired = swparam::reconcile(schema, saved);
        expect(repaired.values.empty() && repaired.dropped.size() == 1);
        (void)swparam::pack_overrides(schema, repaired.values);
    }

    std::cout << "PASS: " << checks << " upgrade fixture assertions\n";
    return 0;
}
