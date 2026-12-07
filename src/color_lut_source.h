#pragma once
#include "native_shader.h"
namespace swcolor {
// Both Windows backends compile the same compute source and use the same
// normalized Rec.2020 LUT representation.
inline std::string lut_baker_source() {
    return std::string(swnative::header) + swnative::colorLibrary + "\n#define SW_LUT_SIZE " + std::to_string(lutSize) + "\n" + pqLibrary + gt7Common + gt7Library + R"(
RWTexture3D<float4> swLutOut : register(u0);
[numthreads(4,4,4)]
void main(uint3 id : SV_DispatchThreadID) {
    if (any(id >= SW_LUT_SIZE)) return;
    float white=swLutWhite(), peak=swLutPeak();
    float3 q=float3(id)/(SW_LUT_SIZE-1);
    float3 c=float3(swLutUnshape(q.r,white),swLutUnshape(q.g,white),swLutUnshape(q.b,white));
    swLutOut[id]=float4(swGT7PreMapDomain(c,white,peak,iDisplay._lutDomain != 0u)/peak,1.0);
}
)";
}
}
