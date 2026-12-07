#pragma once
// Windows texture adapter, not a second implementation of gallery widgets.
#include "gallery_model.h"
#include "ui/ui_gallery.h"
namespace swgallery {
using Thumb = Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>;
using ThumbnailCache = Cache<Thumb>;
inline const Thumb* thumbnail(ThumbnailCache& cache, ID3D11Device* device, const swlibrary::fs::path& key) {
    return cache.get(key, [&](const auto& path) {try{return swlibrary::load_thumbnail(device,path);}catch(const std::exception&){return Thumb{};} });
}
inline ImTextureID texture_id(const Thumb& value) { return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(value.Get())); }
inline Image lookup(ThumbnailCache& cache, ID3D11Device* device, const swlibrary::fs::path& folder) {
    auto* tex = thumbnail(cache, device, folder);
    return {tex && *tex ? texture_id(*tex) : ImTextureID_Invalid, tex != nullptr};
}
inline Image lookup(ThumbnailCache& cache, ID3D11Device* device, const ItemView& e) {
    return lookup(cache, device, swlibrary::fs::path(swutf8::widen(e.key)));
}
inline Image lookup(ThumbnailCache& cache, ID3D11Device* device, const swlibrary::Entry& e) {
    return lookup(cache, device, e.folder);
}
// The card takes an ItemView, so the adapter resolves the folder from the key it
// already put there rather than being handed the entry twice.
inline bool card(const ItemView& e, bool selected, float width, float height, float imageHeight, const swtheme::Palette& palette, ThumbnailCache& cache, ID3D11Device* device) {
    return card_view(e, selected, width, height, imageHeight, palette, [&](const ItemView& item) { return lookup(cache, device, item); });
}
inline int grid(const ItemList& entries, const std::vector<std::size_t>& indices, int selected, ThumbnailCache& cache, ID3D11Device* device, const swtheme::Palette& palette) {
    return grid_view(entries, indices, selected, palette, [&](const ItemView& e) { return lookup(cache, device, e); });
}
}
