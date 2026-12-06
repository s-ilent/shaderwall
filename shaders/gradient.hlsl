// @shaderwall param enum layout 0 "Composition" "Channel ramps" "Two-colour"
// @shaderwall param color color_a 0 0 0 "First colour"
// @shaderwall param color color_b .1 .08 .12 "Second colour"
// @shaderwall param float direction 0 0 360 "Direction (degrees)"
// @shaderwall param float midpoint .5 .05 .95 "Midpoint"
// @shaderwall param float speed .2 0 1 "Animation speed"
// @shaderwall param float variation 1 0 1 "Wave variation"
// @shaderwall preset "Default"
// @shaderwall preset "Ocean" layout 1 color_a .005 .02 .04 color_b .025 .14 .22 direction 90 speed .12 variation .3
// @shaderwall preset "Ember" layout 1 color_a .025 .005 .02 color_b .20 .07 .03 direction 35 speed .1 variation .45
// @shaderwall preset "Still" speed 0 variation 0
float ramp(float2 uv, float angle, float midpoint) {
    float a=angle*0.01745329252;
    float2 dir=float2(cos(a),sin(a));
    float f=saturate(.5+dot(uv-.5,dir)/max(abs(dir.x)+abs(dir.y),1e-5));
    return f<midpoint ? .5*f/midpoint : .5+.5*(f-midpoint)/(1-midpoint);
}
void mainImage(out float4 c,float2 p) {
    float2 uv=p/iResolution.xy;
    float w=.5+.5*cos(iTime*swParam_speed+uv.x*6.2831853);
    w=lerp(.5,w,swParam_variation);
    float3 rgb=lerp(swLinearToSRGB(swParam_color_a),swLinearToSRGB(swParam_color_b),float3(uv.x,uv.y,w));
    if (swParam_layout==1) {
        float f=ramp(uv,swParam_direction,swParam_midpoint);
        f=saturate(f+(w-.5)*.4);
        rgb=lerp(swLinearToSRGB(swParam_color_a),swLinearToSRGB(swParam_color_b),f);
    }
    c=float4(rgb,1);
}
