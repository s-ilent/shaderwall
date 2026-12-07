// @shaderwall cursor
// @shaderwall param float flow 0.36 0 0.9 "Flow speed"
// @shaderwall param float exposure 0.72 0.2 1.6 "Exposure"
// @shaderwall param float dispersion 0.011 0.0 0.035 "Dispersion"
// @shaderwall param float scale 4.8 2.5 8.0 "Pattern scale"
// @shaderwall param enum film 0 "Film" "Model default" "Oil" "Soap" "Dichroic"
// @shaderwall param enum medium 0 "Colour medium" "Auto" "Ember" "Biolume" "Plasma" "Aurora" "Solar" "Chrome" "Optics"
// @shaderwall param int samples 9 6 12 "Spectral samples"
// @shaderwall param float cursor_strength 0.65 0.0 1.0 "Cursor strength"
// @shaderwall param bool rain false "Ambient rain"
// @shaderwall param bool light_follow false "Cursor lighting"
// @shaderwall preset "Subtle"
// @shaderwall preset "Quartz" exposure 0.80 dispersion 0.004 scale 6.8 flow 0.28
// @shaderwall preset "Prism" exposure 0.88 dispersion 0.025 scale 4.2 flow 0.42
// @shaderwall preset "Abyss" exposure 0.48 dispersion 0.007 scale 6.2 flow 0.22
// Adapted from the project-owned SPECTRA optical demo.
// Spectral approximation: Alan Zucconi (Zucconi6).
#define u_resolution (iResolution.xy)
#define u_scale swParam_scale
#define u_exposure swParam_exposure
#define u_dispersion swParam_dispersion
#define u_samples swParam_samples
#define u_invSamples (1.0/float(u_samples))
#define u_variant 5
#define u_filmMode swParam_film
#define u_medium swParam_medium
float bump3y(float x, float yoffset) { return clamp(1.0-x*x-yoffset,0.0,1.0); }
float3 spectralRGB(float w) {
    float x=clamp((w-400.0)/300.0,0.0,1.0);
    return clamp(float3(
        bump3y(3.54585104*(x-0.69549072),0.02312639)+bump3y(3.90307140*(x-0.11748627),0.84897130),
        bump3y(2.93225262*(x-0.49228336),0.15225084)+bump3y(3.21182957*(x-0.86755042),0.88445281),
        bump3y(2.41593945*(x-0.27699880),0.52607955)+bump3y(3.96587128*(x-0.66077860),0.73949448)),0.0,1.0);
}
#define MAX_SPECTRAL_SAMPLES 12
#define ITERATIONS 5
#define PI 3.14159265
#define HALF_PI 1.5707963

// 1. Interleaved Gradient Noise (IGN)
float ign(float2 p) {
  float3 magic = float3(0.06711056, 0.00583715, 52.9829189);
  return frac(magic.z * frac(dot(p, magic.xy)));
}

