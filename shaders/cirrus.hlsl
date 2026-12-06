// @shaderwall encoding linear
// @shaderwall param float speed .045 .005 .15 "Drift speed"
// @shaderwall param float coverage .48 .28 .7 "Cloud coverage"
// @shaderwall param float scale 1 .6 2 "Cloud scale"
// @shaderwall param float brightness 1 .25 1.4 "Brightness"
// @shaderwall param enum palette 0 "Sky" "Dusk" "Blue hour" "Pale gold"
// @shaderwall param float sunOffset 0 -5 10 "Sun elevation offset"
// @shaderwall preset "Dusk"
// @shaderwall preset "Blue hour" palette 1 coverage .52 brightness .7
// @shaderwall preset "Pale gold" palette 2 coverage .42 scale .8
// Sky model: FAST (Fitted Analytic Sky and Twilight) by TheNuclearWolf,
// adapted from https://www.shadertoy.com/view/7XGGDG (MIT licensed).
// Fitted coefficients retained; the wallpaper port adds a perspective view
// direction and an artistic linear-SDR rolloff.
// Cirrus: layered, wind-sheared procedural cloud silhouettes. No raymarch.
float hash21(float2 p) {
    float3 q=frac(float3(p.xyx)*.1031);
    q+=dot(q,q.yzx+33.33);
    return frac((q.x+q.y)*q.z);
}
float noise21(float2 p) {
    float2 i=floor(p), f=frac(p);f=f*f*(3.0-2.0*f);
    return lerp(lerp(hash21(i),hash21(i+float2(1,0)),f.x),lerp(hash21(i+float2(0,1)),hash21(i+float2(1,1)),f.x),f.y);
}
float clouds(float2 p) {
    float n=0.0,a=.52;
    [unroll] for(int i=0;i<5;i++) {
        n+=a*noise21(p);
        p=float2(p.x*.88-p.y*.47,p.x*.47+p.y*.88)*2.04+float2(17.2,9.4);a*=.48;
    }
    return n;
}
// FAST — Fitted Analytic Sky and Twilight, by TheNuclearWolf.
// Source: https://www.shadertoy.com/view/7XGGDG
// MIT license, as stated in the supplied FAST_Skybox.shader.
// Adapted from the supplied Unity port; original fitted constants retained.
static const float PI = 3.14159265359;

// Scattering per meter
static const float3 RAYLEIGH       = float3(5.802e-6, 13.558e-6, 33.1e-6);
static const float3 OZONE          = float3(0.650e-6, 1.881e-6, 0.085e-6);
static const float  MIE_SCATTER    = 3.996e-6;
static const float  MIE_EXTINCTION = 4.44e-6;
static const float  MIE_G          = 0.8;

// Layer heights and air mass curve shapes
static const float RAYLEIGH_HEIGHT = 8000.0;
static const float RAYLEIGH_K      = 8.0e-4;
static const float MIE_HEIGHT      = 1200.0;
static const float MIE_K           = 1.2e-4;
static const float OZONE_COLUMN    = 15000.0;
static const float OZONE_K         = 0.0078;

// Fitted constants
// Try not to think about them too hard, they hurt
// 
// Twilight fade and tint
static const float A = 0.5178;
static const float B = 0.11575;
static const float C = -0.25244;
static const float D = 0.61539;
static const float E = -0.069529;
static const float F = -0.022207;
static const float G = 0.3201;
static const float H = 1225.0;
static const float I = 1503.2;
static const float J = 124360.0;
static const float K = 4.8709;

// Sun air mass near the horizon
static const float L = 0.66032;
static const float M = 0.0039793;
static const float N = 20.192;

// Earth shadow and the pink band above it
static const float O = 0.069179;
static const float P = 0.015505;
static const float Q = 0.0018812;
static const float R = 0.023835;
static const float S = 0.43425;
static const float T = 0.072108;
static const float U = 162650.0;

// Multiple scattering
static const float3 V = float3(0.053082, 0.058143, 0.085042);
static const float3 W = float3(0.0024572, 0.0014576, 0.0039399);
static const float  X = 1.196;
static const float  Y = 0.065588;
static const float  Z = 9009.4;
static const float  AA = 1.2543;

struct SkySun
{
    float3 direction;
    float2 flatDirection;
    float3 depth;
    float3 transmittance;
    float3 depthSlope;
    float  mieScale;
    float3 bounce;
    bool   twilight;
    float3 fadeBase;
    float  awayFade;
    float  highFade;
    float  heightFade;
    float  highTint;
    float  shadowRise;
    float  inverseShadowWidth;
    float  inverseBeltWidth;
    float  shadowRamp;
};


