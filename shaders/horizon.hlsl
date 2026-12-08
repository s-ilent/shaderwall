// @shaderwall encoding linear
// @shaderwall param float speed .018 0 .08 "Drift speed"
// @shaderwall param float relief 1 .45 1.5 "Mountain height"
// @shaderwall param float brightness 1 .3 1.4 "Brightness"
// @shaderwall param enum palette 0 "Atmosphere" "Evening" "Mist" "Indigo"
// @shaderwall param float sunOffset 0 -5 10 "Sun elevation offset"
// @shaderwall param float clouds .90 0 1 "Cloud cover"
// @shaderwall preset "Evening"
// @shaderwall preset "Mist" palette 1 relief .8
// @shaderwall preset "Indigo" palette 2 brightness .7 relief 1.2
// @shaderwall preset "Twilight" palette 0 sunOffset -4.0 brightness .65 clouds .45 speed .018 relief 1
// @shaderwall preset "Clear" clouds 0
// Sky model: FAST (Fitted Analytic Sky and Twilight) by TheNuclearWolf,
// adapted from https://www.shadertoy.com/view/7XGGDG (MIT licensed).
// Fitted coefficients retained; the wallpaper port adds a perspective view
// direction and an artistic linear-SDR rolloff.
// Horizon: six parallax mountain silhouettes, atmospheric perspective, soft sky.
float hash1(float x){return frac(sin(x*127.1+19.7)*43758.5453);}
float noise1(float x){float i=floor(x),f=frac(x);return lerp(hash1(i),hash1(i+1.0),f*f*(3.0-2.0*f));}
float ridge(float x){return .58*noise1(x)+.26*noise1(x*2.03+11.5)+.11*noise1(x*4.1+7.2)+.05*noise1(x*8.2+23.9);}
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

