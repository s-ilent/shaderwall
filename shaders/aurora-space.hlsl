// @shaderwall hdr
// @shaderwall cursor
// @shaderwall animate integrated-time independent-time smoothed-cursor reference-size
// @shaderwall param enum model 0 "Model" "Leopard" "Snow" "Curtain" "Nebula" "Solaris" "Deep"
// @shaderwall param enum palette 0 "Palette" "Leopard" "Borealis" "Snow" "Cosmos" "Solar" "Nebula" "Mono" "Prism" "Custom"
// @shaderwall param enum stars 0 "Star optics" "Classic" "Dense" "Minimal" "Anamorphic"
// @shaderwall param float exposure 1 .4 2.2 "Scene exposure multiplier"
// @shaderwall param float glow 1.05 .35 1.9 "Aurora radiance"
// @shaderwall param float star_boost 1 0 2.2 "Star intensity"
// @shaderwall param float spread 1 .65 1.65 "Curtain spread"
// @shaderwall param float drift .38 0 1.2 "Billowing drift speed"
// @shaderwall param bool parallax true "Cursor parallax"
// @shaderwall param float composition 0 0 5 "Vertical composition shift"
// @shaderwall param float reference_size 0 0 4320 "Star reference short edge (0 = render size)"
// @shaderwall param color side 0.151703719 0.267117354 0.665185085 "Custom side glow"
// @shaderwall param color mid 0.701410718 0.168018288 0.748379082 "Custom mid glow"
// @shaderwall param color bright 0.982207082 0.303532051 0.832283556 "Custom bright plume"
// @shaderwall param color cool 0.506386429 0.649956455 1.000000000 "Custom cool wisp"
// @shaderwall preset "OS X 10.5"
// @shaderwall preset "Vivid" exposure 1.24 glow 1.32 star_boost 1.22 spread 1.14 drift .54
// @shaderwall preset "Midnight" exposure .78 glow .78 star_boost 1.45 spread .90 drift .24
// @shaderwall preset "Dream" exposure 1.12 glow 1.24 star_boost .78 spread 1.36 drift .44
// Aurora v4 / OS X Space & Curtain Engine, ported from the supplied HTML.
// All six formations, eight original spectral palettes and four star optics.
// Linear Rec.709 scene radiance; ShaderWall owns display mapping and encoding.
// No textures, feedback passes or additional runtime dependencies.
#define u_resolution (iResolution.xy)
#define u_variant swParam_model
#define u_palette swParam_palette
#define u_starMode swParam_stars
#define u_camExposure swParam_exposure
#define u_auroraGlow swParam_glow
#define u_starBoost swParam_star_boost
#define u_scale swParam_spread
// The host integrates the drift phase, so editing the rate changes only what
// happens next instead of jumping to a different point in the cycle. The star
// shimmer reads the independent wall clock, so it keeps its own cadence at any
// drift rate, including zero.
#define u_realTime iAnimElapsed

// The native cursor ABI supplies bottom-left render-pixel coordinates.
float2 auroraLightOffset() {
    if (swParam_parallax == 0 || iCursorValid == 0) return float2(0, 0);
    return (iCursor / max(iResolution.xy, 1.0) - 0.5) * 0.085;
}
#define u_lightOffset auroraLightOffset()

float square(float x) { return x * x; }

