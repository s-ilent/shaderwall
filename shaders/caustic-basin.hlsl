// ShaderWall port of the spectral-caustics WebGL demo.
// Optical model: SDF basin interference.
// Shadertoy-style mainImage contract. No textures: the 256x1 CIE spectral LUT
// is reproduced analytically from the same Zucconi6 upsampling the demo bakes.
// Ripple emitters and page-scroll modulation are omitted; the demo has none idle.

#define ITERATIONS 5
#define HALF_PI 1.5707963
#define MAX_SPECTRAL_SAMPLES 12

#define U_SCALE 4.80
#define U_EXPOSURE 0.72
#define U_DISPERSION 0.0110
#define U_SAMPLES 9.0
#define U_INV_SAMPLES 0.111111111

// Interleaved gradient noise for the spectral sample dither.
float ign(float2 p) {
    float3 magic = float3(0.06711056, 0.00583715, 52.9829189);
    return frac(magic.z * frac(dot(p, magic.xy)));
}

// Trig-free 2D hash used by the Voronoi lenses.
float2 hash22(float2 p) {
    float3 p3 = frac(float3(p.xyx) * float3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.xx + p3.yz) * p3.zy);
}

// Large-scale fluid warp and its analytical slope.
float2 fluidWarp(float2 uv, float t) {
    return float2(
        sin(uv.y * 1.45 + t * 0.22) + cos(uv.y * 0.83 - t * 0.15) * 0.5,
        cos(uv.x * 1.55 - t * 0.19) + sin(uv.x * 0.91 + t * 0.17) * 0.5) * 0.14;
}

float2 fluidSlope(float2 uv, float t) {
    return float2(
        cos(uv.y * 1.45 + t * 0.22) * 1.45 - sin(uv.y * 0.83 - t * 0.15) * 0.415,
       -sin(uv.x * 1.55 - t * 0.19) * 1.55 + cos(uv.x * 0.91 + t * 0.17) * 0.455) * 0.14;
}

// Model: analytical SDF basin interference.
float evalCaustic(float2 uv, float t) {
    float2 p = uv * (U_SCALE * 0.82);

    float2 c0 = float2(cos(t * 0.19), sin(t * 0.15)) * 5.8;
    float2 c1 = float2(sin(t * 0.14 + 1.3), cos(t * 0.21 + 0.7)) * 6.4;
    float2 c2 = float2(cos(t * 0.23 - 2.1), sin(t * 0.17 + 2.8)) * 6.1;
    float2 c3 = float2(sin(t * 0.16 + 3.9), cos(t * 0.18 - 1.9)) * 7.0;
    float2 c4 = float2(cos(t * 0.12 + 5.1), sin(t * 0.22 + 1.4)) * 5.5;

    float2 v0 = p - c0; float d0 = length(v0);
    float2 v1 = p - c1; float d1 = length(v1);
    float2 v2 = p - c2; float d2 = length(v2);
    float2 v3 = p - c3; float d3 = length(v3);
    float2 v4 = p - c4; float d4 = length(v4);

    const float4 freq4 = float4(2.9, 2.5, 3.3, 2.2);
    float4 ph4 = float4(d0, d1, d2, d3) * freq4 - t * float4(2.1, 1.8, 2.4, 1.6);
    float ph_last = d4 * 3.7 - t * 2.6;

    float4 att4 = 1.0 / (1.0 + 0.05 * float4(d0, d1, d2, d3));
    float att_last = 1.0 / (1.0 + 0.05 * d4);

    float4 s4 = sin(ph4) * att4;
    float s_last = sin(ph_last) * att_last;
    float w = s4.x + s4.y + s4.z + s4.w + s_last;

    float4 g4 = cos(ph4) * att4 * freq4;
    float g_last = cos(ph_last) * att_last * 3.7;

    float2 gradW = (v0 / max(d0, 1e-4)) * g4.x
                 + (v1 / max(d1, 1e-4)) * g4.y
                 + (v2 / max(d2, 1e-4)) * g4.z
                 + (v3 / max(d3, 1e-4)) * g4.w
                 + (v4 / max(d4, 1e-4)) * g_last;

    float de = abs(w) * rsqrt(dot(gradW, gradW) + 0.55);
    return max(0.0, exp(-115.0 * de * de) - 0.022) * 0.98;
}

