// @shaderwall encoding linear
// @shaderwall param float speed .07 0 .25 "Pulp drift"
// @shaderwall param float grain .45 0 1 "Grain"
// @shaderwall param float textureScale 1 .45 2 "Texture scale"
// @shaderwall param float shading .65 0 1 "Tonal variation"
// @shaderwall param float brightness .85 .35 1.3 "Brightness"
// @shaderwall param enum palette 0 "Paper" "Ivory" "Graphite" "Sage"
// @shaderwall preset "Ivory"
// @shaderwall preset "Moonlight" palette 1 shading 1 brightness .7 speed .09
// @shaderwall preset "Graphite" palette 1 grain .55 shading .75
// @shaderwall preset "Sage" palette 2 grain .30 shading .65 speed .07 textureScale 1 brightness .85
// Flat dyed paper: advect pulp density and fibre coordinates together.
// No geometric folds, illumination mask, or time-dependent random noise.
float hash21(float2 p){
    float3 q=frac(float3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return frac((q.x+q.y)*q.z);
}
float fibre(float2 p){
    float2 i=floor(p),f=frac(p);f=f*f*(3.0-2.0*f);
    return lerp(lerp(hash21(i),hash21(i+float2(1,0)),f.x),lerp(hash21(i+float2(0,1)),hash21(i+float2(1,1)),f.x),f.y)-.5;
}
float filteredFibre(float2 p){
    float footprint=max(fwidth(p.x),fwidth(p.y));
    return fibre(p)*(1.0-smoothstep(.35,1.25,footprint));
}
void mainImage(out float4 c,float2 p){
    float2 q=(p-.5*iResolution.xy)/iResolution.y;
    float t=iTime*swParam_speed;
    float2 v=float2(q.x*.96-q.y*.28,q.x*.28+q.y*.96)*swParam_textureScale;
    // Uniform translation plus continuous shear, shared by all spatial scales.
    v+=float2(-t*.17,t*.065);
    v+=float2(.19*sin(v.y*3.7+t*.36),.14*sin(v.x*4.5-t*.25));
    float2 a=v*float2(63,220),b=v*float2(230,84)+float2(12,37);
    float2 fine=v*float2(365,145)+float2(61,9);
    float detail=.56*filteredFibre(a)+.30*filteredFibre(b)+.14*filteredFibre(fine);
    float pulp=.25*filteredFibre(v*5.0)+.50*filteredFibre(v*17.0+float2(2,11))+.25*filteredFibre(v*37.0+float2(37,23));
    // Coarse pigment distribution, warped by the same pulp coordinates.
    float2 marble=v+float2(.15*sin(v.y*9.0),.095*cos(v.x*11.0));
    float cloud=.5+.68*filteredFibre(marble*1.75)+.42*filteredFibre(marble*4.3+float2(13,7))+.20*filteredFibre(marble*10.7+float2(4,19));
    // Pigment settles into the fibrous structure, breaking the coarse dye edges.
    cloud+=pulp*.22+detail*.10;
    float dye=smoothstep(.23,.72,cloud);
    float rim=(1.0-smoothstep(.018,.063,abs(cloud-.49)))*.13;
    float3 base=float3(.25,.205,.143),shadow=float3(.027,.021,.015),mid=float3(.105,.074,.043);
    if(swParam_palette==1){base=float3(.095,.109,.13);shadow=float3(.006,.009,.014);mid=float3(.029,.036,.052);}
    if(swParam_palette==2){base=float3(.125,.192,.151);shadow=float3(.009,.025,.020);mid=float3(.038,.081,.063);}
    float3 pigment=lerp(lerp(shadow,mid,smoothstep(0.0,.52,dye)),base,smoothstep(.38,1.0,dye));
    float3 rgb=lerp(mid,pigment*(1.0-rim),.45+.55*swParam_shading);
    rgb*=1.0+swParam_grain*(detail*.64+pulp*.24);
    c=float4(saturate(rgb*swParam_brightness),1);
}