// Soft 0 to 1 step with long tails
float sigmoid(float x) 
{ 
    return 0.5 + 0.5 * x * rsqrt(1.0 + x * x); 
}

// How much air you look through compared to straight up, with the earths curve
float airMass(float mu, float k) 
{ 
    return 1.0 / (0.641433 * mu + sqrt(0.128567 * mu * mu + k)); 
}

float airMassSlope(float mu, float k)
{
    float root = sqrt(0.128567 * mu * mu + k);
    float mass = 1.0 / (0.641433 * mu + root);
    return (0.641433 + 0.128567 * mu / root) * mass * mass;
}

SkySun prepareSun(float3 sun)
{
    float sunUp = max(sun.y, 0.0);
    float depression = max(-sun.y, 0.0) * 28.2;

    SkySun s;
    s.direction = sun;
    s.flatDirection = sun.xz * rsqrt(max(dot(sun.xz, sun.xz), 1e-12));

    float rayleighK = RAYLEIGH_K * L;
    float mieK = MIE_K * L;
    s.depth = RAYLEIGH * RAYLEIGH_HEIGHT * airMass(sunUp, rayleighK) 
            + MIE_EXTINCTION * MIE_HEIGHT * airMass(sunUp, mieK) 
            + OZONE * OZONE_COLUMN * rsqrt(sunUp * sunUp + OZONE_K);
    s.transmittance = exp(-s.depth);
    s.depthSlope = (RAYLEIGH * RAYLEIGH_HEIGHT * airMassSlope(sunUp, rayleighK) 
                  + MIE_EXTINCTION * MIE_HEIGHT * airMassSlope(sunUp, mieK)) * M;
    s.mieScale = MIE_SCATTER * (1.0 - MIE_G * MIE_G) / (4.0 * PI) * exp(-K * depression);

    s.bounce = RAYLEIGH * (V * sunUp + W) * exp(-(float3(X + Y * depression, X + Y * depression, X + Y * depression) + RAYLEIGH * Z) * depression);

    s.twilight = sun.y < 0.0;
    s.awayFade = 0.5 * (C + D * depression) * depression;
    s.fadeBase = depression * (float3(A + B * depression, A + B * depression, A + B * depression) + RAYLEIGH * H + OZONE * J) + s.awayFade;
    s.highFade = E * depression;
    s.heightFade = (F + G * depression) * depression;
    s.highTint = I * depression;

    s.shadowRise = (O + P * depression) * depression;
    s.inverseShadowWidth = 1.0 / (Q + R * depression + 1e-4);
    s.inverseBeltWidth = 1.0 / T;
    s.shadowRamp = smoothstep(0.0, S, depression);
    return s;
}

float fastRatio(float d,float a,float b) {
    return abs(d)<.001 ? .5*(a+b) : (a-b)/d;
}
float3 atmosphere(float3 view, SkySun s)
{
    float viewMu = max(view.y, 0.0);
    float cosToSun = dot(view, s.direction);

    // Air mass along the view
    float viewRayleigh = RAYLEIGH_HEIGHT * airMass(viewMu, RAYLEIGH_K);
    float viewMie = MIE_HEIGHT * airMass(viewMu, MIE_K);
    float3 viewDepth = RAYLEIGH * viewRayleigh + MIE_EXTINCTION * viewMie;
    float3 viewTransmittance = exp(-viewDepth);

    // average sunlight along the view, blending from the sun's air amount to the view's
    float3 d = viewDepth - s.depth;
    // Componentwise stable divided difference, shared by HLSL and GLSL.
    float3 lit = float3(fastRatio(d.x,s.transmittance.x,viewTransmittance.x),
                        fastRatio(d.y,s.transmittance.y,viewTransmittance.y),
                        fastRatio(d.z,s.transmittance.z,viewTransmittance.z));

    // 1 toward the sun, -1 away, fading out straight up
    float horizontal = sqrt(max(1.0 - view.y * view.y, 1e-6));
    float cosAzimuth = clamp(dot(view.xz, s.flatDirection) / horizontal, -1.0, 1.0) * smoothstep(0.0, 0.3, horizontal);

    // Side reddens first
    lit *= exp(s.depthSlope * cosAzimuth / (1.0 + N * viewMu));

    float mieSpread = rsqrt(max(1.0 + MIE_G * MIE_G - 2.0 * MIE_G * cosToSun, 1e-6));
    float3 single = (RAYLEIGH * (3.0 / (16.0 * PI) * viewRayleigh * (1.0 + cosToSun * cosToSun)) 
                   + s.mieScale * (viewMie * mieSpread * mieSpread * mieSpread)) * lit;

    if (s.twilight)
    {
        // Earth shadow rising opposite the sun, with the pink band just above its edge
        float above = viewMu + s.shadowRise * cosAzimuth;
        float sunlit = sigmoid(above * s.inverseShadowWidth);
        float belt = sunlit * (1.0 - sigmoid(above * s.inverseBeltWidth));

        // Twilight fade and colour shifting
        float fade = viewMu * (s.highFade + cosAzimuth * s.heightFade) - cosAzimuth * s.awayFade;
        float3 depth = s.fadeBase + fade + RAYLEIGH * (s.highTint * viewMu + U * s.shadowRamp * belt);
        single *= exp(-depth) * (1.0 - s.shadowRamp * (1.0 - sunlit));
    }

    // Light that bounced more than once, a glow that levels off along long views
    float3 seen = viewDepth * AA;
    float3 multiple = s.bounce * viewRayleigh * (1.0 - exp(-seen)) / seen;

    return single + multiple;
}


