// @shaderwall hdr
// @shaderwall param float speed 0.17 0.02 0.6 "Animation speed"
// @shaderwall param float width 1.0 0.5 3.0 "Trace width"
// @shaderwall param float brightness 1.0 0.15 1.5 "Brightness"
// @shaderwall param color tint 1 1 1 "Colour tint"
// @shaderwall preset "Original"
// @shaderwall preset "Amber" tint 1 0.85 0.22 brightness 0.85 width 1.4
// @shaderwall preset "Ice" tint 0.6 0.85 1 width 0.8
// @shaderwall preset "Night" speed 0.07 brightness 0.35 width 0.7
// Phosphor — three drifting oscilloscope traces with analytic glow.
float traceGlow(float d,float width) {
    return .72*exp(-abs(d)/max(width,.0001))+.085*exp(-abs(d)*38.0)+.022*exp(-abs(d)*9.0);
}
void mainImage(out float4 c, float2 p) {
    float2 uv=(p-.5*iResolution.xy)/iResolution.y;
    float t=iTime*swParam_speed, x=uv.x, y=uv.y;
    float a=x*9.0+t, b=x*17.0-t*.8;
    float y0=.19*sin(a+.8*sin(b*.29))+.03*sin(b);
    float y1=.13*sin(x*12.0-t*.62+.5*sin(x*5.0+t))-.16;
    float y2=.09*sin(x*7.0+t*.54)+.24;
    float w=max(.0015,1.25/iResolution.y)*swParam_width;
    float g0=1.71*cos(a+.8*sin(b*.29))+.51*cos(b);
    float d0=abs(y-y0)/sqrt(1.0+g0*g0);
    float g1=1.56*cos(x*12.0-t*.62+.5*sin(x*5.0+t));
    float d1=abs(y-y1)/sqrt(1.0+g1*g1);
    float g2=.63*cos(x*7.0+t*.54);
    float d2=abs(y-y2)/sqrt(1.0+g2*g2);
    float fade=exp(-dot(uv*float2(.9,1.8),uv*float2(.9,1.8)));
    float3 rgb=float3(.001,.004,.003)+fade*(traceGlow(d0,w)*float3(.08,1.45,.63)+traceGlow(d1,w)*float3(.025,.37,.28)+traceGlow(d2,w)*float3(.16,.47,.12));
    // White retains the original three-colour phosphor; other tints recolour luminance.
    if (any(swParam_tint != 1.0)) {
        const float3 weights=float3(.2126,.7152,.0722);
        rgb=dot(rgb,weights)*swParam_tint/max(dot(swParam_tint,weights),.25);
    }
    c=float4(rgb*swParam_brightness,1);
}
