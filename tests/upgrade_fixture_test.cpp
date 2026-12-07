// Upgrade fixture: an older ShaderWall installation, not a clean one.
//
// The review asked for this specifically. An older install holds *copied*
// bundled wallpapers rather than linked ones, assignments that name those copies
// by path, a library entry the user deleted, custom parameter values and cached
// thumbnails. Upgrading must preserve every compatible piece of user data and
// make each new bundled shader reachable without destroying the old copies.
#include "library_model.h"
#include "utf8_path.h"
#include "thumbnail_stamp.h"
#include "parameter_migration.h"
#include "parameter_file.h"
#include "payload_history.h"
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
    const auto root = lib::fs::path(swutf8::widen(argv[1]));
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
            const auto retired = c.retired.parent_path() / ("retired-" + swutf8::path(c.retired.filename()));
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

    // 9. An untouched legacy copy is still recognised after the bundled payload has
    //    already been updated. Its bytes match a previous release, not the file that
    //    ships now, so the current-version comparison alone cannot see it.
    {
        auto stale = LegacyLibrary(root / "stale", install);
        // Simulate the upgrade order the review names: the bundled shader changed
        // before the user ever ran adoption.
        const auto original = lib::read(install.shaders / "aurora.hlsl", lib::maxSource);
        lib::write(install.shaders / "aurora.hlsl",
            "// @shaderwall param float speed .9 0 1 \"Speed\"\nvoid mainImage(out float4 c,float2 p){c=float4(speed,0,0,1);}");
        const auto current = install.catalog();

        // Without history the copy is refused: it is not the shipped version and
        // nothing proves the user did not edit it.
        // Without history the updated shader's copy is refused: it is not the
        // shipped version and nothing proves the user did not edit it. The other
        // entry still matches its current payload and remains a candidate.
        const auto conservative = lib::adoption_candidates(lib::scan(stale.root), current, install.root);
        for (const auto& c : conservative) expect(c.bundledId != "aurora");

        // With the historical fingerprint of the previous release it is offered,
        // and marked as historical rather than current.
        swpayload::History history;
        history.known["aurora"] = {swpayload::text(swpayload::fingerprint(original))};
        const auto recognised = lib::adoption_candidates(lib::scan(stale.root), current, install.root, history);
        bool historicalFound = false;
        for (const auto& c : recognised)
            if (c.bundledId == "aurora") {
                historicalFound = true;
                expect(c.historical);
            }
        expect(historicalFound);

        // Adoption retires the old bytes beside the linked entry, which now renders
        // the updated payload.
        lib::adopt(recognised[0]);
        const auto after = lib::scan(stale.root, current, install.root);
        expect(after.size() == 2);
        for (const auto& e : after)
            if (e.bundledId == "aurora") expect(lib::read(e.payload, lib::maxSource) != original);
        const auto folder = lib::fs::path(stale.root / "{11111111-1111-1111-1111-111111111111}");
        expect(lib::read(folder / "retired-wallpaper.hlsl", lib::maxSource) == original);

        // An edited copy is still refused even when history exists.
        auto edited = LegacyLibrary(root / "stale-edited", install);
        lib::write(edited.root / edited.auroraFolder / "wallpaper.hlsl", "// hand edited\n" + original);
        for (const auto& c : lib::adoption_candidates(lib::scan(edited.root), current, install.root, history))
            expect(c.bundledId != "aurora");
        lib::write(install.shaders / "aurora.hlsl", original);
    }

    // 10. An interrupted adoption is recovered rather than leaving the folder
    //     claiming one thing and holding another.
    {
        auto interrupted = LegacyLibrary(root / "interrupted", install);
        const auto catalogNow = install.catalog();
        const auto candidates = lib::adoption_candidates(lib::scan(interrupted.root), catalogNow, install.root);
        expect(candidates.size() == 2);
        const auto& candidate = candidates[0];
        const auto folder = candidate.folder;
        const auto payload = candidate.retired;
        const auto aside = payload.parent_path() / ("retired-" + swutf8::path(payload.filename()));

        // State left by a crash after the payload was moved but before the commit:
        // no payload under its old name, no metadata, one retired copy. The folder
        // must stay resolvable meanwhile, because a saved profile still names the
        // pre-adoption payload path and the renderer does not run a repair.
        lib::fs::rename(payload, aside);
        expect(!lib::fs::exists(folder / "bundled.txt"));
        const auto midConversion = lib::scan(interrupted.root, catalogNow, install.root);
        expect(midConversion.size() == 2);
        bool resolvable = false;
        for (const auto& e : midConversion)
            if (e.folder == folder) {
                resolvable = true;
                expect(e.payload == aside);
            }
        expect(resolvable);
        lib::repair_adoptions(interrupted.root);
        expect(lib::fs::is_regular_file(payload));
        expect(!lib::fs::exists(aside));
        // The restored folder is a normal candidate again.
        expect(lib::adoption_candidates(lib::scan(interrupted.root), catalogNow, install.root).size() == 2);

        // State left by a crash after the commit but before the copy was retired:
        // linked and still carrying a duplicate payload. Repair retires it.
        lib::write(folder / "bundled.txt", candidate.bundledId);
        lib::repair_adoption(folder);
        expect(lib::fs::exists(folder / "bundled.txt"));
        expect(lib::fs::is_regular_file(aside));
        expect(lib::payload_file(folder).empty());
        const auto repaired = lib::scan(interrupted.root, catalogNow, install.root);
        expect(repaired.size() == 2 && !repaired[0].bundledId.empty());

        // A failed adoption rolls the payload back and never writes the id.
        auto failing = LegacyLibrary(root / "failing", install);
        const auto failingCandidates = lib::adoption_candidates(lib::scan(failing.root), catalogNow, install.root);
        expect(failingCandidates.size() == 2);
        const auto& target = failingCandidates[0];
        // Occupy the retire destination so the rename fails before anything moves.
        lib::write(target.retired.parent_path() / ("retired-" + swutf8::path(target.retired.filename())), "occupied");
        bool rejected = false;
        try {
            lib::adopt(target);
        } catch (const std::exception&) {
            rejected = true;
        }
        expect(rejected);
        expect(!lib::fs::exists(target.folder / "bundled.txt"));
        expect(lib::fs::is_regular_file(target.retired));
        expect(lib::scan(failing.root, catalogNow, install.root).size() == 2);
    }

    // 11. Thumbnail validity follows the rendered content, including the shared
    //     wrapper and preview policy, not just the shader bytes.
    {
        const auto folder = legacy.root / legacy.horizonFolder;
        const auto payload = folder / "wallpaper.hlsl";
        // Earlier steps rewrote the install copy, so remember this folder's own
        // bytes to restore later.
        const auto originalPayload = lib::read(payload, lib::maxSource);
        const auto policyA = std::string("wrapper-a|320x180|exposure=0");
        const auto policyB = std::string("wrapper-b|320x180|exposure=0");

        lib::write(folder / lib::thumbnailStampName, lib::stamp_for(payload, policyA));
        expect(lib::thumbnail_current(folder, policyA));
        // A change to shared shader code changes the policy, so the picture is
        // stale even though the shader itself did not move.
        expect(!lib::thumbnail_current(folder, policyB));
        // Restamping with the new policy makes it current again.
        lib::write(folder / lib::thumbnailStampName, lib::stamp_for(payload, policyB));
        expect(lib::thumbnail_current(folder, policyB));

        // A different payload with the same policy is stale in the same way.
        const auto before = lib::stamp_for(payload, policyB);
        lib::write(payload, "// @shaderwall param float haze .75 0 1 \"Haze\"\nvoid mainImage(out float4 c,float2 p){c=float4(haze,0,0,1);}");
        expect(lib::stamp_for(payload, policyB) != before);
        expect(!lib::thumbnail_current(folder, policyB));

        // The stamp is bound to the payload bytes, so restoring them restores the
        // identity: nothing depends on modification time.
        lib::write(payload, originalPayload);
        expect(lib::thumbnail_current(folder, policyB));
    }

    std::cout << "PASS: " << checks << " upgrade fixture assertions\n";
    return 0;
}
