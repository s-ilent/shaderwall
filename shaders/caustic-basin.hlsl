// @shaderwall cursor
// @shaderwall param float flow 1 0 1 "Flow speed"
// @shaderwall param float exposure .72 .2 1.6 "Exposure"
// @shaderwall param float dispersion .011 0 .035 "Dispersion"
// @shaderwall param float scale 4.8 2.5 8 "Pattern scale"
// @shaderwall param enum film 0 "Film" "Model default" "Oil" "Soap" "Dichroic"
// @shaderwall param enum medium 0 "Colour medium" "Auto" "Ember" "Biolume" "Plasma" "Aurora" "Solar" "Chrome" "Optics"
// @shaderwall param int samples 9 6 12 "Spectral samples"
// @shaderwall param enum kernel 0 "Optical model" "Basic" "Detailed"
// @shaderwall param float cursor_strength .65 0 1 "Cursor strength"
// @shaderwall param bool light_follow false "Cursor lighting"
// @shaderwall param bool rain false "Ambient rain"
// @shaderwall preset "Default"
// @shaderwall preset "Subtle" kernel 1 flow .36 exposure .72 dispersion .011 scale 4.8 film 0 medium 0 samples 9 cursor_strength .65 light_follow false rain false
// @shaderwall preset "Quartz" kernel 1 flow .28 exposure .8 dispersion .004 scale 6.8
// @shaderwall preset "Prism" kernel 1 flow .42 exposure .88 dispersion .025 scale 4.2
// @shaderwall preset "Abyss" kernel 1 flow .22 exposure .48 dispersion .007 scale 6.2
// @shaderwall preset "Eco" samples 6
// @shaderwall preset "High detail" samples 12
// Basic and detailed optical formulations; the detailed formulation follows the supplied optical page.
// Spectral approximation: Alan Zucconi (Zucconi6). Artistic SDR filmic curve preserved.
#define ITERATIONS 5
#define HALF_PI 1.5707963
#define PI 3.14159265
#define MAX_SPECTRAL_SAMPLES 12
#define u_scale swParam_scale

float ign(float2 p) {
    float3 magic = float3(0.06711056, 0.00583715, 52.9829189);
    return frac(magic.z * frac(dot(p, magic.xy)));
}

float2 hash22(float2 p) {
    float3 p3 = frac(float3(p.xyx) * float3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.xx + p3.yz) * p3.zy);
}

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

float3 linearToSRGB(float3 x) {
    float3 low = 12.92 * x;
    float3 high = 1.055 * pow(max(x, 0.0031308), 0.4166667) - 0.055;
    return lerp(low, high, step(0.0031308, x));
}

