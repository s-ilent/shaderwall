// @shaderwall encoding linear
// @shaderwall param float speed .07 0 .25 "Light drift"
// @shaderwall param float grain .45 0 1 "Grain"
// @shaderwall param float textureScale 1 .45 2 "Texture scale"
// @shaderwall param float shading .50 0 1 "Lighting variation"
// @shaderwall param float brightness 1 .35 1.3 "Brightness"
// @shaderwall param enum palette 0 "Paper" "Ivory" "Graphite" "Sage"
// @shaderwall preset "Ivory"
// @shaderwall preset "Moonlight" palette 1 shading 1 brightness .7 speed .09
// @shaderwall preset "Graphite" palette 1 grain .55 shading .75
// @shaderwall preset "Sage" palette 2 grain .30 shading .40
// Band-limited paper fibres with slowly moving grazing illumination.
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
    float2 uv=p/iResolution.xy;
    float2 v=float2(q.x*.96-q.y*.28,q.x*.28+q.y*.96)*swParam_textureScale;
    float2 a=v*float2(63,220),b=v*float2(230,84)+float2(12,37);
    float2 fine=v*float2(365,145)+float2(61,9);
    float detail=.56*filteredFibre(a)+.30*filteredFibre(b)+.14*filteredFibre(fine);
    float pulp=.25*filteredFibre(v*5.0)+.50*filteredFibre(v*17.0+float2(2,11))+.25*filteredFibre(v*37.0+float2(37,23));
    float3 base=float3(.44,.39,.30),shadow=float3(.32,.25,.18);
    if(swParam_palette==1){base=float3(.035,.040,.046);shadow=float3(.017,.021,.027);}
    if(swParam_palette==2){base=float3(.18,.24,.20);shadow=float3(.095,.14,.105);}
    float t=iTime*swParam_speed;
    float2 center=float2(.5+.43*sin(t*.71),.5+.40*cos(t*.53));
    float2 lightOffset=(uv-center)*float2(2.6,2.1);
    float light=exp(-dot(lightOffset,lightOffset)*1.25);
    float3 rgb=lerp(shadow*.025,base*.46,light);
    // Shading controls the depth of the grazing light, not whether it moves.
    rgb*=lerp(.34+.66*light,.12+.88*light,swParam_shading);
    rgb*=1.0+swParam_grain*(detail*.25+pulp*.085);
    c=float4(saturate(rgb*swParam_brightness),1);
}
