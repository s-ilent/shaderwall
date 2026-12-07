// @shaderwall encoding linear
// @shaderwall param float speed .12 0 .25 "Drift speed"
// @shaderwall param float spread 1 .45 1.65 "Spectral spread"
// @shaderwall param float size .76 .45 .95 "Composition size"
// @shaderwall param float brightness 1 .35 1.25 "Brightness"
// @shaderwall param enum palette 0 "Glass" "Spectral" "Glacier" "Copper"
// @shaderwall param float contrast .85 .15 1 "Contrast"
// @shaderwall preset "Spectral"
// @shaderwall preset "Glacier" palette 1 spread .65 brightness .85
// @shaderwall preset "Copper" palette 2 spread 1.2 speed .09
// @shaderwall preset "Nocturne" brightness .60 contrast 1 spread 1.3
// An abstract light field seen through moving angular glass facets, not a diagram.
float2 rotate2(float2 p,float a){float s=sin(a),co=cos(a);return float2(co*p.x-s*p.y,s*p.x+co*p.y);}
float3 spectrum(float x){
 return saturate(.5+.5*cos(6.2831853*(x+float3(0,.667,.333))));
}
float tri(float x){return abs(frac(x+.5)-.5)*2.0;}
float3 ribbon(float2 q,float t,float offset,float spread,float aa){
 float2 v=rotate2(q,.56+.38*sin(t*.57+offset));
 float phase=v.x*.90+v.y*.38+t*.29+offset;
 // Faceted rather than a sinusoidal ribbon: continuous piecewise-linear refraction.
 float ridge=v.y+.23*(tri(phase)-.5)+.32*sin(t*.73+offset*3.0);
 float width=.105+.085*spread;
 float u=ridge/max(width,aa);
 float edge=1.0-smoothstep(.48,1.0+aa/width,abs(u));
 float core=exp(-abs(u+.35)*8.0);
 float3 col=spectrum(.12+u*.28*spread+offset*.52+t*.06);
 float facets=.30+.70*smoothstep(.10,.82,tri(phase*2.1+v.y*.47));
 return col*(edge*.45+core*.38)*facets*exp(-dot(v*float2(.54,.75),v*float2(.54,.75))*.7);
}
void mainImage(out float4 c,float2 p){
 float aspect=iResolution.x/iResolution.y;
 float2 q=(p-.5*iResolution.xy)/max(iResolution.y,iResolution.x*.56);
 q/=swParam_size; float t=iTime*swParam_speed;
 q=rotate2(q,.30*sin(t*.31));q+=float2(.28*sin(t*.43),.25*cos(t*.37));
 float aa=max(1.0/max(iResolution.y,iResolution.x*.56)/swParam_size,.0001);
 float3 a=ribbon(q,t,0,swParam_spread,aa);
 float3 b=ribbon(rotate2(q,1.04),t,.34,swParam_spread,aa);
 float3 d=ribbon(rotate2(q,-.83),t,.71,swParam_spread,aa);
 float3 rgb=a+b*.75+d*.49;
 if(swParam_palette==1)rgb=lerp(rgb,rgb.brg*float3(.36,.85,1.15),.72);
 if(swParam_palette==2)rgb=lerp(rgb,rgb.grb*float3(1.3,.48,.19),.72);
 rgb=pow(max(rgb,float3(0,0,0)),float3(1.0+swParam_contrast*.85,1.0+swParam_contrast*.85,1.0+swParam_contrast*.85));
 rgb+=float3(.002,.003,.006)*(1.0-.8*swParam_contrast);
 c=float4(saturate(rgb*swParam_brightness),1);
}
