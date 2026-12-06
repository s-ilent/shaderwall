#pragma once
// Editor-only gallery layout/filtering and the ShaderWall-typed thumbnail cache.
// The portable layout and residency live in ui/ui_gallery_model.h.
#include "library_model.h"
#include "ui/ui_gallery_model.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>
namespace swgallery {
enum class Mode { all,
    sdr,
    hdr };
inline std::string fold(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}
inline std::vector<std::size_t> filtered(const std::vector<swlibrary::Entry>& entries, const std::string& query, Mode mode) {
    const auto needle = fold(query);
    std::vector<std::size_t> out;
    out.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        if ((mode == Mode::hdr && !e.hdr) || (mode == Mode::sdr && e.hdr)) continue;
        if (fold(e.title).find(needle) != std::string::npos) out.push_back(i);
    }
    return out;
}
using Layout = swui::GridLayout;
inline Layout layout(float available, float gap, float desired) { return swui::grid_layout(available, gap, desired); }
inline std::size_t rows(std::size_t count, std::size_t columns) { return swui::grid_rows(count, columns); }
// Keyed by the wallpaper folder, as the editor has always done.
template <class Value>
using Cache = swui::Cache<swlibrary::fs::path, Value>;
}
