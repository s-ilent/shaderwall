#pragma once
// GT7 curve and ICtCp blend adapted from Polyphony Digital's SIGGRAPH 2025
// reference implementation (MIT). See GT7-LICENSE.txt.
// Shared shader source: compile_shader.py extracts this literal for GLSL.
namespace swcolor {
inline constexpr char gt7Library[] = R"SWGT7(
float swGT7PQ(float nits) {
    float v = pow(clamp(nits / 10000.0, 0.0, 1.0), 0.1593017578125);
    return pow((0.8359375 + 18.8515625*v) / (1.0 + 18.6875*v), 78.84375);
}
float swGT7InversePQ(float p) {
    float v = pow(clamp(p, 0.0, 1.0), 1.0/78.84375);
    return 10000.0 * pow(max(v-0.8359375, 0.0) / (18.8515625-18.6875*v), 1.0/0.1593017578125);
}
float3 swGT7To2020(float3 c) {
    return float3(dot(c,float3(0.62740390,0.32928304,0.04331306)),
                  dot(c,float3(0.06909729,0.91954040,0.01136231)),
                  dot(c,float3(0.01639144,0.08801331,0.89559525)));
}
float3 swGT7To709(float3 c) {
    return float3(dot(c,float3(1.66049100,-0.58764114,-0.07284986)),
                  dot(c,float3(-0.12455047,1.13289990,-0.00834942)),
                  dot(c,float3(-0.01815076,-0.10057890,1.11872966)));
}
float3 swGT7ToICtCp(float3 c) {
    float l=swGT7PQ(dot(c,float3(1688,2146,262))/4096.0);
    float m=swGT7PQ(dot(c,float3(683,2951,462))/4096.0);
    float s=swGT7PQ(dot(c,float3(99,309,3688))/4096.0);
    float3 v=float3(l,m,s);
    return float3((l+m)*0.5,dot(v,float3(6610,-13613,7003))/4096.0,
                  dot(v,float3(17933,-17390,-543))/4096.0);
}
float3 swGT7FromICtCp(float3 c) {
    float3 v=float3(swGT7InversePQ(dot(c,float3(1,0.00860904,0.11102963))),
                    swGT7InversePQ(dot(c,float3(1,-0.00860904,-0.11102963))),
                    swGT7InversePQ(dot(c,float3(1,0.56003134,-0.32062717))));
    return float3(dot(v,float3(3.43660669,-2.50645212,0.06984543)),
                  dot(v,float3(-0.79132956,1.98360045,-0.19227089)),
                  dot(v,float3(-0.02594990,-0.09891371,1.12486361)));
}
// GT7 operates in units of 100 nits; this is the equivalent curve in nits.
float swGT7Curve(float x, float peak, float white) {
    float knee = 0.444 * peak;
    // Limit the toe to the linear section for unusually low target peaks.
    float mid = min(53.8, min(knee,white));
    if (x < knee) {
        float w = smoothstep(0.0,mid,x);
        return (1.0-w)*mid*pow(x/mid,1.28)+w*x;
    }
    float k = (1.0-0.444)/(1.0-0.25);
    return knee + peak*k*(1.0-exp(-(x-knee)/(peak*k)));
}
// Compress toward the neutral axis at fixed luminance instead of clipping
// channels independently. The caller chooses the presentation container.
float3 swGT7Gamut(float3 c, float peak, float3 weights) {
    float y=clamp(dot(c,weights),0.0,peak);
    float lo=min(c.r,min(c.g,c.b));
    float hi=max(c.r,max(c.g,c.b));
    float t=1.0;
    if (lo<0.0) t=min(t,y/max(y-lo,0.000001));
    if (hi>peak) t=min(t,(peak-y)/max(hi-y,0.000001));
    return float3(y,y,y)+(c-float3(y,y,y))*t;
}
float3 swGT7Map(float3 rgb, float white, float peak) {
    // The current authoring gamut is Rec.709. Clamp negative authored RGB;
    // signed scRGB is a presentation encoding, not the source contract.
    rgb=clamp(rgb,0.0,10000.0/white);
    float3 c=swGT7To2020(rgb)*white;
    float3 skew=float3(swGT7Curve(c.r,peak,white),swGT7Curve(c.g,peak,white),swGT7Curve(c.b,peak,white));
    // The neutral-axis fast path is exact, avoids PQ roundoff in gray ramps.
    if (max(rgb.r,max(rgb.g,rgb.b))==min(rgb.r,min(rgb.g,rgb.b)))
        return float3(min(skew.r,peak),min(skew.r,peak),min(skew.r,peak));
    float3 u=swGT7ToICtCp(c);
    float3 v=swGT7ToICtCp(skew);
    float fade=1.0-smoothstep(0.98,1.16,u.x/swGT7PQ(peak));
    float3 corrected=swGT7FromICtCp(float3(v.x,u.y*fade,u.z*fade));
    return swGT7Gamut(skew*0.4+corrected*0.6,peak,float3(0.2627,0.6780,0.0593));
}
// Returns linear Rec.709 relative to the destination white. HDR scRGB can
// represent Rec.2020 container colours with signed Rec.709 coordinates.
float3 swMapHDR(float3 c) {
    // Use GT7's nominal 250-nit SDR target, independent of OS/preview nits.
    // For HDR, use actual effective reference white and peak.
    float white=iDisplay.hdr!=0u ? iDisplay.whiteNits : 250.0;
    float peak=iDisplay.hdr!=0u ? iDisplay.peakNits : 250.0;
    float3 mapped=swGT7To709(swGT7Map(c,white,peak));
    if (iDisplay.hdr==0u) mapped=swGT7Gamut(mapped,peak,float3(0.2126,0.7152,0.0722));
    return mapped/white;
}
float3 swPresentHDR(float3 c) {
    float3 mapped=swMapHDR(c);
    return iDisplay.hdr!=0u ? mapped*(iDisplay.whiteNits/80.0) : swLinearToSRGB(clamp(mapped,0.0,1.0));
}
)SWGT7";
}
