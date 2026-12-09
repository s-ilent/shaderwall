#pragma once
// The one list of shader payload formats.
//
// Every gate that accepts or rejects a shader file consults this table: the
// catalogue schema, the library importer and seeder, the editor's file dialog and
// its validation, the screensaver, and the loader itself. Before it existed, each
// gate kept its own literal list of extensions, so adding one format meant finding
// six of them. Adding .swg missed three, and the only symptom was a wallpaper that
// validated, registered, and then refused to load.
//
// This header describes what a format IS and what it may be used FOR. It does not
// know how to load one: that stays with the loader, which is the only place with
// an interest in compiled bytecode.
//
// Portable: no Windows headers, so the catalogue and library layers can include it.
#include <cstddef>
#include <string>
#include <string_view>

namespace swformat {
enum class Kind {
    Hlsl,
    Glsl,
    Json,
    Graph,
};

// What a gate is asking about. A capability is a fact about the format, not a
// decision by the caller, so a new gate asks a new question here rather than
// re-listing extensions.
enum Caps : unsigned {
    None = 0,
    // May be named by a bundled catalogue entry. Compiled or single-file source
    // only: an importer input has no meaning beside the executable.
    Catalogue = 1u << 0,
    // May be imported into the wallpaper library.
    Import = 1u << 1,
    // May be assigned to the screensaver.
    ScreenSaver = 1u << 2,
    // Renders as a pass graph rather than a single image pass.
    MultiPass = 1u << 3,
    // Carries parameter, preset or cursor metadata.
    Metadata = 1u << 4,
    // Importing needs the offline translator, which is a development dependency.
    NeedsTool = 1u << 5,
};

struct Format {
    Kind kind;
    std::string_view extension; // leading dot, lower case
    std::string_view label;     // for the inspector and the file dialog
    unsigned caps;
};

// Labels are user-visible in the inspector, so they keep the exact spelling the
// editor has always shown for each format.
//
// Shader source is authoritative: a compiled binary is never a supported
// wallpaper distribution format. DXBC, DXIL and compiled-only SWP packages are
// internal, disposable cache representations with no cross-version compatibility
// guarantee, so they do not appear here and can neither be imported nor
// assigned.
inline constexpr Format formats[] = {
    {Kind::Hlsl, ".hlsl", "HLSL", Catalogue | Import | ScreenSaver | Metadata},
    {Kind::Glsl, ".glsl", "GLSL", Import | NeedsTool},
    {Kind::Json, ".json", "JSON", Import | NeedsTool},
    {Kind::Graph, ".swg", "Graph source", Catalogue | Import | ScreenSaver | MultiPass | Metadata},
};

// A translated GLSL/JSON wallpaper is stored as complete HLSL: the wrapper is
// part of the source, so the loader must not wrap it again. The first line says
// so, and the shader-input schema is kept beside it in schema.bin because the
// translation carries no parameter declarations of its own.
inline constexpr const char* prewrappedMarker = "// @shaderwall translated";
inline constexpr const wchar_t* schemaSidecar = L"schema.bin";

inline std::string fold(std::string_view ext) {
    std::string out(ext);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

inline const Format* find(const std::string& extension) {
    const auto lower = fold(extension);
    for (const auto& f : formats)
        if (f.extension == lower) return &f;
    return nullptr;
}

inline bool has(const std::string& extension, unsigned cap) {
    const auto* f = find(extension);
    return f && (f->caps & cap) != 0;
}

inline const char* label(const std::string& extension) {
    const auto* f = find(extension);
    return f ? f->label.data() : "Unknown";
}

// Importing a translator input produces a package; every other format keeps its
// own extension so the library entry names the format it actually holds.
inline std::string output_extension(const std::string& extension) {
    const auto lower = fold(extension);
    // A translator input becomes authoritative HLSL source, not a package.
    if (lower == ".glsl" || lower == ".json") return ".hlsl";
    return lower;
}

// Every extension eligible for a capability, for code that must enumerate them
// rather than test one path.
template <class Fn>
inline void each(unsigned cap, Fn&& fn) {
    for (const auto& f : formats)
        if (f.caps & cap) fn(f);
}

// A Win32 file-dialog filter built from the same table, so the dialog can never
// offer a format the importer rejects.
inline std::wstring filter(unsigned cap) {
    std::wstring out;
    for (const auto& f : formats) {
        if (!(f.caps & cap)) continue;
        if (!out.empty()) out += L";";
        out += L"*";
        out.append(f.extension.begin(), f.extension.end());
    }
    return out;
}
} // namespace swformat
