#pragma once
// Editor-only local library. No graphics, compiler, or Windows dependency.
#include "settings.h"
#include "defaults_config.h"
#include "package.h"
#include "authored_color.h"
#include "graph_source.h"
#include <algorithm>
#include <optional>
namespace swlibrary {
namespace fs = std::filesystem;
constexpr size_t maxEntries = 2048, maxSource = 8u * 1024u * 1024u, thumbWidth = 320, thumbHeight = 180, thumbBytes = thumbWidth * thumbHeight * 4;
inline std::string extension(const fs::path& p) {
    auto s = p.extension().u8string();
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}
inline std::string output_extension(const fs::path& p) {
    const auto e = extension(p);
    if (!swformat::has(e, swformat::Import)) throw std::runtime_error("Unsupported library input extension");
    return swformat::output_extension(e);
}
inline bool ordinary(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(p, ec)) && !ec;
}
inline std::string read(const fs::path& p, size_t limit) {
    if (!ordinary(p)) throw std::runtime_error("Missing or nonregular library file");
    return swfile::read(p, limit, "library file");
}
inline void write(const fs::path& p, const std::string& bytes) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    f.close();
    if (!f) throw std::runtime_error("Cannot write library file");
}
inline bool valid_id(const std::string& s) {
    if (s.size() != 38 || s.front() != '{' || s.back() != '}') return false;
    for (size_t i = 1; i < 37; ++i) {
        char c = s[i];
        if (i == 9 || i == 14 || i == 19 || i == 24) {
            if (c != '-') return false;
        } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
    }
    return true;
}
inline void validate_title(const std::string& s) {
    if (s.empty() || s.size() > 1024 || !swsettings::utf8(s)) throw std::runtime_error("Invalid wallpaper title");
}
// Authored colour contract and input schema for any loadable payload.
// A graph declares its metadata above its passes and its pass bodies are HLSL, so
// the single-pass reader rejects it; dispatch on the format instead so every
// consumer of the library sees one answer.
inline swcolor::AuthoredColor authored_color_of(const std::string& data, const std::string& ext) {
    const auto* f = swformat::find(ext);
    if (!f) throw std::runtime_error("Unsupported payload");
    switch (f->kind) {
    case swformat::Kind::Graph:
        return swg::parse_source(data).hdr ? swcolor::AuthoredColor::HDR_linear : swcolor::AuthoredColor::SDR_linear;
    case swformat::Kind::Package:
        return swp::parse(data).hdr ? swcolor::AuthoredColor::HDR_linear : swcolor::AuthoredColor::SDR_linear;
    default:
        return swcolor::authored_metadata(data).description.color;
    }
}
inline swparam::Schema schema_of(const std::string& data, const std::string& ext) {
    const auto* f = swformat::find(ext);
    if (!f) return {};
    switch (f->kind) {
    case swformat::Kind::Graph: return swg::parse_source(data).schema;
    case swformat::Kind::Package: return swp::parse(data).schema;
    default: return swcolor::authored_metadata(data).schema;
    }
}
// These six exact titles were shipped as bundled native HLSL entries.
// Keep the stored title and payload intact; normalize only the displayed name.
inline std::string display_title(const std::string& title, const fs::path& payload) {
    if (extension(payload) == ".hlsl") {
        for (const char* name : {"Oil Slick", "Newton", "Fire", "Plasma", "Biolume", "Ferro"})
            if (title == std::string("SPECTRA: ") + name) return name;
    }
    return title;
}
struct Entry {
    fs::path folder, payload;
    std::string title;
    bool hdr = false;
    // Non-empty for a linked entry: the catalogue id its payload resolves from.
    std::string bundledId;
};
inline bool already_offered(const swdefaults::Entry& seed, const std::vector<Entry>& entries, const std::vector<std::string>& marker) {
    const std::string reference = std::string(swsettings::bundled_prefix) + seed.id;
    for (const auto& key : marker)
        if (key == reference || (!swsettings::is_bundled(key) && display_title(key, "wallpaper.hlsl") == seed.title)) return true;
    for (const auto& entry : entries)
        if (entry.bundledId == seed.id || swdefaults::trim_title(entry.title) == seed.title) return true;
    return false;
}
// Inspector-only, read on selection or explicit library refresh. A package
// header describes counts and schema without loading compiled code or textures.
using InspectorRows = std::vector<std::pair<std::string, std::string>>;
inline const char* inspector_source(const fs::path& payload) { return swformat::label(extension(payload)); }
inline InspectorRows inspector_metadata(const Entry& e) {
    InspectorRows rows;
    const auto append_schema = [&](const swparam::Schema& schema) {
        if (!schema.parameters.empty()) rows.emplace_back("Parameters", std::to_string(schema.parameters.size()));
        if (!schema.presets.empty()) rows.emplace_back("Presets", std::to_string(schema.presets.size()));
        if (schema.cursor) rows.emplace_back("Cursor input", "Supported");
    };
    const auto ext = extension(e.payload);
    if (ext == ".hlsl") {
        const auto m = swcolor::authored_metadata(read(e.payload, maxSource));
        using Color = swcolor::AuthoredColor;
        using Gamut = swcolor::Gamut;
        if ((m.description.color == Color::HDR_linear) != e.hdr) throw std::runtime_error("Library mode does not match shader metadata");
        rows.emplace_back("Encoding", m.description.color == Color::SDR_sRGB ? "sRGB" : "Linear");
        rows.emplace_back("Colour gamut", m.description.gamut == Gamut::Rec709 ? "Rec. 709" : m.description.gamut == Gamut::Rec2020 ? "Rec. 2020"
                                                                                                                                    : "Display P3");
        append_schema(m.schema);
    } else if (ext == ".swg") {
        if (!ordinary(e.payload)) throw std::runtime_error("Missing or nonregular graph source");
        const auto data = read(e.payload, maxSource);
        const auto graph = swg::parse_source(data);
        if (graph.hdr != e.hdr) throw std::runtime_error("Library mode does not match graph metadata");
        rows.emplace_back("Encoding", "Linear");
        rows.emplace_back("Passes", std::to_string(graph.passes.size()));
        if (!graph.buffers.empty()) rows.emplace_back("Buffers", std::to_string(graph.buffers.size()));
        append_schema(graph.schema);
    } else if (ext == ".swp") {
        if (!ordinary(e.payload)) throw std::runtime_error("Missing or nonregular shader package");
        std::ifstream in(e.payload, std::ios::binary);
        std::string header(16, '\0');
        if (!in.read(header.data(), 16)) throw std::runtime_error("Truncated shader package header");
        const bool v8 = header.compare(0, 4, "SWP8") == 0;
        if (!v8 && header.compare(0, 4, "SWP7") != 0) throw std::runtime_error("Unknown shader package version");
        swp::Reader r{header, 4};
        const auto assets = r.u32(), passes = r.u32(), flags = r.u32();
        if (assets > 20 || passes < 1 || passes > 5 || flags > 1 || (flags == 1) != e.hdr)
            throw std::runtime_error("Invalid shader package header");
        rows.emplace_back("Package version", v8 ? "SWP8" : "SWP7");
        rows.emplace_back("Passes", std::to_string(passes));
        if (assets) rows.emplace_back("Assets", std::to_string(assets));
        if (flags == 1) rows.emplace_back("Encoding", "Linear");
        swparam::Schema schema;
        if (v8) {
            std::string length(4, '\0');
            if (!in.read(length.data(), 4)) throw std::runtime_error("Truncated shader metadata size");
            swp::Reader sizeReader{length};
            const auto n = sizeReader.u32();
            if (!n || n > swparam::maxMetadataBytes) throw std::runtime_error("Invalid shader metadata size");
            std::string wire(n, '\0');
            if (!in.read(wire.data(), static_cast<std::streamsize>(n))) throw std::runtime_error("Truncated shader metadata");
            schema = swp::metadata_schema(wire);
        }
        append_schema(schema);
    }
    // Raw DXBC has no authored schema/encoding declarations. Do not guess.
    return rows;
}
inline int find_folder(const std::vector<Entry>& entries, const fs::path& folder) {
    for (size_t i = 0; i < entries.size(); ++i)
        if (entries[i].folder == folder) return static_cast<int>(i);
    return -1;
}
// A linked entry stores a catalogue id instead of a payload copy, so a bundled
// shader update reaches it without touching the user's library. The payload is
// resolved from the install tree on every scan; a folder whose id left the
// catalogue, or whose file is missing, is treated as malformed and skipped.
inline bool linked(const fs::path& folder) { return ordinary(folder / "bundled.txt"); }
inline bool linked_id(const fs::path& folder, std::string& id) {
    if (!linked(folder)) return false;
    id = read(folder / "bundled.txt", 64);
    while (!id.empty() && (id.back() == '\n' || id.back() == '\r' || id.back() == ' ' || id.back() == '\t')) id.pop_back();
    if (!swsettings::bundled_id_valid(id)) throw std::runtime_error("Invalid linked wallpaper id");
    return true;
}
// A local entry stores its payload as wallpaper.<ext>. Which extensions can
// appear comes from the registry, so a new format needs no edit here.
inline fs::path local_payload(const fs::path& folder) {
    fs::path payload;
    swformat::each(swformat::Import, [&](const swformat::Format& f) {
        auto p = folder / (std::string("wallpaper") + std::string(f.extension));
        if (!ordinary(p)) return;
        if (!payload.empty()) throw std::runtime_error("Ambiguous wallpaper payload");
        payload = p;
    });
    if (payload.empty()) throw std::runtime_error("Missing wallpaper payload");
    return payload;
}
inline Entry entry(const fs::path& folder) {
    auto mode = read(folder / "mode.txt", 4);
    if (mode != "hdr" && mode != "sdr") throw std::runtime_error("Invalid library output mode");
    auto title = read(folder / "title.txt", 1024);
    validate_title(title);
    std::string id;
    if (linked_id(folder, id)) {
        // The caller resolves the id; without a catalogue it is not an entry.
        throw std::runtime_error("Linked wallpaper requires a catalogue");
    }
    const auto payload = local_payload(folder);
    return {folder, payload, display_title(title, payload), mode == "hdr", {}};
}
inline Entry entry(const fs::path& folder, const swdefaults::Config& catalog, const fs::path& exe) {
    auto mode = read(folder / "mode.txt", 4);
    if (mode != "hdr" && mode != "sdr") throw std::runtime_error("Invalid library output mode");
    auto title = read(folder / "title.txt", 1024);
    validate_title(title);
    std::string id;
    if (!linked_id(folder, id)) {
        const auto payload = local_payload(folder);
        return {folder, payload, display_title(title, payload), mode == "hdr", {}};
    }
    const auto* e = catalog.find(id);
    if (!e) throw std::runtime_error("Bundled wallpaper is no longer shipped: " + id);
    auto payload = catalog.payload(*e, exe);
    if (!ordinary(payload)) throw std::runtime_error("Missing bundled wallpaper payload: " + e->file);
    return {folder, payload, display_title(title, payload), mode == "hdr", id};
}
inline std::vector<Entry> scan(const fs::path& root, const swdefaults::Config& catalog, const fs::path& exe) {
    std::vector<Entry> out;
    std::error_code ec;
    if (!fs::exists(root, ec)) {
        if (ec) throw std::runtime_error("Cannot inspect wallpaper library");
        return out;
    }
    if (!fs::is_directory(fs::symlink_status(root))) throw std::runtime_error("Library root is not a directory");
    size_t seen = 0;
    for (const auto& item : fs::directory_iterator(root)) {
        if (++seen > maxEntries) throw std::runtime_error("Wallpaper library directory limit exceeded");
        if (!valid_id(item.path().filename().u8string()) || !fs::is_directory(item.symlink_status())) continue;
        try {
            out.push_back(entry(item.path(), catalog, exe));
        } catch (const std::exception&) { /* Ignore incomplete or malformed entries. */
        }
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.title == b.title ? a.folder < b.folder : a.title < b.title; });
    return out;
}
inline std::vector<Entry> scan(const fs::path& root) {
    std::vector<Entry> out;
    std::error_code ec;
    if (!fs::exists(root, ec)) {
        if (ec) throw std::runtime_error("Cannot inspect wallpaper library");
        return out;
    }
    if (!fs::is_directory(fs::symlink_status(root))) throw std::runtime_error("Library root is not a directory");
    size_t seen = 0;
    for (const auto& item : fs::directory_iterator(root)) {
        if (++seen > maxEntries) throw std::runtime_error("Wallpaper library directory limit exceeded");
        if (!valid_id(item.path().filename().u8string()) || !fs::is_directory(item.symlink_status())) continue;
        try {
            out.push_back(entry(item.path()));
        } catch (const std::exception&) { /* Ignore incomplete or malformed entries. */
        }
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.title == b.title ? a.folder < b.folder : a.title < b.title; });
    return out;
}
inline void validate_payload(const fs::path& p, bool hdr) {
    auto e = extension(p);
    const auto* format = swformat::find(e);
    if (!format) throw std::runtime_error("Unsupported payload");
    auto data = read(p, e == ".swp" ? swp::MaxPackage : maxSource);
    if (data.empty()) throw std::runtime_error("Empty wallpaper");
    switch (format->kind) {
    case swformat::Kind::Graph:
        if (swg::parse_source(data).hdr != hdr) throw std::runtime_error("Library metadata does not match authored graph");
        break;
    case swformat::Kind::Package:
        swp::require_authored_mode(swp::parse(data), hdr);
        break;
    case swformat::Kind::Hlsl:
        if ((swcolor::authored_metadata(data).description.color == swcolor::AuthoredColor::HDR_linear) != hdr)
            throw std::runtime_error("Library metadata does not match authored shader");
        break;
    case swformat::Kind::Dxbc:
        if (data.size() < 32 || data.compare(0, 4, "DXBC")) throw std::runtime_error("Invalid DXBC header");
        break;
    default:
        // A translator input is not a loadable payload; importing produces a
        // package, so one stored directly is a mistake rather than a variant.
        if (!swformat::has(e, swformat::Metadata)) throw std::runtime_error("Unsupported payload");
        break;
    }
}
// Check cheaply before scheduling a render; a truncated or nonregular file
// is not a valid cached thumbnail.
inline bool has_thumbnail(const fs::path& folder) {
    auto p = folder / "thumbnail.rgba";
    if (!ordinary(p)) return false;
    std::error_code ec;
    auto size = fs::file_size(p, ec);
    return !ec && size == thumbBytes;
}
inline std::string thumbnail(const fs::path& folder) {
    auto s = read(folder / "thumbnail.rgba", thumbBytes);
    if (s.size() != thumbBytes) throw std::runtime_error("Invalid thumbnail size");
    return s;
}
// Stage is ignored by scan until the directory is atomically renamed on the same volume.
struct Stage {
    fs::path path, final;
    Stage(const fs::path& root, const std::string& id) {
        if (!valid_id(id)) throw std::runtime_error("Invalid library ID");
        fs::create_directories(root);
        if (!fs::is_directory(fs::symlink_status(root))) throw std::runtime_error("Invalid library root");
        // scan() bounds the whole directory, including incomplete entries.
        // Do not publish imports that would make the library unscannable.
        size_t count = 0;
        for (auto it = fs::directory_iterator(root); it != fs::directory_iterator(); ++it)
            if (++count >= maxEntries) throw std::runtime_error("Wallpaper library directory limit reached");
        final = root / id;
        path = root / (".pending-" + id);
        if (fs::exists(final) || !fs::create_directory(path)) throw std::runtime_error("Library entry already exists");
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;
    ~Stage() noexcept {
        std::error_code ec;
        if (path.empty()) return;
        // Destructors must not propagate; this also runs during unwinding.
        try {
            fs::remove_all(path, ec);
        } catch (...) {
        }
    }
    Entry commit(const std::string& title, bool hdr) {
        if (path.empty()) throw std::runtime_error("Library entry already committed");
        validate_title(title);
        write(path / "title.txt", title);
        write(path / "mode.txt", hdr ? "hdr" : "sdr");
        auto e = entry(path);
        validate_payload(e.payload, hdr);
        if (fs::exists(final)) throw std::runtime_error("Library entry already exists");
        Entry result{final, final / e.payload.filename(), e.title, hdr, {}};
        fs::rename(path, final);
        path.clear();
        return result;
    }
    // Bundled entries publish a catalogue id instead of a payload copy, so the
    // install directory stays the single source for the shader bytes.
    Entry commit_linked(const std::string& title, bool hdr, const std::string& bundledId, const Entry& payload) {
        if (path.empty()) throw std::runtime_error("Library entry already committed");
        if (!swsettings::bundled_id_valid(bundledId)) throw std::runtime_error("Invalid linked wallpaper id");
        validate_title(title);
        write(path / "title.txt", title);
        write(path / "mode.txt", hdr ? "hdr" : "sdr");
        write(path / "bundled.txt", bundledId);
        if (fs::exists(final)) throw std::runtime_error("Library entry already exists");
        Entry result{final, payload.payload, title, hdr, bundledId};
        fs::rename(path, final);
        path.clear();
        return result;
    }
};
}