// Fixed perspective camera; the horizon is shared by the sky and terrain.
float3 skyView(float2 q) {
    return normalize(float3(q.x, max(q.y+.18,0.0),1.05));
}
SkySun wallpaperSun(float elevation,float azimuth) {
    float e=elevation*PI/180.0;
    return prepareSun(float3(sin(azimuth)*cos(e),sin(e),cos(azimuth)*cos(e)));
}
// Artistic SDR exposure rolloff, not a replacement for the host transfer.
float3 skyExposure(float3 radiance,float gain) {
    float3 v=max(radiance*gain, float3(0,0,0));
    return v/(1.0+max(v.x,max(v.y,v.z)));
}
float sunDisk(float3 view, SkySun sun, float radius) {
    float angle=length(view-sun.direction);
    float aa=max(fwidth(angle),.0001);
    return (1.0-smoothstep(radius-aa,radius+aa,angle))*smoothstep(-.004,.004,sun.direction.y);
}

void mainImage(out float4 c,float2 p) {
    float2 q=(p-.5*iResolution.xy)/iResolution.y;
    float t=iTime*swParam_speed;
    float elevation=1.5, azimuth=-.31, gain=9.0;
    if(swParam_palette==1){elevation=-2.3;gain=115.0;azimuth=2.85;}
    if(swParam_palette==2){elevation=7.0;gain=6.0;azimuth=.34;}
    SkySun sun=wallpaperSun(elevation+swParam_sunOffset,azimuth);
    float3 view=normalize(float3(q.x,q.y+.59,1.05));
    float3 sky=skyExposure(atmosphere(view,sun),gain);
    if(swParam_palette==1)sky*=float3(.72,.88,1.18);
    // Perspective compression near the horizon, rather than a flat noise ceiling.
    float h=max(view.y,.075);
    float2 v=float2(view.x/h*.64,view.z/h*.45)*swParam_scale+float2(t*.36,-t*.09);
    v+=float2(.55*noise21(v*.68),.22*noise21(v*.68+float2(14,5)));
    float n=clouds(v);
    float threshold=1.0-swParam_coverage;
    float density=smoothstep(threshold-.10,threshold+.13,n);
    float2 lightOffset=normalize(float2(sun.direction.x,sun.direction.z)+float2(.001,.001))*.065;
    float lit=saturate(.48+9.5*(n-clouds(v+lightOffset)));
    float3 ambient=sky*.46+float3(.012,.016,.024);
    float3 direct=skyExposure(sun.transmittance,1.5)*(.42+.58*saturate(sun.direction.y*4.0+.4));
    direct*=exp(-max(-sun.direction.y,0.0)*22.0);
    float3 cloud=ambient+direct*(.14+.72*lit*lit);
    if(sun.direction.y<0.0)cloud=lerp(sky*.42,sky*.88+float3(.008,.012,.022),lit);
    float fade=smoothstep(.018,.18,view.y);
    float3 rgb=lerp(sky,cloud,density*fade*.90);
    float wisps=smoothstep(.52,.78,clouds(float2(q.x*2.8-t*.25,q.y*10.0+.8*sin(q.x*2.0))*swParam_scale));
    rgb=lerp(rgb,cloud,wisps*.13*smoothstep(.26,.58,view.y));
    rgb*=.91+.09*exp(-dot(q,q)*1.1);
    c=float4(rgb*swParam_brightness,1);
}
