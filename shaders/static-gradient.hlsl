// @shaderwall encoding linear
// @shaderwall param enum layout 0 "Composition" "Channel ramps" "Two-colour"
// @shaderwall param color color_a .025 .055 .085 "First colour"
// @shaderwall param color color_b .20 .30 .42 "Second colour"
// @shaderwall param float direction 0 0 360 "Direction (degrees)"
// @shaderwall param float midpoint .5 .05 .95 "Midpoint"
// @shaderwall param float speed .075 0 .25 "Drift speed"
// @shaderwall param float contrast .85 0 1 "Contrast"
// @shaderwall preset "Default"
// @shaderwall preset "Deep ocean" layout 1 color_a .015 .04 .07 color_b .08 .34 .46 direction 75
// @shaderwall preset "Graphite" layout 1 color_a .015 .015 .02 color_b .25 .26 .30 direction 130 midpoint .65
// @shaderwall preset "Warm dusk" layout 1 color_a .03 .018 .04 color_b .44 .19 .09 direction 35
// A slow traveling gradient with a dark interval; colors are already linear.
void mainImage(out float4 c,float2 p){
 float2 uv=p/iResolution.xy;float t=iTime*swParam_speed;
 float angle=swParam_direction*.01745329252+.38*sin(t*.49);
 float2 dir=float2(cos(angle),sin(angle));
 float2 q=uv-.5;float f=dot(q,dir)/max(abs(dir.x)+abs(dir.y),1e-5);
 float wave=.5+.5*cos(6.2831853*(f+swParam_midpoint)-t);
 float crossWave=.5+.5*cos(6.2831853*dot(q,float2(-dir.y,dir.x))-t*.73);
 float envelope=lerp(.42+.58*wave,pow(wave,2.5),swParam_contrast);
 float3 mixWeight=float3(wave,crossWave,.5*(wave+crossWave));
 float3 rgb=lerp(swParam_color_a,swParam_color_b,mixWeight);
 if(swParam_layout==1)rgb=lerp(swParam_color_a,swParam_color_b,wave);
 c=float4(rgb*envelope,1);
}
