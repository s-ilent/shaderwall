#pragma once
// Windows texture adapter, not a second implementation of gallery widgets.
#include "gallery_view.h"
namespace swgallery {
using Thumb = Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>;
using ThumbnailCache = Cache<Thumb>;
inline const Thumb* thumbnail(ThumbnailCache& cache, ID3D11Device* device, const swlibrary::fs::path& key) {
    return cache.get(key, [&](const auto& path) {try{return swlibrary::load_thumbnail(device,path);}catch(const std::exception&){return Thumb{};} });
}
inline ImTextureID texture_id(const Thumb& value) { return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(value.Get())); }
inline Image lookup(ThumbnailCache& cache, ID3D11Device* device, const swlibrary::Entry& e) {
    auto* tex = thumbnail(cache, device, e.folder);
    return {tex && *tex ? texture_id(*tex) : ImTextureID_Invalid, tex != nullptr};
}
inline bool card(const swlibrary::Entry& e, size_t, bool selected, float width, float height, float imageHeight, const swtheme::Palette& palette, ThumbnailCache& cache, ID3D11Device* device) {
    return card_view(e, selected, width, height, imageHeight, palette, [&](const auto& entry) { return lookup(cache, device, entry); });
}
inline int grid(const std::vector<swlibrary::Entry>& entries, const std::vector<size_t>& indices, int selected, ThumbnailCache& cache, ID3D11Device* device, const swtheme::Palette& palette) {
    return grid_view(entries, indices, selected, palette, [&](const auto& e) { return lookup(cache, device, e); });
}
}