// Shape-first cumulus: projected elliptical density fields. Independent implementation
// inspired by the form-first approach of VarshaD's Ghibli Clouds (NXsGWB).
// No volume march or Worley noise. Compact fields fuse lobes and provide
// analytic gradients for painted light-facing shoulders and shaded undersides.
struct CloudSurface {
    float field;
    float2 slope;
};
void cloudCap(inout CloudSurface s,float2 p,float2 center,float2 radius,float z,float thick){
    float2 v=(p-center)/radius;
    float k=max(1.0-dot(v,v),0.0);
    // Compact polynomial metaball: smooth field and gradient vanish at the edge.
    // A projected depth field supplies softly fused internal lobe shading.
    float weight=k*k;
    float2 grad=-4.0*k*v/radius;
    s.field+=weight;
    s.slope+=(thick+z*.5)*grad;
}
CloudSurface cumulus(float2 p,float morph,float variant){
    CloudSurface s;s.field=0.0;s.slope=float2(0,0);
    // Low broad support, a rising tower on one side, smaller crowns and a
    // trailing shoulder. The irregular arrangement avoids a row of identical balls.
    cloudCap(s,p,float2(-.20,.018),float2(.188,.062),-.07,.10);
    cloudCap(s,p,float2(.015,.012),float2(.25,.070),-.06,.13);
    cloudCap(s,p,float2(.235,.017),float2(.14,.052),-.09,.08);
    cloudCap(s,p,float2(-.245,.064),float2(.115,.077),-.045,.105);
    cloudCap(s,p,float2(-.135,.119),float2(.142,.126),-.035,.15);
    cloudCap(s,p,float2(-.068+.065*variant,.211+.008*morph-.04*variant),float2(.092+.025*variant,.104),-.03,.11);
    cloudCap(s,p,float2(.051+.046*variant,.151+.04*variant),float2(.112,.132),-.015,.12);
    cloudCap(s,p,float2(.159,.086),float2(.119,.105),-.04,.11);
    cloudCap(s,p,float2(.281,.053),float2(.083,.066),-.035,.075);
    // Smaller front lobes break the large silhouette into shaded volumes.
    cloudCap(s,p,float2(-.155,.039),float2(.116,.071),.065,.105);
    cloudCap(s,p,float2(-.015,.078),float2(.135,.094),.05,.13);
    cloudCap(s,p,float2(.129,.025),float2(.143,.073),.05,.10);
    return s;
}
// FAST supplies the illumination spectrum for both clouds and sky. The two
// projected banks share neutral cloud material, with separate direct/ambient
// scattering and an approximate distance-dependent aerial perspective.
float3 cloudBank(float2 q,float t,float3 sky,float3 skyRadiance,SkySun sun,float gain,float3 grade,float strength){
    float3 rgb=sky;
    // A distant low bank, then a taller foreground bank. Empty margins at
    // the repeat seam keep drift continuous on wide and portrait displays.
    [unroll] for(int i=0;i<2;i++){
        float f=float(i),size=lerp(.52,.83,f);
        float x=frac((q.x-t*(.11+.035*f)-.49+f*1.04)/2.9+.5)*2.9-1.45;
        float2 p=float2(x,q.y-(.245-.155*f))/size;
        p.x*=1.0-2.0*(1.0-f);
        p.y*=lerp(1.45,1.0,f);
        if(abs(p.x)<.43 && p.y>-.09 && p.y<.34){
            CloudSurface s=cumulus(p,sin(t*.7+f*2.0),1.0-f);
            if(s.field>.10){
                float3 n=normalize(float3(-s.slope*.25,1.0));
                // Soft directional proxy for unresolved multiple scattering on the
                // visible billows; not a physical 3D normal or phase integral.
                float3 l=normalize(float3(sin(sun.direction.x*1.4)*(1.0-2.0*(1.0-f)),.75,.52));
                float diffuse=saturate(dot(n,l));
                float lower=smoothstep(-.02,.17,p.y);
                float lit=smoothstep(.08,.77,diffuse)*(.30+.70*lower);
                // One representative sunward sky sample plus the local sky radiance.
                // Desaturate slightly to approximate repeated scattering; retain
                // the environment's luminance and time-of-day hue.
                float3 overhead=atmosphere(normalize(float3(sun.flatDirection.x,.38,sun.flatDirection.y)),sun);
                float3 ambient=lerp(skyRadiance,overhead,.36);
                float lum=dot(ambient,float3(.2126,.7152,.0722));
                ambient=lerp(ambient,float3(lum,lum,lum),.18);
                float sunVisible=smoothstep(-.035,.028,sun.direction.y);
                float3 direct=sun.transmittance*(.23*sunVisible);
                float3 cloud=ambient*(.65+1.15*lit)+direct*(.08+.92*lit);
                // Effective optical depth for these two stylised layers. Aerial
                // scattering tends toward the same local sky as distance grows.
                float T=lerp(.72,.89,f);
                cloud=cloud*T+skyRadiance*(1.0-T);
                float3 pigment=skyExposure(cloud,gain)*grade;
                float coverage=smoothstep(.10,.19,s.field);
                // More distant bank is slightly less opaque and lower contrast.
                rgb=lerp(rgb,pigment,coverage*strength*(.81+.19*f));
            }
        }
    }
    return rgb;
}
void mainImage(out float4 c,float2 p){
    float2 q=(p-.5*iResolution.xy)/iResolution.y;
    float t=iTime*swParam_speed;
    float elevation=4.2,azimuth=.29,gain=8.5;
    float3 nearColor=float3(.007,.013,.023);
    if(swParam_palette==1){elevation=11.0;azimuth=-.24;gain=4.5;nearColor=float3(.016,.041,.05);}
    if(swParam_palette==2){elevation=-2.8;azimuth=2.65;gain=180.0;nearColor=float3(.004,.008,.022);}
    SkySun sun=wallpaperSun(elevation+swParam_sunOffset+ .45*sin(t*.5),azimuth+.12*sin(t*.7));
    float3 view=skyView(q);
    float3 skyRadiance=atmosphere(view,sun);
    float3 rgb=skyExposure(skyRadiance,gain);
    if(swParam_palette==2)rgb*=float3(.8,.86,1.14);
    float3 air=rgb;
    float3 disk=skyExposure(sun.transmittance,8.0);
    rgb=lerp(rgb,disk,sunDisk(view,sun,.014));
    if(swParam_clouds>0.0){
        float3 grade=float3(1,1,1);
        if(swParam_palette==2)grade=float3(.8,.86,1.14);
        rgb=cloudBank(q,t,rgb,skyRadiance,sun,gain,grade,swParam_clouds);
    }
    float aa=1.15/iResolution.y;
    // Far layers inherit horizon radiance; nearby slopes retain their own albedo.
    [unroll] for(int i=0;i<6;i++){
        float k=float(i)/5.0;
        float x=q.x*(1.7+k*2.0)+float(i)*13.42+iTime*swParam_speed*(.2+k*.8);
        float profile=-.12-.28*k+swParam_relief*(ridge(x)-.32)*(.20+k*.18);
        float shade=.87+.16*noise1(x*.58+6.7);
        float3 haze=air*.70+nearColor*.30;
        float3 ink=lerp(nearColor*shade,haze,exp(-3.7*k)*.88);
        // Fine grain and a restrained aerial edge, avoiding solid poster cutouts.
        float cover=1.0-smoothstep(profile-aa,profile+aa,q.y);
        rgb=lerp(rgb,ink,cover);
    }
    rgb*=.94+.06*exp(-dot(q,q));c=float4(saturate(rgb*swParam_brightness),1);
}
