// @shaderwall hdr
// @shaderwall param float speed 0.075 0 0.3 "Drift speed"
// @shaderwall param float width 1 0.35 2.5 "Ribbon width"
// @shaderwall param float curvature 1 0 1.8 "Ribbon curvature"
// @shaderwall param float intensity 1 0 3 "Ribbon intensity"
// @shaderwall param color color_a .025 .085 .105 "First colour"
// @shaderwall param color color_b .065 .025 .11 "Second colour"
// @shaderwall param float frequency 1 .5 2 "Wave frequency"
// @shaderwall param float radiance 1 0 64 "HDR radiance multiplier"
// @shaderwall preset "Default"
// @shaderwall preset "Boreal" color_a .014 .16 .085 color_b .025 .06 .18 width .8 curvature 1.4 speed .045
// @shaderwall preset "Dusk" color_a .16 .035 .07 color_b .07 .035 .16 width 1.7 speed .03 curvature .65
// @shaderwall preset "Still" speed 0 curvature .5 width 1.4
// Soft Ribbon. Preserve the original encoded-space colour interpolation and
// envelope, then decode to relative linear light. A separate radiance gain
// permits HDR highlights without changing the old control meanings. The host
// owns tone mapping and display encoding. No textures or external assets.
float3 ribbonLinear(float3 c) {
    c=max(c,0);
    return lerp(c/12.92,pow((c+.055)/1.055,2.4),step(.04045,c));
}
void mainImage(out float4 fragColor, float2 fragCoord) {
    float2 uv=fragCoord/iResolution.xy;
    float t=iTime*swParam_speed;
    float curve=.48+swParam_curvature*(.15*sin(uv.x*5.0*swParam_frequency+t)+.07*sin(uv.x*9.0*swParam_frequency-t*.7));
    float d=(uv.y-curve)*4.5/swParam_width;
    float glow=exp(-d*d*4.0);
    float3 a=swLinearToSRGB(swParam_color_a),b=swLinearToSRGB(swParam_color_b);
    float blend=.5+.5*sin(uv.x*4.0+t*.6);
    float3 encoded=lerp(a,b,blend)*glow*swParam_intensity;
    fragColor=float4(ribbonLinear(encoded)*swParam_radiance,1);
}
