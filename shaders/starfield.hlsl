// @shaderwall encoding linear
// @shaderwall param float speed .018 0 .10 "Drift speed"
// @shaderwall param float density .65 .2 1 "Star density"
// @shaderwall param float haze .45 0 1 "Milky Way haze"
// @shaderwall param float brightness 1 .25 1.4 "Brightness"
// @shaderwall param enum palette 0 "Night" "Deep blue" "Warm dust" "Monochrome"
// @shaderwall preset "Deep blue"
// @shaderwall preset "Warm dust" palette 1 haze .65 density .50
// @shaderwall preset "Monochrome" palette 2 haze .20 density .80
float hash21(float2 p){float3 q=frac(float3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return frac((q.x+q.y)*q.z);}
// Stars are contained within their cells. The Gaussian is widened and scaled
// by the footprint, so unresolved stars do not grow brighter at lower resolution.
float3 stars(float2 p,float footprint,float density){
    float2 cell=floor(p), f=frac(p);
    float h=hash21(cell), a=hash21(cell+float2(19,7)), b=hash21(cell+float2(7,53));
    float2 d=f-lerp(float2(.29,.29),float2(.71,.71),float2(a,b));
    float r=lerp(.014,.060,a*a*a), v=r*r+footprint*footprint*(1.0/12.0);
    float energy=r*r/v;
    float core=exp(-dot(d,d)*.5/v)*energy;
    float taper=1.0-smoothstep(.19,.27,length(d));
    float visible=step(h,density);
    float3 tint=lerp(float3(.68,.80,1),float3(1,.79,.58),b);
    float3 starLight=tint*core*taper*visible*(.08+.70*b*b*b);
    // Fade to approximate ensemble mean when cells become unresolved.
    return lerp(starLight,float3(.0012,.0012,.0012)*density,smoothstep(.22,.55,footprint));
}
void mainImage(out float4 c,float2 p){
    float2 q=(p-.5*iResolution.xy)/iResolution.y;
    float2 uv=p/iResolution.xy;float t=iTime*swParam_speed;
    float2 v=q+float2(t*.022,t*.008);
    float band=v.y-.43*v.x-.10*sin(v.x*2.4);
    float ridge=exp(-band*band*11.0);
    float lane=band-.06*sin(v.x*8.3+.7)-.035*sin(v.x*17.0);
    float mottling=.68+.20*cos(v.x*5.0+v.y*2.0)+.12*sin(v.x*12.3-v.y*7.1);
    float dust=ridge*mottling*(1.0-.50*exp(-lane*lane*230.0));
    float3 bg=float3(.003,.006,.014),cloud=float3(.025,.040,.079);
    if(swParam_palette==1){bg=float3(.012,.006,.008);cloud=float3(.085,.037,.023);}
    if(swParam_palette==2){bg=float3(.006,.006,.006);cloud=float3(.044,.044,.044);}
    float3 st=stars(v*42.0,42.0/iResolution.y,swParam_density*(.35+.18*ridge))*.75;
    st+=stars((q+float2(t*.041,-t*.012))*23.0+float2(6,19),23.0/iResolution.y,swParam_density*.25)*.95;
    if(swParam_palette==2)st=float3(dot(st,float3(.2126,.7152,.0722)),dot(st,float3(.2126,.7152,.0722)),dot(st,float3(.2126,.7152,.0722)));
    float quiet=.62+.38*smoothstep(.06,.78,uv.x);
    c=float4(saturate((bg+cloud*dust*swParam_haze+st*quiet)*swParam_brightness),1);
}
