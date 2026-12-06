#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace swcolor {
// UnknownSDR is the older DXGI non-HDR result; it cannot distinguish WCG from SDR.
enum class Mode : uint32_t { UnknownSDR,
    SDR,
    WCG,
    HDR };
enum Field : uint32_t { ModeKnown = 1,
    WhiteKnown = 2,
    PeakKnown = 4,
    BlackKnown = 8,
    FullFrameKnown = 16,
    PrimariesKnown = 32,
    DepthKnown = 64,
    HeadroomKnown = 128 };
struct XY {
    float x, y;
};
struct Primaries {
    XY red, green, blue, white;
};
inline constexpr Primaries rec709{{.64f, .33f}, {.30f, .60f}, {.15f, .06f}, {.3127f, .3290f}};
inline constexpr float scrgbWhiteNits = 80.f;
inline constexpr float nominalWhiteNits = 80.f;
struct Report {
    Mode mode = Mode::UnknownSDR;
    float whiteNits = 0, peakNits = 0, minNits = -1, fullFrameNits = 0;
    Primaries primaries{};
    uint32_t bitDepth = 0;
    float relativeHeadroom = 0; // e.g. macOS EDR; zero means unavailable
};
struct DisplayDescription {
    Mode mode = Mode::UnknownSDR;
    float whiteNits = nominalWhiteNits;
    // These are reported limits, not measured brightness or guaranteed sustained output.
    float peakNits = 0, minNits = 0, fullFrameNits = 0;
    Primaries primaries = rec709;
    uint32_t bitDepth = 0, validFields = 0;
    float relativeHeadroom = 0;
    bool preview = false;
    bool linearSDR = false; // selected scRGB SDR/WCG surface, not a physical capability
    bool packedHDR = false; // selected opaque PQ/Rec.2020 surface
    bool hdr() const { return mode == Mode::HDR; }
    float effective_peak() const {
        if (!hdr()) return whiteNits;
        if (validFields & HeadroomKnown) return whiteNits * relativeHeadroom;
        return peakNits > whiteNits ? peakNits : whiteNits;
    }
};
inline bool positive(float v) { return std::isfinite(v) && v > 0 && v <= 10000.f; }
inline bool valid_xy(XY p) { return std::isfinite(p.x) && std::isfinite(p.y) && p.x >= 0 && p.y > 0 && p.x + p.y <= 1.0001f; }
inline float cross(XY a, XY b, XY c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
inline bool valid_primaries(const Primaries& p) {
    if (!valid_xy(p.red) || !valid_xy(p.green) || !valid_xy(p.blue) || !valid_xy(p.white)) return false;
    const float area = cross(p.red, p.green, p.blue);
    if (std::abs(area) < 1.e-5f) return false;
    // A valid RGB white lies inside its primary triangle. Allow rounding in OS metadata.
    return cross(p.red, p.green, p.white) / area >= -.0001f && cross(p.green, p.blue, p.white) / area >= -.0001f && cross(p.blue, p.red, p.white) / area >= -.0001f;
}
inline float windows_white_nits(uint32_t thousandths) { return static_cast<float>(thousandths) * (scrgbWhiteNits / 1000.f); }
inline DisplayDescription describe(const Report& r) {
    DisplayDescription d;
    d.mode = r.mode;
    if (r.mode != Mode::UnknownSDR) d.validFields |= ModeKnown;
    // In SDR the 80-nit reference is nominal; OS white scaling is only used in HDR.
    if (d.hdr() && positive(r.whiteNits) && r.whiteNits >= 1.f) {
        d.whiteNits = r.whiteNits;
        d.validFields |= WhiteKnown;
    }
    if (d.hdr() && std::isfinite(r.relativeHeadroom) && r.relativeHeadroom >= 1.f && r.relativeHeadroom <= 10000.f / d.whiteNits) {
        d.relativeHeadroom = r.relativeHeadroom;
        d.validFields |= HeadroomKnown;
    }
    if (positive(r.peakNits)) {
        d.peakNits = r.peakNits;
        d.validFields |= PeakKnown;
    }
    if ((d.validFields & PeakKnown) && std::isfinite(r.minNits) && r.minNits >= 0 && r.minNits < d.peakNits) {
        d.minNits = r.minNits;
        d.validFields |= BlackKnown;
    }
    if ((d.validFields & PeakKnown) && positive(r.fullFrameNits) && r.fullFrameNits <= d.peakNits) {
        d.fullFrameNits = r.fullFrameNits;
        d.validFields |= FullFrameKnown;
    }
    if (valid_primaries(r.primaries)) {
        d.primaries = r.primaries;
        d.validFields |= PrimariesKnown;
    }
    if (r.bitDepth >= 6 && r.bitDepth <= 32) {
        d.bitDepth = r.bitDepth;
        d.validFields |= DepthKnown;
    }
    return d;
}
inline DisplayDescription preview_display() {
    auto d = describe({Mode::SDR, 0, nominalWhiteNits, -1, nominalWhiteNits, rec709, 8});
    d.preview = true;
    return d;
}
// Shader ABI: b7 / set 0 binding 7, independent of presentation backend.
enum class SurfaceEncoding : uint32_t { SRGB = 0,
    RelativeLinear = 1,
    AbsoluteScRGB = 2,
    PQ2020 = 3 };
// Storage and transport are resolved together, independently of authored colour.
enum class SurfaceFormat { SDR8,
    SDR10,
    LinearSDR16,
    ScRGB16,
    PQ10 };
inline constexpr bool hdr_surface(SurfaceFormat f) { return f == SurfaceFormat::ScRGB16 || f == SurfaceFormat::PQ10; }
inline constexpr bool fp16_surface(SurfaceFormat f) { return f == SurfaceFormat::ScRGB16 || f == SurfaceFormat::LinearSDR16; }
inline constexpr bool packed_surface(SurfaceFormat f) { return f == SurfaceFormat::SDR10 || f == SurfaceFormat::PQ10; }
inline constexpr SurfaceEncoding surface_encoding(SurfaceFormat f) {
    switch (f) {
    case SurfaceFormat::LinearSDR16: return SurfaceEncoding::RelativeLinear;
    case SurfaceFormat::ScRGB16: return SurfaceEncoding::AbsoluteScRGB;
    case SurfaceFormat::PQ10: return SurfaceEncoding::PQ2020;
    default: return SurfaceEncoding::SRGB;
    }
}
// An unsupported PQ request is not retried by an unrelated resize.
inline constexpr SurfaceFormat surface_attempt(SurfaceFormat requested, SurfaceFormat effective, SurfaceFormat next) {
    return next == requested ? effective : next;
}
struct alignas(16) DisplayInfo {
    float whiteNits, peakNits, headroom;
    uint32_t hdr;
    uint32_t preview;
    SurfaceEncoding encoding;
    // Reserved word 0 stays zero in host buffers; word 1 stores exposure gain minus one as float bits.
    uint32_t padding[2];
};
static_assert(std::is_standard_layout_v<DisplayInfo> && sizeof(DisplayInfo) == 32 && alignof(DisplayInfo) == 16 && offsetof(DisplayInfo, hdr) == 12 && offsetof(DisplayInfo, preview) == 16 && offsetof(DisplayInfo, encoding) == 20 && offsetof(DisplayInfo, padding) == 24);
inline DisplayInfo shader_info(const DisplayDescription& d) {
    const float peak = d.effective_peak();
    return {d.whiteNits, peak, peak / d.whiteNits, d.hdr() ? 1u : 0u, d.preview ? 1u : 0u,
        d.hdr()           ? (d.packedHDR ? SurfaceEncoding::PQ2020 : SurfaceEncoding::AbsoluteScRGB)
            : d.linearSDR ? SurfaceEncoding::RelativeLinear
                          : SurfaceEncoding::SRGB,
        {0, 0}};
}
// A display capable of HDR may still be receiving SDR content. Keep the OS white,
// but expose only the headroom available to the actual presentation target.
inline DisplayDescription presentation_display(DisplayDescription d, bool hdrOutput) {
    if (!hdrOutput && d.hdr()) {
        d.packedHDR = false;
        d.mode = Mode::SDR;
        d.relativeHeadroom = 0;
        d.validFields &= ~HeadroomKnown;
    }
    return d;
}
// User preferences and the physical display determine the actual output surface.
// Preview always describes a virtual SDR target, regardless of the monitor.
struct Presentation {
    DisplayDescription display;
    bool highPrecisionSDR = false;
    SurfaceFormat format() const {
        if (display.hdr()) return display.packedHDR ? SurfaceFormat::PQ10 : SurfaceFormat::ScRGB16;
        if (display.linearSDR) return SurfaceFormat::LinearSDR16;
        return highPrecisionSDR ? SurfaceFormat::SDR10 : SurfaceFormat::SDR8;
    }
};
inline Presentation select_presentation(DisplayDescription physical, bool allowHDR, bool highPrecisionSDR, bool preview = false, bool preferPackedHDR = false) {
    if (preview) return {preview_display(), false};
    auto target = presentation_display(physical, allowHDR);
    target.linearSDR = target.mode == Mode::WCG && highPrecisionSDR;
    target.packedHDR = target.hdr() && preferPackedHDR;
    return {target, !target.hdr() && highPrecisionSDR};
}
inline bool same_info(const DisplayInfo& a, const DisplayInfo& b) {
    return a.whiteNits == b.whiteNits && a.peakNits == b.peakNits && a.headroom == b.headroom && a.hdr == b.hdr && a.preview == b.preview && a.encoding == b.encoding && a.padding[1] == b.padding[1];
}
// Only the destination white/peak affect the baked transform. All SDR targets
// share the same nominal mapping; preview and presentation flags are not keys.
inline DisplayInfo lut_target(DisplayInfo info) {
    return info.hdr ? DisplayInfo{info.whiteNits, info.peakNits, info.headroom, 1, 0, SurfaceEncoding::SRGB, {0, 0}}
                    : DisplayInfo{250, 250, 1, 0, 0, SurfaceEncoding::SRGB, {0, 0}};
}
inline bool same_lut_target(const DisplayInfo& a, const DisplayInfo& b) {
    return a.hdr == b.hdr && a.whiteNits == b.whiteNits && a.peakNits == b.peakNits;
}
inline const wchar_t* mode_name(Mode m) {
    switch (m) {
    case Mode::SDR: return L"SDR";
    case Mode::WCG: return L"Advanced Color SDR/WCG";
    case Mode::HDR: return L"HDR";
    default: return L"non-HDR (SDR/WCG distinction unavailable)";
    }
}
}
