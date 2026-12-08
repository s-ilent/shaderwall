#pragma once
#include <string>
#include "authored_color.h"
#include "gt7_shader.h"
namespace swnative {
static constexpr char vertexSource[] = R"(
float4 main(uint id: SV_VertexID): SV_Position {
    float2 p=float2((id<<1)&2,id&2);
    return float4(p*float2(2,-2)+float2(-1,1),0,1);
})";
static constexpr char header[] = R"(
cbuffer ShaderWall : register(b0) {
    float3 iResolution; float iTime;
    float iTimeDelta; uint iFrame; float2 _padding;
};
struct DisplayInfo {
    float whiteNits; float peakNits; float headroom; uint hdr;
    uint preview; uint _encoding; uint _lutDomain; uint _wallpaperExposureBits;
};
cbuffer SWDisplay : register(b7) { DisplayInfo iDisplay; };
)";
static constexpr char colorLibrary[] = R"(
float swExposureGain() { return 1.0 + asfloat(iDisplay._wallpaperExposureBits); }
float3 swSRGBToLinear(float3 c) {
    c = saturate(c);
    return lerp(c / 12.92, pow((c + 0.055) / 1.055, 2.4), step(0.04045, c));
}
float3 swLinearToSRGB(float3 c) {
    c = max(c, 0);
    return lerp(12.92*c, 1.055*pow(c, 1.0/2.4)-0.055, step(0.0031308,c));
}
)";
// Linear SDR presentation. The native wrapper and the graph Image pass both call this, so the two
// paths cannot drift apart the way they did when the graph reimplemented it without the PQ branch.
// swPresentPQ comes from pqLibrary, which is emitted before this snippet.
static constexpr char linearPresentLibrary[] = R"(
float3 swPresentLinearSDR(float3 rgb) {
    float3 exposed = saturate(saturate(rgb) * swExposureGain());
    float3 encoded;
    if (iDisplay._encoding == 3u) encoded = swPresentPQ(exposed);
    else if (iDisplay._encoding == 2u) encoded = exposed * (iDisplay.whiteNits / 80.0);
    else if (iDisplay._encoding == 1u) encoded = exposed;
    else encoded = swLinearToSRGB(exposed);
    return encoded;
}
)";
// The lookup stores the pre-gamut Rec.2020 transform, normalized by peak.
inline std::string lut_library(swcolor::Gamut gamut = swcolor::Gamut::Rec709) {
    return "\n#define SW_LUT_SIZE " + std::to_string(swcolor::lutSize) + "\n" + swcolor::gt7Common +
        (gamut == swcolor::Gamut::Rec709 ? "\n#define SW_LUT_TEXTURE t10\n#define SW_LUT_SAMPLER s10\n" : "\n#define SW_LUT_TEXTURE t11\n#define SW_LUT_SAMPLER s11\n") +
        (gamut == swcolor::Gamut::DisplayP3 ? "\n#define SW_LUT_INPUT(c,w) swP3LutInput(c,10000.0/w)\n" : "\n#define SW_LUT_INPUT(c,w) c\n") + R"(
Texture3D<float4> swColorLut : register(SW_LUT_TEXTURE);
SamplerState swColorLutSampler : register(SW_LUT_SAMPLER);
float3 swPresentHDR(float3 c) {
    float white=swLutWhite(), peak=swLutPeak();
    c=SW_LUT_INPUT(c,white);
    float3 q=float3(swLutShapeQuartic(c.r,white),swLutShapeQuartic(c.g,white),swLutShapeQuartic(c.b,white));
    q=(q*(SW_LUT_SIZE-1)+0.5)/SW_LUT_SIZE;
    return swGT7Encode(swGT7Finish(swColorLut.SampleLevel(swColorLutSampler,q,0).rgb*peak,white,peak));
}
#undef SW_LUT_TEXTURE
#undef SW_LUT_SAMPLER
#undef SW_LUT_INPUT
)";
}
// Windows D3D11 presentation: encoded SDR, relative linear SDR or absolute scRGB HDR.
static constexpr char footer[] = R"(
float4 main(float4 p: SV_Position): SV_Target {
    float4 c=float4(0,0,0,1);
    mainImage(c,float2(p.x,iResolution.y-p.y));
    [branch] if (iDisplay._encoding == 0u && iDisplay._wallpaperExposureBits == 0u) return float4(saturate(c.rgb),1);
    float3 exposed = saturate(swSRGBToLinear(c.rgb) * swExposureGain());
    [branch] if (iDisplay._encoding == 3u) return float4(swPresentPQ(exposed),1);
    return float4(iDisplay._encoding == 2u ? exposed * (iDisplay.whiteNits / 80.0) : (iDisplay._encoding == 1u ? exposed : swLinearToSRGB(exposed)),1);
})";
static constexpr char linearFooter[] = R"(
float4 main(float4 p: SV_Position): SV_Target {
    float4 c=float4(0,0,0,1);
    mainImage(c,float2(p.x,iResolution.y-p.y));
    return float4(swPresentLinearSDR(c.rgb),1);
})";
static constexpr char hdrFooter[] = R"(
float4 main(float4 p: SV_Position): SV_Target {
    float4 c=float4(0,0,0,1);
    mainImage(c,float2(p.x,iResolution.y-p.y));
    return float4(swPresentHDR(c.rgb * swExposureGain()),1);
})";
// Everything the host adds around an authored shader, plus the preview surface,
// in one string. The settings editor fingerprints thumbnails against this, so a
// change to shared shader code retires exactly the pictures it affected.
inline std::string thumbnail_policy() {
    // `params` and `lines` name the emissions whose layout is not visible in the
    // strings above: the parameter cbuffer slots and the #line placement. Bump the
    // token when either changes so thumbnails are re-rendered.
    return std::string(header) + colorLibrary + swcolor::pqLibrary + linearPresentLibrary + lut_library(swcolor::Gamut::Rec709) +
        footer + linearFooter + hdrFooter +
        "\nsurface=320x180 rgba8 exposure=0 default-parameters\nparams=b3-b4-v1 lines=v1\n";
}
inline std::string wrap(const std::string& source, const swcolor::AuthoredMetadata& metadata) {
    const auto& authored = metadata.description;
    const bool hdr = authored.color == swcolor::AuthoredColor::HDR_linear;
    const auto* output = hdr ? hdrFooter : (authored.color == swcolor::AuthoredColor::SDR_linear ? linearFooter : footer);
    // Host-owned animation timing is appended only for a shader that asked for
    // it, so no other shader's constants, cadence or look can change.
    const std::string animation = swanim::declares_time(metadata.animation) ? swanim::timeDeclaration : std::string();
    return std::string(header) + colorLibrary + swcolor::pqLibrary + linearPresentLibrary + (hdr ? lut_library(authored.gamut) : "") + animation + swparam::hlsl(metadata.schema) + "\n#line 1\n" + source + "\n" + output;
}
inline std::string wrap(const std::string& source) { return wrap(source, swcolor::authored_metadata(source)); }
}