// 2. Trig-free hashes & C2-smooth quintic noise
float hash21(float2 p) {
  float3 p3 = frac(p.xyx * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return frac((p3.x + p3.y) * p3.z);
}

float2 hash22(float2 p) {
  float3 p3 = frac(p.xyx * float3(0.1031, 0.1030, 0.0973));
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

float fbm4(float2 p) {
  float s = 0.0;
  float a = 0.52;
  for (int i = 0; i < 4; i++) {
    s += a * vnoise(p);
    p = float2(0.80 * p.x + 0.60 * p.y, -0.60 * p.x + 0.80 * p.y) * 2.04 + float2(11.3, 7.1);
    a *= 0.5;
  }
  return s;
}

// 3. Pure Blackbody Stellar Colors (O/B Sapphire -> A/F Blue-White -> G Solar -> K Amber)
float3 starBlackbody(float temp) {
  float3 coolBlue  = float3(0.26, 0.52, 1.00);
  float3 starWhite = float3(0.82, 0.90, 1.00);
  float3 warmGold  = float3(1.00, 0.66, 0.28);
  float3 tint = lerp(coolBlue, starWhite, smoothstep(0.0, 0.58, temp));
  return lerp(tint, warmGold, smoothstep(0.62, 1.0, temp));
}

// 4. Scale-Invariant Pinpoint Starfield (tiny ~1 CSS px cores; wide pure-color halos)
float3 dustStars(float2 uv, float density, float threshold, float cssScale, float t) {
  float2 sp = uv * density;
  float2 ip = floor(sp);
  float2 fp = frac(sp);
  float2 rnd = hash22(ip);
  float gate = step(threshold, hash21(ip + 37.13));
  if (gate < 0.5) return float3(0.0, 0.0, 0.0);

  float2 pos = 0.14 + 0.72 * rnd;
  float2 d = fp - pos;
  float rPx = length(d) * (cssScale / density);

  float core = exp(-rPx * rPx * 2.35);
  float twinkle = 0.80 + 0.20 * sin(t * (1.2 + rnd.x * 2.2) + rnd.y * 42.0);
  float mag = pow(hash21(ip + 91.7), 2.6) * 2.1 + 0.18;

  float3 tint = starBlackbody(hash21(ip + 5.9));
  return tint * (core * twinkle * mag);
}

float3 mediumStars(float2 uv, float density, float threshold, float cssScale, float t) {
  float2 sp = uv * density;
  float2 ip = floor(sp);
  float2 fp = frac(sp);
  float2 rnd = hash22(ip);
  float gate = step(threshold, hash21(ip + 73.1));
  if (gate < 0.5) return float3(0.0, 0.0, 0.0);

  float2 pos = 0.20 + 0.60 * rnd;
  float2 d = fp - pos;
  float r = length(d);
  float rPx = r * (cssScale / density);

  float core = exp(-rPx * rPx * 1.65) * 3.4;
  float halo = exp(-r * 10.5) * 0.16;
  float twinkle = 0.84 + 0.16 * sin(t * (1.1 + rnd.y * 1.8) + rnd.x * 29.0);
  float mag = 0.45 + 0.85 * hash21(ip + 12.4);

  float3 tint = starBlackbody(hash21(ip + 19.2));
  return tint * ((core + halo) * twinkle * mag);
}

float3 heroFlareStars(float2 uv, float density, float threshold, float cssScale, float t, bool anamorphic) {
  float2 sp = uv * density;
  float2 ip = floor(sp);
  float2 fp = frac(sp);
  float pxPerCell = cssScale / density;
  float3 acc = float3(0.0, 0.0, 0.0);

  for (int j = -1; j <= 1; j++) {
    for (int i = -1; i <= 1; i++) {
      float2 g = float2(float(i), float(j));
      float2 id = ip + g;
      float gate = step(threshold, hash21(id + 14.7));
      if (gate < 0.5) continue;

      float2 rnd = hash22(id);
      float2 pos = g + 0.22 + 0.56 * rnd - fp;
      float2 posPx = pos * pxPerCell;
      float r = length(pos);
      float rPx = length(posPx);

      // Razor-sharp pinpoint core + wide pure-color atmospheric halo
      float core = exp(-rPx * rPx * 1.15) * 7.2;
      float halo = exp(-r * 11.5) * 0.36 + exp(-r * 4.2) * 0.07;

      // Delicate tapered 4-point optical diffraction spikes
      float sx = exp(-abs(posPx.y) * 1.40) * exp(-abs(pos.x) * (anamorphic ? 5.2 : 14.5));
      float sy = exp(-abs(posPx.x) * 1.40) * exp(-abs(pos.y) * 14.5);
      float crossSpike = (sx * (anamorphic ? 1.25 : 0.44) + sy * 0.44);

      float twinkle = 0.86 + 0.14 * sin(t * (1.0 + rnd.y * 1.6) + rnd.x * 24.0);
      float3 tint = starBlackbody(hash21(id + 61.3));
      float3 spikeTint = anamorphic ? lerp(tint, float3(0.18, 0.48, 1.00), sx * 0.72) : tint;

      acc += (tint * (core + halo) + spikeTint * crossSpike) * twinkle;
    }
  }
  return acc;
}

// 5. Pure Saturated Spectral Emission Palettes
void getPaletteColors(int pal, float2 uv, float t, out float3 cSide, out float3 cMid, out float3 cBright, out float3 cCool) {
  if (pal == 1) {
    cSide   = float3(0.010, 0.055, 0.32);
    cMid    = float3(0.015, 0.46, 0.32);
    cBright = float3(0.06, 1.00, 0.44);
    cCool   = float3(0.08, 0.52, 1.00);
  } else if (pal == 2) {
    cSide   = float3(0.025, 0.055, 0.42);
    cMid    = float3(0.32, 0.04, 0.68);
    cBright = float3(0.88, 0.14, 0.96);
    cCool   = float3(0.22, 0.48, 1.00);
  } else if (pal == 3) {
    cSide   = float3(0.02, 0.02, 0.36);
    cMid    = float3(0.14, 0.08, 0.76);
    cBright = float3(0.08, 0.74, 1.00);
    cCool   = float3(0.54, 0.18, 1.00);
  } else if (pal == 4) {
    cSide   = float3(0.14, 0.01, 0.08);
    cMid    = float3(0.62, 0.02, 0.22);
    cBright = float3(1.00, 0.24, 0.06);
    cCool   = float3(0.76, 0.12, 0.58);
  } else if (pal == 5) {
    cSide   = float3(0.015, 0.045, 0.38);
    cMid    = float3(0.48, 0.03, 0.52);
    cBright = float3(1.00, 0.16, 0.48);
    cCool   = float3(0.18, 0.46, 1.00);
  } else if (pal == 6) {
    cSide   = float3(0.04, 0.05, 0.08);
    cMid    = float3(0.24, 0.27, 0.34);
    cBright = float3(0.88, 0.92, 1.00);
    cCool   = float3(0.38, 0.48, 0.68);
  } else if (pal == 7) {
    float shift = uv.x * 2.0 + uv.y * 0.8 + t * 0.14;
    cSide   = float3(0.02, 0.03, 0.34);
    cMid    = 0.32 + 0.30 * cos(shift + float3(0.0, 2.1, 4.2));
    cBright = 0.52 + 0.48 * cos(shift + float3(0.7, 2.7, 4.7));
    cCool   = 0.46 + 0.44 * cos(shift + float3(2.3, 4.3, 0.4));
  } else if (pal == 8) {
    cSide = swParam_side;
    cMid = swParam_mid;
    cBright = swParam_bright;
    cCool = swParam_cool;
  } else {
    // 0: Authentic OS X Leopard (Deep Cobalt flanks, Rich Violet, Pure Hot Rose-Magenta, Periwinkle Wisp)
    cSide   = float3(0.020, 0.058, 0.40);
    cMid    = float3(0.45, 0.024, 0.52);
    cBright = float3(0.96, 0.075, 0.66);
    cCool   = float3(0.22, 0.38, 1.00);
  }
}

// Billowing silky curtain helper with asymmetric folded organza ridges
float billowingBeam(float ang, float r, float centerAng, float angWidth, float f1, float f2, float phaseOffset, float t, float silkSharpness) {
  float lateralSway = sin(r * 2.6 - t * 0.62 + phaseOffset) * (angWidth * 0.17);
  float da = (ang - (centerAng + lateralSway)) / angWidth;
  float mask = exp(-da * da);

  float billowShift = vnoise(float2(ang * 2.8 + t * 0.18 + phaseOffset, r * 1.15 - t * 0.28)) * 1.6;
  float fold1 = vnoise(float2(ang * f1 + billowShift - t * 0.22, r * 0.76 - t * 0.36));
  float fold2 = vnoise(float2(ang * f2 - billowShift * 0.8 + t * 0.19, r * 1.32 - t * 0.48));

  float ridge = pow(saturate(1.0 - abs(fold1 * 2.0 - 1.0)), 1.45);
  float streaks = clamp(lerp(fold1, ridge, 0.54) * 0.65 + fold2 * 0.45, 0.0, 1.0);
  streaks = pow(streaks, silkSharpness);

  float swell = 0.76 + 0.34 * sin(r * 3.4 - t * 0.95 + ang * 2.5 + phaseOffset);
  return mask * (0.24 + 0.96 * streaks) * swell;
}

// 6. Reference-Matched Leopard & Snow Billowing Radial Aurora
float4 evalLeopardAurora(float2 uv, float2 aspect, float t, bool snowMode) {
  float2 origin = float2(0.46, 0.145) + u_lightOffset * 0.35;
  float2 d = (uv - origin) * aspect;
  d.x /= max(0.55, u_scale);

  d.y += 0.055;
  float r = length(d);
  float theta = (dot(d, d) > 0.0 ? atan2(d.x, d.y) : 0.0);

  float waveA = sin(r * 2.4 - t * 0.55 + theta * 1.8) * 0.075;
  float waveB = cos(r * 1.5 + t * 0.38 - theta * 2.6) * 0.045;
  float fluid = (vnoise(float2(theta * 2.4 + t * 0.14, r * 1.05 - t * 0.32)) - 0.5) * 0.15;
  float ang = theta + waveA + waveB + fluid;

  float silkPow = snowMode ? 2.15 : 1.65;
  float freqMul = snowMode ? 1.35 : 1.0;

  // A. Central luminous billowing plume + overlapping translucent silk folds
  float centralEnv = smoothstep(0.06, 0.28, r) * exp(-pow(max(0.0, r - 0.16) * 1.02, 1.35));
  float centralMain = billowingBeam(ang, r, 0.135, 0.25, 13.0 * freqMul, 24.0 * freqMul, 1.3, t, silkPow);
  float shaftSway = sin(r * 3.1 - t * 0.72) * 0.028;
  float tallShaft = exp(-square((ang - (0.165 + shaftSway)) * 9.2)) * smoothstep(0.14, 0.36, r) * exp(-r * 0.86);
  float softPillow = exp(-square((ang - (0.08 - shaftSway * 0.6)) * 3.5)) * smoothstep(0.12, 0.34, r) * exp(-r * 1.46);
  float silkFold = exp(-square((r - (0.28 + 0.12 * sin(ang * 2.2 - t * 0.45))) * 5.8)) * exp(-square((ang - 0.18) * 2.4));
  float corePlume = (centralMain * centralEnv * 0.94 + tallShaft * (0.56 + 0.18 * sin(r * 3.5 - t * 0.9)) + softPillow * 0.50 + silkFold * 0.36);

  // B. Sweeping diagonal upper-right magenta shafts
  float rightEnv = smoothstep(0.08, 0.32, r) * exp(-r * 1.12);
  float rightRays = billowingBeam(ang, r, 0.64, 0.43, 11.5 * freqMul, 22.0 * freqMul, 4.7, t, silkPow) * rightEnv;
  float diagSway = cos(r * 2.6 - t * 0.64 + 1.1) * 0.032;
  float diagShaft1 = exp(-square((ang - (0.48 + diagSway)) * 10.5)) * smoothstep(0.22, 0.46, r) * exp(-r * 0.92);
  float diagShaft2 = exp(-square((ang - (0.84 - diagSway * 0.8)) * 10.0)) * smoothstep(0.18, 0.42, r) * exp(-r * 1.08);
  float magentaRays = rightRays * 0.96 + (diagShaft1 + diagShaft2 * 0.92) * 0.48;

  // C. Soft lower-left lavender rays
  float leftEnv = smoothstep(0.08, 0.30, r) * exp(-r * 1.55);
  float leftRays = billowingBeam(ang, r, -1.16, 0.35, 9.5 * freqMul, 18.0 * freqMul, 8.2, t, 1.4) * leftEnv * 0.45;

  // D. Curved crescent cradle glow at base
  float cradleBreath = 0.88 + 0.16 * sin(t * 0.7 - ang * 2.0);
  float cradle = exp(-square((r - 0.21) * 4.8)) * exp(-square((ang - 0.08) * 1.15)) * 0.44 * cradleBreath;
  float basePocket = 1.0 - 0.35 * exp(-square((r - 0.11) * 10.0));

  // E. Distinct pale ice-blue / periwinkle wisp tucked in the lower-right
  float wispSway = sin(r * 3.0 - t * 0.5) * 0.04;
  float wispAng = exp(-square((ang - (1.08 + wispSway)) * 3.4));
  float wispRad = smoothstep(0.16, 0.34, r) * exp(-square(max(0.0, r - 0.28) * 3.4));
  float wispTex = 0.52 + 0.48 * vnoise(float2(ang * 13.0 - t * 0.22, r * 3.0 - t * 0.34));
  float coolWisp = wispAng * wispRad * wispTex * 0.74;

  // F. Broad billowing nebula haze
  float2 nebPos = (uv - float2(0.61, 0.65) - u_lightOffset * 0.2) * aspect;
  nebPos = float2(0.84 * nebPos.x + 0.54 * nebPos.y, -0.54 * nebPos.x + 0.84 * nebPos.y);
  nebPos += float2(sin(t * 0.32 + nebPos.y * 2.2), cos(t * 0.28 + nebPos.x * 2.0)) * 0.035;
  float nebBody = exp(-dot(nebPos * float2(1.25, 1.85), nebPos * float2(1.25, 1.85)) * 2.35) * 0.84;
  nebBody += cradle + leftRays * 0.65;

  return float4(nebBody, (magentaRays + leftRays * 0.72) * basePocket, corePlume * basePocket, coolWisp);
}

// 7. Billowing Vertical Curtain Aurora (calibrated for HDR ACES shoulder)
float4 evalCurtainAurora(float2 uv, float2 aspect, float t) {
  float2 p = (uv - 0.5 - u_lightOffset * 0.25) * aspect;
  p.x /= max(0.55, u_scale);

  float billow1 = fbm4(float2(p.x * 1.4 - t * 0.22, t * 0.28));
  float billow2 = fbm4(float2(p.x * 2.2 + t * 0.18, t * 0.24 + 4.1));

  float wave1 = sin(p.x * 2.8 + t * 0.75 + billow1 * 3.8) * 0.15;
  float wave2 = cos(p.x * 4.3 - t * 0.60 + billow2 * 3.0) * 0.17;

  float band1 = exp(-abs(p.y - wave1 + 0.04) * 6.0);
  float band2 = exp(-abs(p.y - wave2 - 0.09) * 7.4);

  float curtainUp1 = smoothstep(-0.34, 0.06, p.y - wave1 * 0.85) * exp(-max(0.0, p.y - wave1 * 0.85) * 2.85);
  float curtainUp2 = smoothstep(-0.24, 0.12, p.y - wave2 * 0.85) * exp(-max(0.0, p.y - wave2 * 0.85) * 3.25);

  float striations = 0.42 + 0.58 * vnoise(float2(p.x * 16.0 + wave1 * 18.0 - t * 0.55, p.y * 1.4 - t * 0.7));
  float swell = 0.78 + 0.28 * sin(p.x * 3.5 - t * 1.05 + billow1 * 2.5);
  float body = (curtainUp1 * 0.68 + curtainUp2 * 0.48) * swell;
  float rays = (band1 * 0.86 + band2 * 0.64) * (0.46 + 0.70 * striations) * swell;
  float core = square(band1) * (0.42 + 0.52 * striations) * swell;

  return float4(body, rays, core, band2 * 0.36);
}

// 8. Rolling Deep Space Nebula (calibrated for HDR ACES shoulder)
float4 evalNebulaAurora(float2 uv, float2 aspect, float t) {
  float2 p = (uv - 0.5 - u_lightOffset * 0.22) * aspect * (1.85 / max(0.55, u_scale));
  float2 q = float2(fbm4(p + float2(t * 0.16, -t * 0.12)), fbm4(p + float2(5.2, 1.3) - t * 0.14));
  float2 r = float2(fbm4(p + 1.9 * q + float2(1.7 + t * 0.10, 9.2 - t * 0.08)), fbm4(p + 1.9 * q + float2(8.3 - t * 0.09, 2.8 + t * 0.11)));
  float f = fbm4(p + 1.7 * r);

  float radial = exp(-dot(p, p) * 0.72);
  float ridge = pow(clamp(1.0 - abs(f * 2.0 - 1.0), 0.0, 1.0), 2.2);
  float body = f * radial * 1.08;
  float rays = (ridge * 0.85 + pow(max(f, 0.0), 2.1) * 0.56) * radial;
  float core = square(ridge) * radial * 0.66;

  return float4(body, rays, core, q.x * radial * 0.48);
}

// 9. Breathing Solaris Coronal Streamers (calibrated for HDR ACES shoulder)
float4 evalSolarisAurora(float2 uv, float2 aspect, float t) {
  float2 origin = float2(0.5, 0.16) + u_lightOffset * 0.3;
  float2 d = (uv - origin) * aspect;
  d.x /= max(0.55, u_scale);
  float r = length(d);
  float ang = (dot(d, d) > 0.0 ? atan2(d.x, d.y) : 0.0);

  float waveA = sin(ang * 3.0 + t * 0.72) * 0.085 + cos(ang * 5.0 - t * 0.48) * 0.03;
  float waveB = cos(ang * 2.0 - t * 0.60) * 0.10 + sin(ang * 4.0 + t * 0.52) * 0.035;

  float arc1 = exp(-abs(r - (0.36 + waveA)) * 8.6);
  float arc2 = exp(-abs(r - (0.56 + waveB)) * 7.4);
  float rays = pow(max(vnoise(float2(ang * 9.5 + sin(t * 0.3), r * 1.6 - t * 0.58)), 0.0), 1.55);

  float swell = 0.80 + 0.25 * sin(r * 4.5 - t * 1.1 + ang * 2.0);
  float body = (arc1 * 0.52 + arc2 * 0.46 + exp(-r * 1.6) * 0.42) * swell;
  float beam = ((arc1 + arc2 * 0.85) * 0.76 + rays * exp(-r * 1.45) * 0.72) * swell;
  float core = (arc1 * 0.66 + pow(rays, 2.2) * exp(-r * 1.7) * 0.46) * swell;
  return float4(body, beam, core, arc2 * 0.42);
}

void mainImage(out float4 fragColor, float2 fragCoord) {
  float pxScale = max(1.0, min(u_resolution.x, u_resolution.y));
  // A declared logical short edge keeps star sizes stable across render scale,
  // aspect and resolution. Zero means track the render extent, which is the
  // original behaviour.
  float cssScale = swParam_reference_size > 0.0 ? max(1.0, swParam_reference_size) : pxScale;
  float2 aspect = u_resolution / pxScale;
  float2 uv = fragCoord / u_resolution;
  uv.y -= swParam_composition * 0.07;
  // The phase is integrated by the host and already includes the drift rate, so
  // the artwork must not scale it again.
  float t = iAnimTime;

  // Evaluate chosen aurora architecture
  float4 aur = float4(0.0, 0.0, 0.0, 0.0);
  [branch] if (u_variant == 0)      aur = evalLeopardAurora(uv, aspect, t, false);
  else if (u_variant == 1) aur = evalLeopardAurora(uv, aspect, t, true);
  else if (u_variant == 2) aur = evalCurtainAurora(uv, aspect, t);
  else if (u_variant == 3) aur = evalNebulaAurora(uv, aspect, t);
  else if (u_variant == 4) aur = evalSolarisAurora(uv, aspect, t);
  else {
    aur = evalLeopardAurora(uv, aspect, t, false) * float4(0.28, 0.22, 0.18, 0.25);
  }

  float3 cSide, cMid, cBright, cCool;
  getPaletteColors(u_palette, uv, t, cSide, cMid, cBright, cCool);

  // Deep Space Asymmetric Backdrop Wash
  float2 pLeft  = (uv - float2(0.11, 0.44) - u_lightOffset * 0.14) * aspect;
  float2 pRight = (uv - float2(0.87, 0.33) - u_lightOffset * 0.14) * aspect;
  float leftCobalt  = exp(-dot(pLeft * float2(1.05, 0.88), pLeft * float2(1.05, 0.88)) * 2.1);
  float rightCobalt = exp(-dot(pRight * float2(1.15, 1.05), pRight * float2(1.15, 1.05)) * 2.8);

  // Soft wide atmospheric scatter glow behind the central plume
  float2 pCoreGlow = (uv - float2(0.52, 0.56) - u_lightOffset * 0.24) * aspect;
  float coreScatter = exp(-dot(pCoreGlow * float2(1.5, 1.25), pCoreGlow * float2(1.5, 1.25)) * 3.8);

  float2 vigVec = (uv - float2(0.50, 0.48)) * float2(1.08, 1.14);
  float vignette = (1.0 - smoothstep(0.18, 0.76, length(vigVec)));
  float bottomFade = smoothstep(0.0, 0.16, uv.y);

  // Accumulate pure linear HDR radiance
  float3 hdrAurora = float3(0.0, 0.0, 0.0);
  float veilScale = (u_variant == 5) ? 0.45 : 1.0;

  hdrAurora += cSide * (leftCobalt * 0.62 + rightCobalt * 0.56) * veilScale;
  hdrAurora += cMid * (aur.x * 0.96 + coreScatter * 0.28 * veilScale);
  hdrAurora += cBright * pow(max(aur.y, 0.0), 1.12) * 1.56;
  hdrAurora += lerp(cBright, cCool, 0.06) * pow(max(aur.z, 0.0), 1.22) * 6.8;
  hdrAurora += cCool * aur.w * 0.76;

  hdrAurora *= lerp(0.06, 1.0, vignette) * lerp(0.22, 1.0, bottomFade);
  hdrAurora *= u_auroraGlow;

  // Multi-Layer Scale-Invariant Pure Blackbody Starfield in Linear HDR
  float2 starUV = (uv - 0.5 - u_lightOffset * 0.07) * aspect;
  float densityMul = 1.0;
  float threshBias = 0.0;
  bool anamorphic = (u_starMode == 3);

  if (u_starMode == 1) { densityMul = 1.28; threshBias = -0.10; }
  else if (u_starMode == 2) { densityMul = 0.78; threshBias = 0.12; }

  float3 hdrStars = float3(0.0, 0.0, 0.0);
  [branch] if (u_starBoost > 0.005) {
    hdrStars += dustStars(starUV + float2(31.7, 13.4), 78.0 * densityMul, clamp(0.56 + threshBias, 0.18, 0.94), cssScale, u_realTime * 0.8) * 0.42;
    hdrStars += dustStars(starUV, 46.0 * densityMul, clamp(0.62 + threshBias, 0.20, 0.94), cssScale, u_realTime) * 0.88;
    hdrStars += dustStars(starUV + float2(19.3, 7.1), 27.0 * densityMul, clamp(0.70 + threshBias, 0.26, 0.94), cssScale, u_realTime * 0.9) * 1.08;
    hdrStars += mediumStars(starUV + float2(8.4, 23.7), 13.5 * densityMul, clamp(0.83 + threshBias * 0.6, 0.40, 0.96), cssScale, u_realTime);
    hdrStars += heroFlareStars(starUV + float2(4.1, 11.8), 4.6 * (u_starMode == 2 ? 0.68 : 1.0), clamp(0.83 + threshBias * 0.45, 0.55, 0.96), cssScale, u_realTime, anamorphic);

    float opticalDepth = clamp(dot(hdrAurora, float3(0.16, 0.16, 0.16)), 0.0, 0.55);
    hdrStars *= (1.0 - opticalDepth * 0.62) * u_starBoost;
  }

  // Return unbounded linear scene radiance. The host performs display mapping.
  float compositionDim = lerp(1.0, 0.76, saturate(swParam_composition * 0.4));
  fragColor = float4(max((hdrAurora + hdrStars) * u_camExposure * compositionDim, 0.0), 1.0);
}
