// ShaderWall port of the spectral-caustics WebGL demo.
// Optical model: Jacobian catastrophes.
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

// Model: Snell's law Hessian inverse-Jacobian catastrophes.
float evalCaustic(float2 uv, float t) {
    float2 p = uv * (U_SCALE * 0.50);

    const float2 d0 = float2(1.05, 0.28);
    const float2 d1 = float2(-0.88, 1.22);
    const float2 d2 = float2(0.72, -1.74);
    const float2 d3 = float2(-2.12, -1.14);
    const float2 d4 = float2(1.98, 1.58);
    const float4 spd4 = float4(0.85, 1.08, 1.34, 1.62);

    float4 ph4 = float4(dot(d0, p), dot(d1, p), dot(d2, p), dot(d3, p)) - t * spd4;
    float ph_last = dot(d4, p) - t * 1.95;

    float4 s4 = sin(ph4) * float4(0.27, 0.19, 0.13, 0.08);
    float s_last = sin(ph_last) * 0.055;

    float2 grad = -d0 * s4.x - d1 * s4.y - d2 * s4.z - d3 * s4.w - d4 * s_last;
    float2 ps = p - grad * 0.46;

    float4 ch4 = float4(dot(d0, ps), dot(d1, ps), dot(d2, ps), dot(d3, ps)) - t * spd4;
    float ch_last = dot(d4, ps) - t * 1.95;

    float4 cv4 = float4(0.27, 0.19, 0.13, 0.08) * cos(ch4);
    float cv_last = 0.055 * cos(ch_last);

    float hxx = -(d0.x * d0.x * cv4.x + d1.x * d1.x * cv4.y + d2.x * d2.x * cv4.z + d3.x * d3.x * cv4.w + d4.x * d4.x * cv_last);
    float hyy = -(d0.y * d0.y * cv4.x + d1.y * d1.y * cv4.y + d2.y * d2.y * cv4.z + d3.y * d3.y * cv4.w + d4.y * d4.y * cv_last);
    float hxy = -(d0.x * d0.y * cv4.x + d1.x * d1.y * cv4.y + d2.x * d2.y * cv4.z + d3.x * d3.y * cv4.w + d4.x * d4.y * cv_last);

    const float depth = 1.08;
    float a11 = 1.0 + depth * hxx;
    float a22 = 1.0 + depth * hyy;
    float a12 = depth * hxy;

    float det = a11 * a22 - a12 * a12;
    float inv = saturate((0.095 / (abs(det) + 0.095) - 0.14) * 1.16279);
    return (inv * inv * inv) * 0.96;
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
