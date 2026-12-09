#pragma once
// Which HLSL compiler a load path uses.
//
// This is a run-time value chosen from the renderer that will draw the result,
// not an executable-wide preprocessor switch: one executable can drive both
// backends. Direct3D 12 submits DXIL only (the pipeline boundaries reject
// anything else), so it always needs DXC. Direct3D 11 keeps FXC and DXBC.
//
// Whether a build actually contains the DXC runtime is still a build fact; the
// callers that cannot fall back check it and fail loudly.
namespace swshader {
enum class Toolchain { Fxc,
    Dxc };
constexpr Toolchain toolchain_for(bool d3d12) noexcept { return d3d12 ? Toolchain::Dxc : Toolchain::Fxc; }
constexpr bool emits_dxil(Toolchain t) noexcept { return t == Toolchain::Dxc; }
constexpr const char* toolchain_label(Toolchain t) noexcept { return t == Toolchain::Dxc ? "DXC" : "FXC"; }
} // namespace swshader
