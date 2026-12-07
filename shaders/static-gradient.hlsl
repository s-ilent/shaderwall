// @shaderwall param enum layout 0 "Composition" "Channel ramps" "Two-colour"
// @shaderwall param color color_a 0 0 .04 "First colour"
// @shaderwall param color color_b .12 .08 .04 "Second colour"
// @shaderwall param float direction 0 0 360 "Direction (degrees)"
// @shaderwall param float midpoint .5 .05 .95 "Midpoint"
// @shaderwall preset "Default"
// @shaderwall preset "Deep ocean" layout 1 color_a .005 .02 .045 color_b .03 .13 .20 direction 75
// @shaderwall preset "Graphite" layout 1 color_a .02 .02 .025 color_b .13 .14 .16 direction 130 midpoint .65
// @shaderwall preset "Warm dusk" layout 1 color_a .025 .012 .035 color_b .18 .065 .035 direction 35
float ramp(float2 uv, float angle, float midpoint) {
    float a=angle*0.01745329252;
    float2 dir=float2(cos(a),sin(a));
    float f=saturate(.5+dot(uv-.5,dir)/max(abs(dir.x)+abs(dir.y),1e-5));
    return f<midpoint ? .5*f/midpoint : .5+.5*(f-midpoint)/(1-midpoint);
}
// Resolution and parameters only; no time or cursor inputs.
void mainImage(out float4 c,float2 p) {
    float2 uv=p/iResolution.xy;
    float3 rgb=lerp(swLinearToSRGB(swParam_color_a),swLinearToSRGB(swParam_color_b),float3(uv.x,uv.y,.5));
    if (swParam_layout==1) rgb=lerp(swLinearToSRGB(swParam_color_a),swLinearToSRGB(swParam_color_b),ramp(uv,swParam_direction,swParam_midpoint));
    c=float4(rgb,1);
}