// Zucconi6 spectral upsampling, evaluated where the demo would sample its LUT.
// LUT entry index i maps to wavelength 415 + (i/255)*250 nm.
float bump3y(float x, float yoffset) {
    float y = 1.0 - x * x;
    return saturate(y - yoffset);
}

float3 spectralRGB(float w) {
    float x = saturate((w - 400.0) / 300.0);
    float r = bump3y(3.54585104 * (x - 0.69549072), 0.02312639) +
              bump3y(3.90307140 * (x - 0.11748627), 0.84897130);
    float g = bump3y(2.93225262 * (x - 0.49228336), 0.15225084) +
              bump3y(3.21182957 * (x - 0.86755042), 0.88445281);
    float b = bump3y(2.41593945 * (x - 0.27699880), 0.52607955) +
              bump3y(3.96587128 * (x - 0.66077860), 0.73949448);
    return saturate(float3(r, g, b));
}

float3 acesFilmic(float3 x) {
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

// Exact IEC 61966-2-1 linear to sRGB transfer.
float3 linearToSRGB(float3 x) {
    float3 low = 12.92 * x;
    float3 high = 1.055 * pow(max(x, 0.0031308), 0.4166667) - 0.055;
    return lerp(low, high, step(0.0031308, x));
}

void mainImage(out float4 fragColor, float2 fragCoord) {
    float2 res = iResolution.xy;
    float2 v_uv = fragCoord / res;

    float lightFalloff = smoothstep(1.34, 0.22, length((v_uv - float2(0.46, 0.54)) * float2(1.0, 0.9)));

    float2 scaleRes = res / max(1.0, min(res.x, res.y));
    float2 uv = (v_uv - 0.5) * scaleRes;

    float t = iTime;
    float2 warp = fluidWarp(uv, t);
    float2 slope = fluidSlope(uv, t);
    float2 warpedUV = uv + warp;

    float grazingBoost = 1.0 + (1.0 - lightFalloff) * 0.4;
    float2 dispVec = (uv * 0.95 + warp * 0.45 + slope * 0.85 + float2(0.14, -0.08)) * grazingBoost;

    float3 col;

    if (U_DISPERSION < 0.0005) {
        col = evalCaustic(warpedUV, t).xxx;
    } else {
        float dither = ign(fragCoord);
        float3 colorAcc = float3(0.0, 0.0, 0.0);
        float3 weightAcc = float3(0.0, 0.0, 0.0);

        for (int i = 0; i < MAX_SPECTRAL_SAMPLES; ++i) {
            if (float(i) >= U_SAMPLES) break;

            float sampleNorm = (float(i) + dither) * U_INV_SAMPLES;
            float3 rgb = spectralRGB(415.0 + sampleNorm * 250.0);
            float3 linearRGB = rgb * rgb;

            float offset = (sampleNorm - 0.5) * 2.0;
            float2 sampleUV = warpedUV + dispVec * (offset * U_DISPERSION);

            float caustic = evalCaustic(sampleUV, t + offset * 0.015);

            colorAcc += linearRGB * caustic;
            weightAcc += linearRGB;
        }

        col = colorAcc / max(weightAcc, 1e-4);
    }

    col *= lightFalloff;
    col = pow(max(col, 1e-5), 1.38) * 2.4;
    col = max(col - 0.008, 0.0);

    col *= U_EXPOSURE;
    col = acesFilmic(col);
    col = linearToSRGB(col);

    fragColor = float4(col, 1.0);
}
