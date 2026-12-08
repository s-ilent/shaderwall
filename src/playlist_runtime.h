#pragma once
// Playlist runtime for one output. Everything here is portable: the controller
// supplies the resolved asset path and the schema, and consumes the appearance it
// returns. No renderer type, no GPU call and no new thread appears in this header,
// so the switching policy stays testable without a device.
#include "defaults_config.h"
#include "playlist_resolution.h"
#include "wallpaper_identity.h"
#include <windows.h>
#include <filesystem>
#include <optional>
#include <string>

namespace swplayruntime {
// Why a candidate could not be activated. The controller maps these onto its
// existing status text; none of them is a rendering failure.
enum class Problem { None,
    AssetMissing,
    SchemaUnavailable,
    PresetStoreUnavailable,
    MissingPreset,
    WrongWallpaper,
    IncompatiblePreset,
    InvalidSelection };
inline const char* describe(Problem p) {
    switch (p) {
    case Problem::None: return "";
    case Problem::AssetMissing: return "wallpaper payload is missing";
    case Problem::SchemaUnavailable: return "wallpaper parameters are unavailable";
    case Problem::PresetStoreUnavailable: return "user presets are unavailable";
    case Problem::MissingPreset: return "the referenced preset no longer exists";
    case Problem::WrongWallpaper: return "the referenced preset belongs to another wallpaper";
    case Problem::IncompatiblePreset: return "no saved preset values remain compatible";
    case Problem::InvalidSelection: return "the playlist entry is not a valid wallpaper reference";
    }
    return "";
}

// One activation candidate, fully resolved. `path` and `parameters` are exactly
// what the existing switch transaction already consumes, so a playlist switch and
// an ordinary settings apply travel the same code path.
struct Appearance {
    std::filesystem::path path;
    swparam::Overrides parameters;
    swparam::Overrides local;
    swplaylist::ResolvedValues reconciliation;
};

// Resolve what a playlist occurrence would show. `lookup` maps a validated
// wallpaper reference to a payload path or nothing; `schema_of` reads the schema
// for that path. Both are supplied by the caller so this stays free of I/O policy
// and Library scans, and the same function serves the editor preview.
struct ResolveInput {
    swplaylist::Entry entry;
    swparam::Schema schema;
    const swpersonal::Store* store = nullptr;
};

template <class SameAsset>
inline std::variant<Appearance, Problem> resolve(const ResolveInput& in, const std::string& concreteWallpaper,
    const std::filesystem::path& path, SameAsset same_asset) {
    if (!swidentity::valid_wallpaper(concreteWallpaper)) return Problem::InvalidSelection;
    // A selection that names a concrete wallpaper must match the one that was
    // loaded. Library aliases resolve to the same catalogue identity upstream.
    Appearance out;
    out.path = path;
    try {
        out.reconciliation = swplaylist::resolve_parameters(in.entry, concreteWallpaper, &in.schema, in.store, same_asset);
    } catch (const swplaylist::ResolutionError& e) {
        switch (e.problem) {
        case swplaylist::ResolutionProblem::SchemaUnavailable: return Problem::SchemaUnavailable;
        case swplaylist::ResolutionProblem::PresetStoreUnavailable: return Problem::PresetStoreUnavailable;
        case swplaylist::ResolutionProblem::MissingPreset: return Problem::MissingPreset;
        case swplaylist::ResolutionProblem::WrongWallpaper: return Problem::WrongWallpaper;
        case swplaylist::ResolutionProblem::IncompatiblePreset: return Problem::IncompatiblePreset;
        }
        return Problem::InvalidSelection;
    } catch (const std::exception&) {
        return Problem::InvalidSelection;
    }
    out.parameters = std::move(out.reconciliation.values);
    out.local = in.entry.parameters;
    return out;
}
inline std::variant<Appearance, Problem> resolve(const ResolveInput& in, const std::string& concreteWallpaper,
    const std::filesystem::path& path) {
    return resolve(in, concreteWallpaper, path, swselection::same_wallpaper);
}

// The wall clock the playlist conditions are evaluated against. Kept separate from
// the monotonic playback clock: conditions are civil time, cycling is elapsed time,
// and the two must not be conflated across a DST change or a resume.
inline swplaylist::CivilMinute civil_now(const SYSTEMTIME& local) {
    return {static_cast<unsigned>(local.wDayOfWeek == 0 ? 6 : local.wDayOfWeek - 1), static_cast<unsigned>(local.wHour * 60 + local.wMinute)};
}
inline swplaylist::CivilMinute civil_now() {
    SYSTEMTIME local{};
    GetLocalTime(&local);
    return civil_now(local);
}
}