float hash21(float2 p) {
  float3 p3 = frac(float3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return frac((p3.x + p3.y) * p3.z);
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

float airyReflectance(float lambda, float opdNm, float finesse) {
  float s = sin(PI * opdNm / lambda);
  float s2 = s * s;
  return ((1.0 + finesse) * s2) / (1.0 + finesse * s2);
}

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

float basicCaustic(float2 uv, float t) {
    float2 p = uv * (swParam_scale * 0.82);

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

float detailedCaustic(float2 uv, float t) {
  float2 p = uv * (swParam_scale * 0.82);

  float orbitR = max(5.8, swParam_scale * 1.45);
  float2 c0 = float2(cos(t * 0.19),        sin(t * 0.15))        * (orbitR * 0.88);
  float2 c1 = float2(sin(t * 0.14 + 1.3),  cos(t * 0.21 + 0.7))  * (orbitR * 0.96);
  float2 c2 = float2(cos(t * 0.23 - 2.1),  sin(t * 0.17 + 2.8))  * (orbitR * 0.92);
  float2 c3 = float2(sin(t * 0.16 + 3.9),  cos(t * 0.18 - 1.9))  * (orbitR * 1.05);
  float2 c4 = float2(cos(t * 0.12 + 5.1),  sin(t * 0.22 + 1.4))  * (orbitR * 0.84);

  float2 v0 = p - c0; float d0 = length(v0);
  float2 v1 = p - c1; float d1 = length(v1);
  float2 v2 = p - c2; float d2 = length(v2);
  float2 v3 = p - c3; float d3 = length(v3);
  float2 v4 = p - c4; float d4 = length(v4);

  const float4 freq4 = float4(2.9, 2.5, 3.3, 2.2);
  const float4 spd4  = float4(1.65, 1.40, 1.95, 1.25);
  float4 ph4 = float4(d0, d1, d2, d3) * freq4 - t * spd4;
  float ph_last = d4 * 3.7 - t * 2.25;

  float4 att4 = 1.0 / (1.0 + 0.035 * float4(d0, d1, d2, d3));
  float att_last = 1.0 / (1.0 + 0.035 * d4);

  float4 sRaw4 = sin(ph4);
  float4 cRaw4 = cos(ph4);
  float sRaw_last = sin(ph_last);
  float cRaw_last = cos(ph_last);

  float4 stokesS4 = sRaw4 + 0.30 * (2.0 * sRaw4 * cRaw4);
  float stokesS_last = sRaw_last + 0.30 * (2.0 * sRaw_last * cRaw_last);

  float4 stokesC4 = cRaw4 + 0.60 * (2.0 * cRaw4 * cRaw4 - 1.0);
  float stokesC_last = cRaw_last + 0.60 * (2.0 * cRaw_last * cRaw_last - 1.0);

  float4 s4 = stokesS4 * att4;
  float s_last = stokesS_last * att_last;
  float w = s4.x + s4.y + s4.z + s4.w + s_last;

  float4 g4 = stokesC4 * att4 * freq4;
  float g_last = stokesC_last * att_last * 3.7;

  float2 gradW = (v0 / max(d0, 1e-4)) * g4.x
             + (v1 / max(d1, 1e-4)) * g4.y
             + (v2 / max(d2, 1e-4)) * g4.z
             + (v3 / max(d3, 1e-4)) * g4.w
             + (v4 / max(d4, 1e-4)) * g_last;

  float gradSq = dot(gradW, gradW);
  float de = abs(w) * rsqrt(gradSq + 0.42);
  float filament = max(0.0, exp(-135.0 * de * de) - 0.022);

  float energy = lerp(0.45, 1.18, smoothstep(0.8, 18.0, gradSq));
  return clamp(filament * energy, 0.0, 1.0);
}

float evalCaustic(float2 uv,float t) {
    [branch] if (swParam_kernel==0) return basicCaustic(uv,t);
    return detailedCaustic(uv,t);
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
    float2 res = iResolution.xy;
    float2 v_uv = fragCoord / res;

    float2 lightCenter=float2(.46,.54);
    if (iCursorValid != 0u && swParam_light_follow != 0u)
        lightCenter+=(iCursor/res-.5)*.08;
    float2 viewVec=v_uv-lightCenter;
    float lightFalloff = 1.0 - smoothstep(0.22, 1.34, length(viewVec * float2(1.0, 0.9)));

    float2 scaleRes = res / max(1.0, min(res.x, res.y));
    float2 uv = (v_uv - 0.5) * scaleRes;

    float2 rippleOffset=float2(0,0);
    float2 rippleSlope=float2(0,0);
    float rippleEnergy=0;
    if (iCursorValid != 0u && swParam_cursor_strength > 0) {
        float2 delta=(fragCoord-iCursor)/max(1.0,min(res.x,res.y));
        float r2=dot(delta,delta);
        float wave=cos(sqrt(r2)*36.0)*exp(-r2*22.0);
        float amount=swParam_cursor_strength*((iCursorButtons&1u)!=0u?1.0:.45);
        rippleOffset=delta*rsqrt(r2+1e-5)*wave*amount*.035;
        float crest=max(0.0,wave)*amount;
        rippleEnergy=crest*crest*.095;
        rippleSlope=delta*rsqrt(r2+1e-5)*(-sin(sqrt(r2)*36.0))*exp(-r2*22.0)*amount*.55;
    }
    swAmbientRain(uv,scaleRes,iTime,rippleOffset,rippleSlope,rippleEnergy);
    uv+=rippleOffset;
    float t = iTime * swParam_flow;
    float2 warp = fluidWarp(uv, t);
    float2 slope = fluidSlope(uv, t);
    float2 warpedUV = uv + warp;

    float grazingBoost = 1.0 + (1.0 - lightFalloff) * 0.4;
    float2 dispVec = (uv * 0.95 + warp * 0.45 + slope * 0.85 + rippleOffset*14.0 + float2(0.14, -0.08)) * grazingBoost;

    float3 col;

    if (swParam_dispersion < 0.0005 && swParam_film == 0) {
        float caustic=evalCaustic(warpedUV,t)+rippleEnergy;
        col=float3(caustic,caustic,caustic);
    } else {
        float dither = ign(fragCoord);
        float3 colorAcc = float3(0.0, 0.0, 0.0);
        float3 weightAcc = float3(0.0, 0.0, 0.0);

        float2 oilCenter=float2(0,0),oilGrad=float2(0,0);
        float nFilm=1.48,finesse=.45,cosThetaT=1.0;
        [branch] if (swParam_film!=0) {
            if (swParam_film==2) { nFilm=1.34; finesse=.28; }
            else if (swParam_film==3) { nFilm=1.72; finesse=3.20; }
            float cosThetaI=clamp(1.0-dot(viewVec,viewVec)*.65+dot(slope,viewVec)*.55,.35,1.0);
            cosThetaT=sqrt(max(.08,1.0-(1.0-cosThetaI*cosThetaI)/(nFilm*nFilm)));
            float2 oUV=warpedUV*.85; float oT=t*.8;
            oilCenter=oilThicknessField(oUV,oT);
            oilGrad=float2(oilThicknessField(oUV+float2(.015,0),oT).x-oilCenter.x,
                           oilThicknessField(oUV+float2(0,.015),oT).x-oilCenter.x)/.015;
        }
        [loop]
        for (int i = 0; i < MAX_SPECTRAL_SAMPLES; ++i) {
            if (i >= swParam_samples) break;

            float sampleNorm = (float(i) + dither) * (1.0/float(swParam_samples));
            float3 rgb = spectralRGB(415.0 + sampleNorm * 250.0);
            float3 linearRGB = rgb * rgb;

            float offset = (sampleNorm - 0.5) * 2.0;
            float2 sampleUV = warpedUV + dispVec * (offset * swParam_dispersion);

            float caustic = evalCaustic(sampleUV, t + offset * 0.015)+rippleEnergy;
            if (swParam_film!=0) {
                float dNm=120.0+max(0.0,oilCenter.x+dot(oilGrad,(sampleUV-warpedUV)*.85))*.65+caustic*125.0;
                float refl=airyReflectance(415.0+sampleNorm*250.0,2.0*nFilm*dNm*cosThetaT,finesse);
                caustic*=.24+refl*1.38;
            }
            caustic*=mediumSpectralWeight(sampleNorm,swParam_medium);

            colorAcc += linearRGB * caustic;
            weightAcc += linearRGB;
        }

        col = colorAcc / max(weightAcc, 1e-4);
    }

    col=applyMediumTone(col,swParam_medium);
    col *= lightFalloff;
    col = pow(max(col, 1e-5), 1.38) * 2.4;
    col = max(col - 0.008, 0.0);

    col *= swParam_exposure;
    col = acesFilmic(col);
    col = linearToSRGB(col);

    fragColor = float4(col, 1.0);
}
