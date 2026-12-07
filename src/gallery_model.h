#pragma once
// Editor-only gallery layout/filtering and the ShaderWall view over the
// portable presentation layer. The widgets themselves live in ui/ui_gallery.h.
#include "library_model.h"
#include "ui/ui_gallery_model.h"
#include "utf8_path.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>
namespace swgallery {
// Filter modes the toolbar exposes. The mask in ItemView carries these bits.
enum class Mode { all = 0,
    sdr = 1,
    hdr = 2 };
inline std::string fold(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}
// The card detail line. Compact mode drops the container format and keeps the
// range, which is the part a user chooses by.
inline std::string detail_for(const swlibrary::Entry& e, bool compact) {
    auto format = swlibrary::extension(e.payload).substr(1);
    for (auto& c : format)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return std::string(e.hdr ? "HDR" : "SDR") + (compact ? "" : swutf8::bytes(u8" · ") + format);
}
inline ItemView view_of(const swlibrary::Entry& e, bool compact = false) {
    ItemView v;
    v.key = swutf8::path(e.folder);
    v.title = e.title;
    v.detail = detail_for(e, compact);
    v.search = e.title;
    v.filter = e.hdr ? "hdr" : "sdr";
    return v;
}
inline ItemList views_of(const std::vector<swlibrary::Entry>& entries, bool compact = false) {
    ItemList out;
    out.reserve(entries.size());
    for (const auto& e : entries) out.push_back(view_of(e, compact));
    return out;
}
// Named distinctly from the portable filtered(): this one takes library entries
// and a typed Mode, so calling it by the same name invited the wrong overload.
inline std::vector<std::size_t> filtered_entries(const std::vector<swlibrary::Entry>& entries, const std::string& query, Mode mode) {
    return swgallery::filtered(views_of(entries), query, mode == Mode::all ? std::string{} : mode == Mode::hdr ? "hdr"
                                                                                                               : "sdr");
}
using Layout = swui::GridLayout;
inline Layout layout(float available, float gap, float desired) { return swui::grid_layout(available, gap, desired); }
inline std::size_t rows(std::size_t count, std::size_t columns) { return swui::grid_rows(count, columns); }
// Keyed by the wallpaper folder, as the editor has always done.
template <class Value>
using Cache = swui::Cache<swlibrary::fs::path, Value>;
// The portable layer knows an entry only by its opaque key, which for this
// product is the library folder. Call sites that need the payload — the hover
// preview in particular — resolve it here rather than the host view carrying
// product fields into ui/.
inline const swlibrary::Entry* entry_for(const std::vector<swlibrary::Entry>& entries, const ItemView& view) {
    for (const auto& e : entries)
        if (swutf8::path(e.folder) == view.key) return &e;
    return nullptr;
}
}
