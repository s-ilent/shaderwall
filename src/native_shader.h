#pragma once
#include <string>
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
)";
static constexpr char footer[] = R"(
float4 main(float4 p: SV_Position): SV_Target {
    float4 c=float4(0,0,0,1);
    mainImage(c,float2(p.x,iResolution.y-p.y));
    return float4(saturate(c.rgb),1);
})";
static constexpr char hdrFooter[] = R"(
float4 main(float4 p: SV_Position): SV_Target {
    float4 c=float4(0,0,0,1);
    mainImage(c,float2(p.x,iResolution.y-p.y));
    return float4(c.rgb,1);
})";
inline std::string wrap(const std::string& source, bool hdr = false) { return std::string(header) + "\n#line 1\n" + source + "\n" + (hdr ? hdrFooter : footer); }
}