// 2. Trig-free hashes & C2-smooth quintic 2D noise
float hash21(float2 p) {
  float3 p3 = frac(float3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return frac((p3.x + p3.y) * p3.z);
}

float2 hash22(float2 p) {
  float3 p3 = frac(float3(p.xyx) * float3(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yzx + 33.33);
  return frac((p3.xx + p3.yz) * p3.zy);
}

float vnoise(float2 p) {
  float2 i = floor(p);
  float2 f = frac(p);
  float2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
  return lerp(
    lerp(hash21(i), hash21(i + float2(1.0, 0.0)), u.x),
    lerp(hash21(i + float2(0.0, 1.0)), hash21(i + float2(1.0, 1.0)), u.x),
    u.y
  );
}

float smin(float a, float b, float k) {
  float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
  return lerp(b, a, h) - k * h * (1.0 - h);
}

// 3. Large-scale fluid warp & analytical surface slope
float2 fluidWarp(float2 uv, float t) {
  return float2(
    sin(uv.y * 1.45 + t * 0.22) + cos(uv.y * 0.83 - t * 0.15) * 0.5,
    cos(uv.x * 1.55 - t * 0.19) + sin(uv.x * 0.91 + t * 0.17) * 0.5
  ) * 0.14;
}

float2 fluidSlope(float2 uv, float t) {
  return float2(
    cos(uv.y * 1.45 + t * 0.22) * 1.45 - sin(uv.y * 0.83 - t * 0.15) * 0.415,
   -sin(uv.x * 1.55 - t * 0.19) * 1.55 + cos(uv.x * 0.91 + t * 0.17) * 0.455
  ) * 0.14;
}

// Model 1: Eigenvalue-normalized Snell's Law Hessian / Inverse-Jacobian
float causticJacobian(float2 uv, float t) {
  float2 p = uv * (u_scale * 0.50);

  const float2 d0 = float2( 1.05,  0.28);
  const float2 d1 = float2(-0.88,  1.22);
  const float2 d2 = float2( 0.72, -1.74);
  const float2 d3 = float2(-2.12, -1.14);
  const float2 d4 = float2( 1.98,  1.58);
  const float4 amp4 = float4(0.27, 0.19, 0.13, 0.08);
  const float4 spd4 = float4(0.82, 1.09, 1.38, 1.72);

  float4 ph4 = float4(dot(d0, p), dot(d1, p), dot(d2, p), dot(d3, p)) - t * spd4;
  float ph_last = dot(d4, p) - t * 2.15;
  float4 s4 = sin(ph4) * amp4;
  float s_last = sin(ph_last) * 0.055;
  float2 grad1 = -d0 * s4.x - d1 * s4.y - d2 * s4.z - d3 * s4.w - d4 * s_last;

  float2 pm = p - grad1 * 0.24;
  float4 phm4 = float4(dot(d0, pm), dot(d1, pm), dot(d2, pm), dot(d3, pm)) - t * spd4;
  float phm_last = dot(d4, pm) - t * 2.15;
  float4 sm4 = sin(phm4) * amp4;
  float sm_last = sin(phm_last) * 0.055;
  float2 grad2 = -d0 * sm4.x - d1 * sm4.y - d2 * sm4.z - d3 * sm4.w - d4 * sm_last;

  float2 ps = p - grad2 * 0.48;

  float4 ch4 = float4(dot(d0, ps), dot(d1, ps), dot(d2, ps), dot(d3, ps)) - t * spd4;
  float ch_last = dot(d4, ps) - t * 2.15;

  float4 cv4 = amp4 * cos(ch4);
  float cv_last = 0.055 * cos(ch_last);

  float hxx = -(d0.x * d0.x * cv4.x + d1.x * d1.x * cv4.y + d2.x * d2.x * cv4.z + d3.x * d3.x * cv4.w + d4.x * d4.x * cv_last);
  float hyy = -(d0.y * d0.y * cv4.x + d1.y * d1.y * cv4.y + d2.y * d2.y * cv4.z + d3.y * d3.y * cv4.w + d4.y * d4.y * cv_last);
  float hxy = -(d0.x * d0.y * cv4.x + d1.x * d1.y * cv4.y + d2.x * d2.y * cv4.z + d3.x * d3.y * cv4.w + d4.x * d4.y * cv_last);

  const float depth = 1.12;
  float a11 = 1.0 + depth * hxx;
  float a22 = 1.0 + depth * hyy;
  float a12 = depth * hxy;

  float det = a11 * a22 - a12 * a12;
  float tr  = a11 + a22;

  float focusMetric = abs(det) * rsqrt(tr * tr + 0.45);
  float inv = clamp((0.068 / (focusMetric + 0.068) - 0.13) * 1.149425, 0.0, 1.0);
  return inv * inv * sqrt(max(inv, 0.0)) * 0.98;
}

// Model 9: Ferrofluid / Liquid Mercury Heightfield
float ferroHeight(float2 uv, float t) {
  float2 p = uv * (u_scale * 0.52);
  float2 w = float2(
    vnoise(p * 0.9 + float2(t * 0.18, -t * 0.14)),
    vnoise(p * 0.9 + float2(-t * 0.15 + 6.1, t * 0.19 + 2.3))
  ) - 0.5;
  float2 q = p + w * 0.92;

  float swell = vnoise(q * 1.25 + t * 0.15) * 0.56;
  float s1 = cos(q.x * 3.05 + sin(q.y * 2.35 - t * 0.62));
  float s2 = cos(q.y * 3.05 - sin(q.x * 2.35 + t * 0.56));
  float spikes = pow(max(0.0, (s1 * s2) * 0.5 + 0.5), 2.35) * 0.58;
  return swell + spikes;
}

// Two-stage curl-advected oil slick thickness field (returns float2(thicknessNm, featheredPatchMask))
float2 oilThicknessField(float2 uv, float t) {
  float2 p = uv * (u_scale * 0.34);

  float2 s1 = float2(
    vnoise(p * 0.75 + float2(t * 0.08, -t * 0.06)),
    vnoise(p * 0.75 + float2(-t * 0.07 + 5.2, t * 0.05 + 1.3))
  ) - 0.5;
  float2 q = p + s1 * 2.25;

  float2 s2 = float2(
    vnoise(q * 1.45 - float2(t * 0.05, t * 0.085)),
    vnoise(q * 1.45 + float2(t * 0.065 + 2.7, -t * 0.045 + 8.1))
  ) - 0.5;
  float2 r = q + s2 * 0.90;

  float f1 = vnoise(r * 1.15);
  float f2 = vnoise(r * 2.65 + float2(3.1, -1.7));
  float val = f1 * 0.62 + f2 * 0.38;

  float mask = smoothstep(0.35, 0.50, val);
  float dNm = max(0.0, (val - 0.35) / 0.65) * 860.0;
  return float2(dNm, mask);
}

// Smooth-merged Cassini Newton-ring meniscus cavity
float newtonThickness(float2 uv, float t, float stressField) {
  float2 p = uv * (u_scale * 0.36);
  float2 c0 = float2(sin(t * 0.14), cos(t * 0.11)) * 0.62;
  float2 c1 = float2(cos(t * 0.12 + 2.0), sin(t * 0.16 + 1.1)) * 0.82;
  float r0 = dot(p - c0, p - c0);
  float r1 = dot(p - c1, p - c1);
  float dome = smin(r0, r1 * 1.15, 0.42);
  return max(0.0, dome) * 210.0 + stressField * 240.0;
}

// Physical Airy thin-film reflectance for wavelength lambda (nm)
float airyReflectance(float lambda, float opdNm, float finesse) {
  float s = sin(PI * opdNm / lambda);
  float s2 = s * s;
  return ((1.0 + finesse) * s2) / (1.0 + finesse * s2);
}

// Sharp Fabry-Perot resonant Newton rings
float newtonResonance(float lambda, float opdNm, float sharpness) {
  float c = cos(PI * opdNm / lambda);
  float fp = 1.0 / (1.0 + sharpness * c * c);
  float floorVal = 1.0 / (1.0 + sharpness);
  return clamp((fp - floorVal) / (1.0 - floorVal), 0.0, 1.0);
}

float evalBaseCaustic(float2 uv,float t) { return causticJacobian(uv,t); }

// Wavelength-selective spectral filter per Medium
float mediumSpectralWeight(float sampleNorm, int medium) {
  if (medium == 1) {
    // Ember: attenuate blue, boost amber/red
    return lerp(0.22, 1.38, smoothstep(0.14, 0.85, sampleNorm));
  } else if (medium == 2) {
    // Biolume: Beer-Lambert water absorption (cyan-cobalt peak, suppress red)
    float peak = exp(-((sampleNorm - 0.32) * 3.4 * (sampleNorm - 0.32) * 3.4));
    return lerp(0.18, 1.45, peak) * lerp(1.0, 0.25, smoothstep(0.62, 0.96, sampleNorm));
  } else if (medium == 3) {
    // Plasma: notch green to separate electric violet/cyan & hot magenta
    float greenNotch = 1.0 - 0.62 * exp(-((sampleNorm - 0.52) * 5.2 * (sampleNorm - 0.52) * 5.2));
    return 1.15 * greenNotch;
  } else if (medium == 4) {
    // Aurora: 557nm oxygen emerald peak + faint violet/crimson wings
    float emerald = exp(-((sampleNorm - 0.48) * 4.2 * (sampleNorm - 0.48) * 4.2));
    return 0.45 + 1.05 * emerald;
  } else if (medium == 5) {
    // Solar: warm chromosphere saffron/gold weighting
    return lerp(0.28, 1.28, smoothstep(0.10, 0.78, sampleNorm));
  } else if (medium == 6) {
    // Chrome: crisp cool-silver spectral tilt
    return lerp(1.16, 0.88, sampleNorm);
  }
  return 1.0;
}

// Nonlinear energy-to-color tone mapping per Medium (preserves dispersion & thin-film chroma)
float3 applyMediumTone(float3 col, int medium) {
  if (medium == 0 || medium == 7) return col;

  float luma = dot(col, float3(0.2126, 0.7152, 0.0722));
  if (luma <= 1e-5) return float3(0.0,0.0,0.0);

  float3 chroma = col / luma;
  float e = clamp(luma, 0.0, 2.4);
  float3 ramp = col;

  if (medium == 1) {
    // Ember / Thermal Blackbody
    float3 cLow  = float3(0.78, 0.05, 0.01);
    float3 cMid  = float3(1.45, 0.40, 0.02);
    float3 cHigh = float3(1.95, 1.38, 0.68);
    ramp = lerp(cLow, cMid, smoothstep(0.04, 0.48, e));
    ramp = lerp(ramp, cHigh, smoothstep(0.45, 1.15, e));
    ramp *= smoothstep(0.0, 0.16, e) * 0.65 + e * 0.72;
  } else if (medium == 2) {
    // Biolume / Deep Ocean Cyan
    float3 cLow  = float3(0.02, 0.12, 0.64);
    float3 cMid  = float3(0.03, 0.84, 0.96);
    float3 cHigh = float3(0.68, 1.38, 1.48);
    ramp = lerp(cLow, cMid, smoothstep(0.03, 0.45, e));
    ramp = lerp(ramp, cHigh, smoothstep(0.48, 1.25, e));
    ramp *= smoothstep(0.0, 0.14, e) * 0.55 + e * 0.78;
  } else if (medium == 3) {
    // Plasma / MHD Neon Violet-Cyan
    float3 cLow  = float3(0.42, 0.04, 0.88);
    float3 cMid  = float3(1.18, 0.16, 0.96);
    float3 cHigh = float3(0.78, 1.24, 1.72);
    ramp = lerp(cLow, cMid, smoothstep(0.04, 0.42, e));
    ramp = lerp(ramp, cHigh, smoothstep(0.46, 1.18, e));
    ramp *= smoothstep(0.0, 0.15, e) * 0.55 + e * 0.76;
  } else if (medium == 4) {
    // Aurora / Boreal Emerald & Violet Fringes
    float3 cLow  = float3(0.44, 0.08, 0.58);
    float3 cMid  = float3(0.06, 1.18, 0.50);
    float3 cHigh = float3(0.56, 1.48, 1.08);
    ramp = lerp(cLow, cMid, smoothstep(0.04, 0.36, e));
    ramp = lerp(ramp, cHigh, smoothstep(0.45, 1.20, e));
    ramp *= smoothstep(0.0, 0.14, e) * 0.55 + e * 0.76;
  } else if (medium == 5) {
    // Solar / Liquid Gold & Amber
    float3 cLow  = float3(0.62, 0.15, 0.02);
    float3 cMid  = float3(1.38, 0.78, 0.10);
    float3 cHigh = float3(1.75, 1.42, 0.84);
    ramp = lerp(cLow, cMid, smoothstep(0.04, 0.46, e));
    ramp = lerp(ramp, cHigh, smoothstep(0.48, 1.22, e));
    ramp *= smoothstep(0.0, 0.14, e) * 0.55 + e * 0.78;
  } else if (medium == 6) {
    // Chrome / Liquid Gunmetal & Mercury
    float3 cLow  = float3(0.12, 0.16, 0.24);
    float3 cMid  = float3(0.86, 0.94, 1.06);
    float3 cHigh = float3(1.58, 1.66, 1.82);
    ramp = lerp(cLow, cMid, smoothstep(0.03, 0.38, e));
    ramp = lerp(ramp, cHigh, smoothstep(0.42, 1.10, e));
    ramp *= smoothstep(0.0, 0.10, e) * 0.45 + e * 0.85;
  }

  return ramp * lerp(float3(1.0,1.0,1.0), chroma, 0.48);
}

// ACES Filmic Tonemapping
float3 acesFilmic(float3 x) {
  const float a = 2.51;
  const float b = 0.03;
  const float c = 2.43;
  const float d = 0.59;
  const float e = 0.14;
  return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

// Exact IEC 61966-2-1 linear -> sRGB transfer
float3 linearToSRGB(float3 x) {
  float3 low = 12.92 * x;
  float3 high = 1.055 * pow(max(x, float3(0.0031308,0.0031308,0.0031308)), float3(0.4166667,0.4166667,0.4166667)) - 0.055;
  return lerp(low, high, step(float3(0.0031308,0.0031308,0.0031308), x));
}

// Ambient rain is reconstructed from time, without history or extra passes.
// One jittered event per .875s slot: adjacent events are .45..1.30s apart.
uint swRainHash(uint v) {
    v ^= v >> 16u; v *= 0x7feb352du;
    v ^= v >> 15u; v *= 0x846ca68bu;
    return v ^ (v >> 16u);
}
float swRainRandom(uint v) { return float(swRainHash(v) >> 8u) * (1.0 / 16777216.0); }
float4 swRainEvent(uint slot) {
    uint key = slot * 4u;
    return float4(.12 + .76 * swRainRandom(key+1u),
                  .12 + .76 * swRainRandom(key+2u),
                  .6 + float(slot) * .875 + .425 * swRainRandom(key+3u),
                  .4 + .45 * swRainRandom(key+4u));
}
// Spectra wave radius, envelope, phase, decay and three contributions.
void swRainWave(float2 diff, float age, float strength,
                inout float2 displacement, inout float2 slope, inout float energy) {
    float dist = length(diff);
    float2 dir = diff / max(dist, 1e-4);
    float radial = dist - age * .36;
    float band = radial * 8.5;
    // Taper the birth and retirement of each wave to avoid a discontinuity.
    float envelope = exp(-band*band - age - dist*1.35) * strength
                   * smoothstep(0.0,.06,age) * (1.0-smoothstep(4.55,4.8,age));
    float wave = cos(radial*35.0) * envelope;
    displacement += dir * wave * .028;
    slope += dir * (-sin(radial*35.0) * envelope) * .55;
    float crest = max(0.0,wave);
    energy += crest*crest*.095;
}
void swAmbientRain(float2 uv, float2 scaleRes, float time,
                   inout float2 displacement, inout float2 slope, inout float energy) {
    [branch] if (swParam_rain == 0u || time < .6) return;
    int slot = int(floor((time-.6)/.875));
    [loop] for (int j=0; j<7; ++j) {
        if (slot < j) break;
        float4 event = swRainEvent(uint(slot-j));
        float age = time-event.z;
        if (age >= 0.0 && age < 4.8)
            swRainWave(uv-(event.xy-.5)*scaleRes,age,event.w,displacement,slope,energy);
    }
}

void mainImage(out float4 fragColor, float2 fragCoord) {
  float2 v_uv = fragCoord / iResolution.xy;
  float2 lightCenter = float2(0.46, 0.54);
  if (iCursorValid != 0u && swParam_light_follow != 0u)
    lightCenter += (iCursor/u_resolution-.5)*.08;
  float2 viewVec = v_uv - lightCenter;
  float lightFalloff = (1.0 - smoothstep(0.22, 1.34, length(viewVec * float2(1.0, 0.9))));


  float2 scaleRes = u_resolution / max(1.0, min(u_resolution.x, u_resolution.y));
  float2 uv = (v_uv - 0.5) * scaleRes;


  float2 rippleOffset = float2(0.0,0.0);
    float2 rippleSlope=float2(0,0);
  float rippleEnergy = 0.0;

  // Instantaneous, bounded pointer disturbance. No ripple history or extra pass.
  if (iCursorValid != 0u && swParam_cursor_strength > 0.0) {
    float2 delta = (fragCoord - iCursor) / max(1.0, min(u_resolution.x, u_resolution.y));
    float r2 = dot(delta, delta);
    float envelope = exp(-r2 * 22.0);
    float wave = cos(sqrt(r2) * 36.0) * envelope;
    float amount = swParam_cursor_strength * ((iCursorButtons & 1u) != 0u ? 1.0 : 0.45);
    rippleOffset = delta * rsqrt(r2 + 1e-5) * wave * amount * 0.035;
    float crest = max(0.0, wave) * amount;
    rippleEnergy = crest * crest * 0.095;
    rippleSlope=delta*rsqrt(r2+1e-5)*(-sin(sqrt(r2)*36.0))*envelope*amount*.55;
  }
  swAmbientRain(uv,scaleRes,iTime,rippleOffset,rippleSlope,rippleEnergy);
  uv += rippleOffset;

  float t = iTime * swParam_flow;
  float2 warp = fluidWarp(uv, t);
  float2 slope = fluidSlope(uv, t);
  float2 warpedUV = uv + warp;

  int effectiveFilm = u_filmMode;
  if (effectiveFilm == 0) {
    if (u_variant == 4) effectiveFilm = 1;
    else if (u_variant == 5) effectiveFilm = 3;
  }

  int effectiveMedium = u_medium;
  if (effectiveMedium == 0) {
    if (u_variant == 6) effectiveMedium = 1;
    else if (u_variant == 7) effectiveMedium = 3;
    else if (u_variant == 8) effectiveMedium = 2;
    else if (u_variant == 9) effectiveMedium = 6;
  }

  float nFilm = 1.48;
  float finesse = 0.45;
  if (effectiveFilm == 2) { nFilm = 1.34; finesse = 0.28; }
  else if (effectiveFilm == 3) { nFilm = 1.72; finesse = 3.20; }

  float cosThetaI = clamp(1.0 - dot(viewVec, viewVec) * 0.65 + dot(slope, viewVec) * 0.55, 0.35, 1.0);
  float sin2T = (1.0 - cosThetaI * cosThetaI) / (nFilm * nFilm);
  float cosThetaT = sqrt(max(0.08, 1.0 - sin2T));

  float grazingBoost = 1.0 + (1.0 - lightFalloff) * 0.4;
  float2 dispVec = (uv * 0.95 + warp * 0.45 + slope * 0.85 + rippleOffset * 14.0 + float2(0.14, -0.08)) * grazingBoost;

  float rippleBoost = (u_variant == 8) ? rippleEnergy * 2.25 : ((u_variant == 6) ? rippleEnergy * 1.45 : rippleEnergy);
  float3 col = float3(0.0,0.0,0.0);

  if (u_dispersion < 0.0005 && effectiveFilm == 0 && u_variant != 9) {
    float caustic = evalBaseCaustic(warpedUV, t) + rippleBoost;
    col = float3(caustic,caustic,caustic);
  } else {
    float dither = ign(fragCoord);
    float3 colorAcc = float3(0.0,0.0,0.0);
    float3 weightAcc = float3(0.0,0.0,0.0);

    float2 oilCenter = float2(0.0,0.0);
    float2 oilGradD  = float2(0.0,0.0);
    float2 oilGradM  = float2(0.0,0.0);
    float oilSpecular = 0.0;
    float meniscusEdge = 0.0;
    float capRipple = 0.0;

    if (u_variant == 4 || (effectiveFilm > 0 && u_variant < 4) || (effectiveFilm > 0 && u_variant >= 6 && u_variant != 9)) {
      float2 oUV = (u_variant == 4) ? warpedUV : warpedUV * 0.85;
      float oT = (u_variant == 4) ? t : t * 0.8;
      const float eps = 0.015;

      oilCenter = oilThicknessField(oUV, oT);
      float2 oilX = oilThicknessField(oUV + float2(eps, 0.0), oT);
      float2 oilY = oilThicknessField(oUV + float2(0.0, eps), oT);

      oilGradD = float2(oilX.x - oilCenter.x, oilY.x - oilCenter.x) / eps;
      oilGradM = float2(oilX.y - oilCenter.y, oilY.y - oilCenter.y) / eps;

      if (u_variant == 4) {
        float2 swirlTilt = oilGradD * 0.0014;
        float2 totalTilt = slope * 0.85 + swirlTilt + rippleSlope * 0.42;
        float ndotl = dot(totalTilt, viewVec * 1.4 + float2(-0.22, 0.24));
        float oneMinusCos = 1.0 - cosThetaI;
        float fresnel = 0.08 + 0.92 * (oneMinusCos * oneMinusCos * oneMinusCos * oneMinusCos);
        meniscusEdge = clamp(length(oilGradM) * 0.16, 0.0, 1.0);
        oilSpecular = (0.18 + 0.36 * smoothstep(-0.18, 0.38, ndotl)
                    + 0.16 * clamp(dot(totalTilt, totalTilt), 0.0, 1.0))
                    * (0.82 + fresnel * 0.55);
        capRipple = sin(uv.x * 11.0 + uv.y * 7.5 - t * 2.1) * 10.0;
      }
    }

    float ferroCenter = 0.0;
    float2 ferroGrad = float2(0.0,0.0);
    if (u_variant == 9) {
      const float feps = 0.014;
      ferroCenter = ferroHeight(warpedUV, t);
      float fx = ferroHeight(warpedUV + float2(feps, 0.0), t);
      float fy = ferroHeight(warpedUV + float2(0.0, feps), t);
      ferroGrad = float2(fx - ferroCenter, fy - ferroCenter) / feps;
    }

    [loop]
    for (int i = 0; i < MAX_SPECTRAL_SAMPLES; i++) {
      if (i >= u_samples) break;

      float sampleNorm = (float(i) + dither) * u_invSamples;
      float lambda = lerp(415.0, 665.0, sampleNorm);

      float3 rgb = spectralRGB(lambda);
      float3 linearRGB = rgb * rgb;
      float medW = mediumSpectralWeight(sampleNorm, effectiveMedium);

      float offset = (sampleNorm - 0.5) * 2.0;
      float2 deltaUV = dispVec * (offset * u_dispersion);
      float2 sampleUV = warpedUV + deltaUV;
      float spectralEnergy = 0.0;

      if (u_variant == 4) {
        float dNm = max(0.0, oilCenter.x + dot(oilGradD, deltaUV) + capRipple - rippleEnergy * 340.0);
        float mask = clamp(oilCenter.y + dot(oilGradM, deltaUV), 0.0, 1.0);
        float opd = 2.0 * nFilm * dNm * cosThetaT;
        float refl = airyReflectance(lambda, opd, finesse);
        float edgeRim = mask * (1.0 - mask) * 4.0 * meniscusEdge;
        spectralEnergy = mask * (oilSpecular + rippleEnergy * 1.25) * refl + edgeRim * 0.22 + rippleEnergy * 0.45;
      } else if (u_variant == 9) {
        float2 grad = ferroGrad + slope * 0.45 + rippleSlope * 1.35 + deltaUV * 2.4;
        float hSample = ferroCenter + dot(ferroGrad, deltaUV * 0.55);
        float3 N = normalize(float3(-grad.x * 0.30, -grad.y * 0.30, 1.0));
        float3 V = normalize(float3(-viewVec * 0.72, 1.0));
        float3 L = normalize(float3(-viewVec * 0.62 + float2(-0.28, 0.32), 1.0));
        float3 H = normalize(L + V);

        float ndoth = max(dot(N, H), 0.0);
        float ndotv = max(dot(N, V), 0.0);
        float omv = 1.0 - ndotv;
        float fresnel = omv * omv * omv * omv;
        float spec = pow(ndoth, 38.0) * 1.15 + pow(ndoth, 7.0) * 0.28;
        float baseMetal = (0.04 + 0.14 * clamp(hSample, 0.0, 1.0)) * (0.45 + 0.55 * fresnel);

        spectralEnergy = baseMetal + spec * (0.55 + 0.75 * fresnel) + rippleEnergy * 0.65;
        if (effectiveFilm > 0) {
          float dNm = 140.0 + clamp(hSample, 0.0, 1.2) * 380.0;
          float opd = 2.0 * nFilm * dNm * cosThetaT;
          float refl = airyReflectance(lambda, opd, finesse);
          spectralEnergy *= (0.42 + refl * 1.15);
        }
      } else {
        float caustic = evalBaseCaustic(sampleUV, t + offset * 0.015) + rippleBoost;
        spectralEnergy = caustic;

        if (effectiveFilm > 0) {
          if (u_variant == 5) {
            float stress = sqrt(max(caustic, 0.0));
            float dNm = max(0.0, newtonThickness(sampleUV, t, stress) - rippleEnergy * 260.0);
            float opd = 2.0 * nFilm * dNm * cosThetaT;
            float sharpness = (effectiveFilm == 3) ? 5.5 : (1.5 + finesse * 2.2);
            float ring = newtonResonance(lambda, opd, sharpness);
            float coherence = exp(-dNm * 0.00085);
            spectralEnergy = ring * (0.26 + caustic * 1.35) * coherence + caustic * 0.16;
          } else {
            float dNm = 120.0 + max(0.0, oilCenter.x + dot(oilGradD, deltaUV * 0.85)) * 0.65 + caustic * 125.0;
            float opd = 2.0 * nFilm * dNm * cosThetaT;
            float refl = airyReflectance(lambda, opd, finesse);
            spectralEnergy = caustic * (0.24 + refl * 1.38);
          }
        }
      }

      colorAcc += linearRGB * (spectralEnergy * medW);
      weightAcc += linearRGB;
    }

    col = colorAcc / max(weightAcc, float3(1e-4,1e-4,1e-4));
  }

  col = applyMediumTone(col, effectiveMedium);
  col *= lightFalloff;
  col = pow(max(col, float3(1e-5,1e-5,1e-5)), float3(1.38,1.38,1.38)) * 2.4;
  col = max(col - 0.008, float3(0.0,0.0,0.0));

  col *= u_exposure;
  col = acesFilmic(col);
  col = linearToSRGB(col);

  fragColor = float4(col, 1.0);
}
