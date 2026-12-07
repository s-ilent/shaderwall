// @shaderwall encoding linear
// @shaderwall param float speed .033 0 .15 "Light drift"
// @shaderwall param float scale 1 .55 1.7 "Flute scale"
// @shaderwall param float frost .4 0 1 "Frost"
// @shaderwall param float brightness 1 .35 1.35 "Brightness"
// @shaderwall param enum palette 0 "Glass" "Aqua" "Smoke" "Champagne"
// @shaderwall preset "Aqua"
// @shaderwall preset "Smoke" palette 1 frost .65 scale 1.25
// @shaderwall preset "Champagne" palette 2 frost .22 scale .8
// Fluted glass over an analytic light field. Single refractive interface,
// stylised thickness offset rather than a full optical path or sampled scene.
float3 background(float2 q,float t,float3 a,float3 b,float3 base,float frost){
    float2 v=(q-float2(.22+.13*sin(t),.26+.10*cos(t*.73)))*float2(1.65,2.2)/(1.0+.45*frost);
    float2 w=(q-float2(-.25+.12*cos(t*.62),-.28+.09*sin(t*.53)))*float2(1.25,2.1)/(1.0+.45*frost);
    return base+a*exp(-dot(v,v))+b*exp(-dot(w,w));
}
void mainImage(out float4 c,float2 p){
    float2 uv=p/iResolution.xy;
    float2 q=(p-.5*iResolution.xy)/iResolution.y;
    float t=iTime*swParam_speed;
    float u=(q.x+.055*sin(q.y*3.4))*12.0*swParam_scale;
    float theta=6.2831853*u;
    float coverage=1.0-smoothstep(.3,1.25,fwidth(u));
    float slope=.93*sin(theta)*coverage;
    float3 n=normalize(float3(slope,-.10*cos(q.y*3.4)*slope,1));
    float3 ray=refract(float3(0,0,-1),n,1.0/1.48);
    float2 shift=ray.xy/max(-ray.z,.25)*(.39-.13*swParam_frost);
    float3 a=float3(.12,.39,.43),b=float3(.044,.12,.27),base=float3(.009,.025,.034);
    if(swParam_palette==1){a=float3(.14,.18,.21);b=float3(.055,.075,.13);base=float3(.008,.012,.020);}
    if(swParam_palette==2){a=float3(.41,.27,.14);b=float3(.24,.092,.075);base=float3(.027,.019,.014);}
    float3 light=background(q+shift,t,a,b,base,swParam_frost);
    float f=.04+.96*pow(1.0-saturate(n.z),5.0);
    float3 r=reflect(float3(0,0,-1),n);
    float2 reflection=r.xy-float2(-.48+.13*sin(t*.8),.12);
    float2 panel=reflection*lerp(float2(7.5,3.0),float2(3.0,1.5),swParam_frost);
    float highlight=exp(-dot(panel,panel));
    float stripe=pow(.5+.5*cos(theta),12.0)*coverage;
    float3 rgb=light*(1.0-f)*(.84+.16*n.z)+float3(.30,.35,.40)*highlight*(.22+.12*swParam_frost)+base*f;
    rgb+=a*stripe*.065;
    rgb*=.56+.44*smoothstep(.03,.83,uv.x);
    c=float4(saturate(rgb*swParam_brightness),1);
}
