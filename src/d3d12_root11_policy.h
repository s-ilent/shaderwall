#pragma once
namespace sw12 {
// Only the recurring wallpaper graphics roots are converted. The compute LUT
// baker, mipper and UI retain their existing signatures and lifetime contracts.
enum class WallpaperRoot { Single,
    Graph };
enum class RootData { Volatile,
    WhileExecuting,
    None };
struct RootRangePolicy {
    bool descriptorsVolatile;
    RootData data;
};
constexpr bool use_root11(bool requested, bool serializer, bool supported) noexcept {
    return requested && serializer && supported;
}
constexpr RootData wallpaper_cbv_policy() noexcept { return RootData::WhileExecuting; }
constexpr RootRangePolicy wallpaper_range_policy(WallpaperRoot root, bool sampler) noexcept {
    // Graph SRV slots are rewritten on every recording, and feedback data can
    // be written by other passes. Do not promise their data is static yet.
    if (sampler) return {false, RootData::None};
    return root == WallpaperRoot::Single ? RootRangePolicy{false, RootData::WhileExecuting} : RootRangePolicy{true, RootData::Volatile};
}
}
