// @shaderwall encoding linear
// @shaderwall param float speed .026 0 .14 "Reflection drift"
// @shaderwall param float grain .65 0 1 "Machining grain"
// @shaderwall param float polish .65 .15 1 "Polish"
// @shaderwall param float brightness 1 .35 1.35 "Brightness"
// @shaderwall param enum palette 0 "Alloy" "Titanium" "Copper" "Black nickel"
// @shaderwall preset "Titanium"
// @shaderwall preset "Copper" palette 1 grain .82 polish .48
// @shaderwall preset "Black nickel" palette 2 polish .87 grain .45
float hash21(float2 p){float3 q=frac(float3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return frac((q.x+q.y)*q.z);}
float noise2(float2 p){float2 i=floor(p),f=frac(p);f=f*f*(3.0-2.0*f);return lerp(lerp(hash21(i),hash21(i+float2(1,0)),f.x),lerp(hash21(i+float2(0,1)),hash21(i+float2(1,1)),f.x),f.y)-.5;}
float filtered(float2 p){return noise2(p)*(1.0-smoothstep(.35,1.35,max(fwidth(p.x),fwidth(p.y))));}
// Analytic anisotropic reflection from a circularly brushed metal plate.
void mainImage(out float4 c,float2 p){
    float2 uv=p/iResolution.xy;
    float2 q=(p-iResolution.xy*float2(.65,.45))/iResolution.y;
    float radius=length(q);float2 axis=q/max(radius,.001);
    float t=iTime*swParam_speed;
    float2 light=float2(cos(t*.45+.9),sin(t*.45+.9));
    float alignment=dot(axis,light);
    float streak=pow(abs(alignment),lerp(2.3,7.0,swParam_polish));
    float dark=pow(abs(dot(axis,float2(-light.y,light.x))),3.0);
    float center=smoothstep(.006,.075,radius);streak=lerp(.42,streak,center);dark*=center;
    float2 ringCoord=float2(radius*230.0,dot(q,float2(.6,.8))*5.0);
    float groove=filtered(ringCoord)+.45*filtered(ringCoord*float2(2.17,1.4)+float2(13,41));
    float toolMarks=filtered(float2(radius*61.0,4.1))*.5;
    float broad=exp(-2.7*dot(q-float2(.22,.28),q-float2(.22,.28)));
    float3 alloy=float3(.47,.52,.57),shade=float3(.023,.030,.041);
    if(swParam_palette==1){alloy=float3(.52,.22,.105);shade=float3(.039,.017,.011);}
    if(swParam_palette==2){alloy=float3(.17,.21,.26);shade=float3(.008,.011,.017);}
    float secondary=pow(abs(dot(axis,float2(light.x*.8-light.y*.6,light.x*.6+light.y*.8))),5.0)*center;
    float spec=(.13+.57*streak+.08*secondary+.19*broad)*(1.0-.22*dark);
    float3 rgb=shade+alloy*spec*(.54+.46*swParam_polish);
    rgb*=1.0+swParam_grain*(.29*groove+.10*toolMarks);
    rgb*=.57+.43*smoothstep(0.0,.84,uv.x);
    c=float4(saturate(rgb*swParam_brightness),1);
}
