#include "display_color.h"
#include "lut_cache_key.h"
#include "immutable_cache.h"
#include <cassert>
#include <limits>
#include <iostream>
using namespace swcolor;
int main() {
    assert(std::abs(windows_white_nits(1000) - 80.f) < .001f);
    assert(std::abs(windows_white_nits(2500) - 200.f) < .001f);
    Report r{Mode::HDR, 200, 1000, .0005f, 250, rec709, 10};
    auto d = describe(r);
    assert(d.validFields == 127 && d.hdr());
    auto i = shader_info(d);
    assert(i.whiteNits == 200 && i.peakNits == 1000 && i.headroom == 5 && i.hdr == 1 && !i.preview);
    auto forcedSDR = shader_info(presentation_display(d, false));
    assert(forcedSDR.whiteNits == 200 && forcedSDR.peakNits == 200 && forcedSDR.headroom == 1 && !forcedSDR.hdr && !forcedSDR.preview);
    assert(!same_info(i, forcedSDR) && same_info(i, shader_info(presentation_display(d, true))));
    for (auto mode : {Mode::UnknownSDR, Mode::SDR, Mode::WCG, Mode::HDR})
        for (bool allowHDR : {false, true})
            for (bool precision : {false, true}) {
                const auto physical = describe({mode, 200, 1000});
                const auto target = select_presentation(physical, allowHDR, precision);
                const bool wantHDR = mode == Mode::HDR && allowHDR;
                assert(target.display.hdr() == wantHDR);
                assert(target.highPrecisionSDR == (!wantHDR && precision));
                const auto expectedFormat = wantHDR ? SurfaceFormat::ScRGB16 : !precision ? SurfaceFormat::SDR8
                    : mode == Mode::WCG                                                   ? SurfaceFormat::LinearSDR16
                                                                                          : SurfaceFormat::SDR10;
                assert(target.format() == expectedFormat);
                assert(hdr_surface(target.format()) == wantHDR);
                assert(surface_encoding(target.format()) == shader_info(target.display).encoding);
                assert(target.display.linearSDR == (mode == Mode::WCG && precision));
                const auto targetInfo = shader_info(target.display);
                assert(targetInfo.encoding == (wantHDR ? SurfaceEncoding::AbsoluteScRGB : target.display.linearSDR ? SurfaceEncoding::RelativeLinear
                                                                                                                   : SurfaceEncoding::SRGB));
                if (target.display.linearSDR) assert(!targetInfo.hdr && targetInfo.headroom == 1.f);
                assert(!target.display.preview);
                const auto preview = select_presentation(physical, allowHDR, precision, true);
                assert(preview.display.preview && !preview.display.hdr() && !preview.highPrecisionSDR);
                assert(shader_info(preview.display).headroom == 1);
            }
    for (auto mode : {Mode::UnknownSDR, Mode::SDR, Mode::WCG, Mode::HDR})
        for (bool allow : {false, true})
            for (bool precision : {false, true})
                for (bool preferPQ : {false, true})
                    for (bool preview : {false, true}) {
                        const auto physical = describe({mode, 200, 1000});
                        const auto target = select_presentation(physical, allow, precision, preview, preferPQ);
                        const auto info = shader_info(target.display);
                        const auto ordinary = shader_info(select_presentation(physical, allow, precision, preview).display);
                        const bool expected = mode == Mode::HDR && allow && preferPQ && !preview;
                        assert(target.display.packedHDR == expected);
                        assert((target.format() == SurfaceFormat::PQ10) == expected);
                        assert((info.encoding == SurfaceEncoding::PQ2020) == expected);
                        assert(info.whiteNits == ordinary.whiteNits && info.peakNits == ordinary.peakNits && info.headroom == ordinary.headroom);
                        assert(same_lut_target(lut_target(info), lut_target(ordinary)));
                        assert(same_info(info, ordinary) == !expected);
                    }
    Report edr;
    edr.mode = Mode::HDR;
    edr.relativeHeadroom = 4;
    auto ed = describe(edr);
    auto ei = shader_info(ed);
    assert((ed.validFields & HeadroomKnown) && !(ed.validFields & (WhiteKnown | PeakKnown)) && ed.peakNits == 0);
    assert(ei.headroom == 4 && ei.whiteNits == 80 && ei.peakNits == 320);
    edr.relativeHeadroom = std::numeric_limits<float>::quiet_NaN();
    assert(shader_info(describe(edr)).headroom == 1);
    assert(d.fullFrameNits == 250 && d.minNits == .0005f && d.bitDepth == 10);
    for (auto mode : {Mode::SDR, Mode::WCG, Mode::UnknownSDR}) {
        r.mode = mode;
        d = describe(r);
        i = shader_info(d);
        assert(!i.hdr && i.whiteNits == 80 && i.peakNits == 80 && i.headroom == 1);
        assert(!(d.validFields & WhiteKnown));
        assert(bool(d.validFields & ModeKnown) == (mode != Mode::UnknownSDR));
        assert(d.peakNits == 1000); // keep capability metadata separate from target range
    }
    r.mode = Mode::HDR;
    r.whiteNits = 0;
    r.peakNits = std::numeric_limits<float>::infinity();
    r.minNits = 0;
    r.fullFrameNits = 200;
    r.primaries = {};
    r.bitDepth = 0;
    d = describe(r);
    i = shader_info(d);
    assert(d.validFields == ModeKnown && i.whiteNits == 80 && i.peakNits == 80 && i.headroom == 1 && i.hdr == 1);
    assert(d.primaries.red.x == rec709.red.x);
    r.whiteNits = std::numeric_limits<float>::denorm_min();
    r.peakNits = 1000;
    d = describe(r);
    i = shader_info(d);
    assert(!(d.validFields & WhiteKnown) && i.whiteNits == 80 && std::isfinite(i.headroom));
    r.whiteNits = 200;
    r.peakNits = 100;
    r.minNits = 101;
    r.fullFrameNits = 200;
    r.bitDepth = 10;
    d = describe(r);
    i = shader_info(d);
    assert(d.peakNits == 100 && i.peakNits == 200 && i.headroom == 1);
    assert(!(d.validFields & (BlackKnown | FullFrameKnown)));
    auto p = rec709;
    p.red = p.green;
    assert(!valid_primaries(p));
    p = rec709;
    p.white = {.8f, .1f};
    assert(!valid_primaries(p));
    p = rec709;
    p.blue.y = std::numeric_limits<float>::quiet_NaN();
    assert(!valid_primaries(p));
    assert(valid_primaries({{.708f, .292f}, {.170f, .797f}, {.131f, .046f}, {.3127f, .3290f}}));
    d = preview_display();
    i = shader_info(d);
    assert(i.preview == 1 && !i.hdr && i.whiteNits == 80 && i.peakNits == 80 && i.headroom == 1);
    assert(i.encoding == SurfaceEncoding::SRGB && i.padding[0] == 0 && i.padding[1] == 0);
    assert(surface_attempt(SurfaceFormat::PQ10, SurfaceFormat::ScRGB16, SurfaceFormat::PQ10) == SurfaceFormat::ScRGB16);
    assert(surface_attempt(SurfaceFormat::PQ10, SurfaceFormat::PQ10, SurfaceFormat::PQ10) == SurfaceFormat::PQ10);
    assert(surface_attempt(SurfaceFormat::ScRGB16, SurfaceFormat::ScRGB16, SurfaceFormat::PQ10) == SurfaceFormat::PQ10);
    assert(surface_attempt(SurfaceFormat::PQ10, SurfaceFormat::ScRGB16, SurfaceFormat::SDR10) == SurfaceFormat::SDR10);
    auto wide = shader_info(select_presentation(describe({Mode::WCG}), true, true).display);
    assert(wide.encoding == SurfaceEncoding::RelativeLinear && !wide.hdr && wide.headroom == 1.f);
    assert(!same_info(wide, shader_info(select_presentation(describe({Mode::WCG}), true, false).display)));
    assert(same_lut_target(lut_target(wide), lut_target(i)));
    auto previewKey = lut_target(i);
    assert(same_lut_target(previewKey, lut_target(forcedSDR)));
    auto hdrKey = lut_target(shader_info(describe({Mode::HDR, 200, 1000})));
    assert(!same_lut_target(previewKey, hdrKey));
    assert(!same_lut_target(hdrKey, lut_target(shader_info(describe({Mode::HDR, 100, 1000})))));
    assert(!same_lut_target(hdrKey, lut_target(shader_info(describe({Mode::HDR, 200, 800})))));
    auto other = hdrKey;
    other.preview = 1;
    assert(same_lut_target(hdrKey, lut_target(other)));
    // Same mapping key regardless of presentation transport or preview.
    const auto key = lut_bake_target(hdrKey, 8);
    other.encoding = SurfaceEncoding::PQ2020;
    assert(lut_cache_key(key) == lut_cache_key(lut_bake_target(other, 8)));
    assert(lut_cache_key(key) != lut_cache_key(lut_bake_target(other, 9)));
    other.whiteNits = 100;
    assert(lut_cache_key(key) != lut_cache_key(lut_bake_target(other, 8)));
    other = hdrKey;
    other.peakNits = 800;
    assert(lut_cache_key(key) != lut_cache_key(lut_bake_target(other, 8)));
    assert(lut_cache_key(lut_bake_target(wide, 8)) == lut_cache_key(lut_bake_target(i, 8)));
    assert(!same_lut_bake_target(key, lut_bake_target(hdrKey, 9)));
    // All four LUT encodings have independent immutable cache entries.
    for (unsigned a = 8; a <= 11; ++a)
        for (unsigned b = 8; b <= 11; ++b) {
            const auto ka = lut_bake_target(hdrKey, a), kb = lut_bake_target(hdrKey, b);
            assert(same_lut_bake_target(ka, kb) == (a == b));
            assert((lut_cache_key(ka) == lut_cache_key(kb)) == (a == b));
        }
    swimmutable::Cache<int> cache;
    unsigned loads = 0;
    auto load = [&] { return int(++loads); };
    auto first = cache.get(lut_cache_key(key), load);
    auto second = cache.get(lut_cache_key(key), load);
    auto wideLease = cache.get(lut_cache_key(lut_bake_target(hdrKey, 9)), load);
    assert(first == second && first != wideLease && loads == 2);
    first.reset();
    cache.prune();
    assert(cache.count() == 2);
    second.reset();
    wideLease.reset();
    cache.prune();
    assert(cache.count() == 0 && cache.key_bytes() == 0);
    std::cout << "PASS: display metadata, SDR/WCG/HDR separation, white scaling, invalid metadata, preview and ABI layout\n";
}
