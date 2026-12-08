// @shaderwall encoding linear
// @shaderwall param float phase .735 0 1 "Start time (day fraction)"
// @shaderwall param float period 20 1 120 "Day length (minutes)"
// @shaderwall param bool animate true "Advance day cycle"
// @shaderwall param float brightness 1 .3 1.4 "Brightness"
// @shaderwall param bool stars true "Night stars"
// @shaderwall preset "Sunset" phase .735 period 20 animate true brightness 1 stars true
// @shaderwall preset "Daylight" phase .50 animate false brightness .80
// @shaderwall preset "Night" phase .0 animate false
// A stylised local sky, not an astronomical clock. 0=midnight, .25=dawn,
// .5=noon, .75=sunset. FAST atmosphere with a continuous night transition.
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



float hash21(float2 p){float3 q=frac(float3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return frac((q.x+q.y)*q.z);}
float nightStars(float3 view,float phase){
    float2 uv=float2(atan2(view.x,view.z),asin(clamp(view.y,0.0,1.0)));
    float2 p=uv*68.0+float2(3.0*sin(phase*2.0*PI),1.2*cos(phase*2.0*PI)),cell=floor(p),f=frac(p);
    float a=hash21(cell),b=hash21(cell+float2(3,15)),h=hash21(cell+float2(11,5));
    float2 d=f-lerp(float2(.30,.30),float2(.70,.70),float2(a,b));
    float footprint=max(length(ddx(p)),length(ddy(p)));
    float r=.028+.029*b*b,v=r*r+footprint*footprint*.085;
    return step(h,.26)*exp(-dot(d,d)*.5/v)*r*r/v*(1.0-smoothstep(.19,.27,length(d)))*(.10+.40*b*b);
}
void mainImage(out float4 c,float2 p){
    float2 q=(p-.5*iResolution.xy)/iResolution.y;
    float phase=frac(swParam_phase+(swParam_animate!=0 ? iTime/(60.0*swParam_period) : 0.0));
    float day=-cos(phase*2.0*PI);
    float elevation=day*.75,azimuth=-.30*cos(phase*2.0*PI)+.48*sin(phase*2.0*PI);
    // FAST's fitted twilight model is used down to ~11 degrees below the horizon;
    // fade into a separate night sky rather than extrapolate to deep night.
    float e=max(elevation,-.19);
    SkySun sun=prepareSun(float3(sin(azimuth)*cos(e),sin(e),cos(azimuth)*cos(e)));
    float3 view=normalize(float3(q.x,q.y+.54,1.15));
    float gain=lerp(48.0,6.2,smoothstep(-.12,.38,e));
    float3 radiance=max(atmosphere(view,sun)*gain,float3(0,0,0));
    float angle=length(view-sun.direction),aa=max(fwidth(angle),.0001);
    float disk=(1.0-smoothstep(max(.014-aa,0.0),.014+aa,angle))*smoothstep(-.004,.012,elevation);
    // Composite the solar disk before the shared artistic rolloff.
    float3 solar=max(sun.transmittance,sun.transmittance.x*float3(1.0,.88,.55));
    radiance+=disk*(solar*80.0+float3(.55,.48,.30));
    float3 sky=radiance/(1.0+max(radiance.x,max(radiance.y,radiance.z)));
    float night=1.0-smoothstep(-.25,-.095,elevation);
    float horizon=exp(-max(view.y,0.0)*5.0);
    float3 dark=float3(.003,.006,.015)+float3(.012,.020,.034)*horizon;
    float band=dot(view,normalize(float3(.45,.65,-.6)))+.12*sin(phase*2.0*PI);
    dark+=float3(.002,.003,.006)*exp(-band*band*24.0)*smoothstep(.02,.25,view.y);
    if(swParam_stars!=0 && night>0.0)dark+=nightStars(view,phase)*smoothstep(.015,.14,view.y)*float3(.82,.90,1);
    sky=lerp(sky,dark,night);
    c=float4(saturate(sky*swParam_brightness),1);
}
