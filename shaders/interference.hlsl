// @shaderwall encoding linear
// @shaderwall param float speed .055 0 .24 "Phase speed"
// @shaderwall param float density 1 .45 1.6 "Fringe density"
// @shaderwall param float separation .64 .24 1.1 "Source separation"
// @shaderwall param float brightness 1 .35 1.35 "Brightness"
// @shaderwall param enum palette 0 "Light" "Opal" "Cobalt" "Rose"
// @shaderwall preset "Opal"
// @shaderwall preset "Cobalt" palette 1 density 1.25 separation .82
// @shaderwall preset "Rose" palette 2 density .72 speed .025
// Filter each harmonic across the pixel footprint before reconstructing fringes.
float sinc(float x){return abs(x)<.0001?1.0:sin(x)/x;}
float harmonic(float phase,float order,float dx,float dy){return cos(phase*order)*sinc(dx*order*.5)*sinc(dy*order*.5);}
void mainImage(out float4 c,float2 p){
 float2 q=(p-.5*iResolution.xy)/iResolution.y;float aspect=iResolution.x/iResolution.y,t=iTime*swParam_speed;
 float2 v=q-float2(.10*min(aspect,1.7),.025);float angle=.34+.10*sin(t*.7),co=cos(angle),si=sin(angle);
 v=float2(v.x*co-v.y*si,v.x*si+v.y*co);float s=swParam_separation*min(1.0,aspect);
 float2 a=v-float2(-s*.5,.15),b=v-float2(s*.5,-.15);
 float r1=sqrt(dot(a,a)+.024),r2=sqrt(dot(b,b)+.024);
 float phi=(r1-r2)*37.0*swParam_density+t*1.6,carrier=(r1+r2)*8.0*swParam_density-t*.43;
 float dx=ddx(phi),dy=ddy(phi);
 float h1=harmonic(phi,1.0,dx,dy),h2=harmonic(phi,2.0,dx,dy),h3=harmonic(phi,3.0,dx,dy),h4=harmonic(phi,4.0,dx,dy);
 float band=saturate(.375+.50*h1+.125*h2);
 float core=saturate((35.0+56.0*h1+28.0*h2+8.0*h3+h4)/128.0);
 float3 bg=float3(.006,.011,.025),A=float3(.047,.26,.33),B=float3(.45,.25,.13),C=float3(.29,.21,.37);
 if(swParam_palette==1){bg=float3(.005,.009,.033);A=float3(.035,.15,.47);B=float3(.10,.48,.56);C=float3(.24,.16,.40);}
 if(swParam_palette==2){bg=float3(.023,.007,.019);A=float3(.26,.066,.28);B=float3(.60,.24,.16);C=float3(.31,.12,.38);}
 float blend=.5+.5*sin(carrier*.35+v.y*1.8);
 float3 pigment=lerp(lerp(A,C,.35+.35*cos(carrier*.23)),B,blend);
 float focus=exp(-dot(v*float2(.70,1.24),v*float2(.70,1.24))*1.15);
 float quiet=.43+.57*smoothstep(-aspect*.48,aspect*.18,q.x),envelope=.52+.48*cos(carrier*.78);
 float3 rgb=bg*(.72+.55*focus)+pigment*focus*quiet*(.035+band*(.10+.14*envelope)+core*.25);
 rgb+=lerp(pigment,float3(.49,.55,.61),.28)*core*core*focus*quiet*.065;
 c=float4(saturate(rgb*swParam_brightness),1);
}
