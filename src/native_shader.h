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
    uint preview; uint _pad0; uint _pad1; uint _pad2;
};
cbuffer SWDisplay : register(b7) { DisplayInfo iDisplay; };
)";
static constexpr char colorLibrary[] = R"(
float3 swSRGBToLinear(float3 c) {
    c = saturate(c);
    return lerp(c / 12.92, pow((c + 0.055) / 1.055, 2.4), step(0.04045, c));
}
float3 swLinearToSRGB(float3 c) {
    c = max(c, 0);
    return lerp(12.92*c, 1.055*pow(c, 1.0/2.4)-0.055, step(0.0031308,c));
}
)";
// Windows D3D11 presentation: SDR UNORM or absolute scRGB on HDR surfaces.
static constexpr char footer[] = R"(
float4 main(float4 p: SV_Position): SV_Target {
    float4 c=float4(0,0,0,1);
    mainImage(c,float2(p.x,iResolution.y-p.y));
    return float4(iDisplay.hdr != 0u ? swSRGBToLinear(c.rgb) * (iDisplay.whiteNits / 80.0) : saturate(c.rgb),1);
})";
static constexpr char hdrFooter[] = R"(
float4 main(float4 p: SV_Position): SV_Target {
    float4 c=float4(0,0,0,1);
    mainImage(c,float2(p.x,iResolution.y-p.y));
    return float4(swPresentHDR(c.rgb),1);
})";
inline std::string wrap(const std::string& source) {
    const auto authored = swcolor::authored_color(source);
    return std::string(header) + colorLibrary + (authored == swcolor::AuthoredColor::HDR_linear ? swcolor::gt7Library : "") + "\n#line 1\n" + source + "\n" + (authored == swcolor::AuthoredColor::HDR_linear ? hdrFooter : footer);
}
}
