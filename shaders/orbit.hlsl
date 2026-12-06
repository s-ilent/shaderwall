// @shaderwall encoding linear
// @shaderwall param float speed .035 0 .2 "Rotation speed"
// @shaderwall param float size .29 .18 .38 "Planet radius"
// @shaderwall param float rings .8 0 1 "Ring opacity"
// @shaderwall param float brightness 1 .3 1.5 "Brightness"
// @shaderwall param enum palette 0 "Planet" "Ochre" "Glacier" "Violet"
// @shaderwall preset "Ochre"
// @shaderwall preset "Glacier" palette 1 rings .55 size .26
// @shaderwall preset "Violet" palette 2 brightness .8 rings 1
// Orbit: analytical sphere and inclined ring plane. No raymarch or textures.
float hash21(float2 p){float3 q=frac(float3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return frac((q.x+q.y)*q.z);}
float noise21(float2 p){float2 i=floor(p),f=frac(p);f=f*f*(3.0-2.0*f);return lerp(lerp(hash21(i),hash21(i+float2(1,0)),f.x),lerp(hash21(i+float2(0,1)),hash21(i+float2(1,1)),f.x),f.y);}
float band(float x,float a,float b,float aa){return smoothstep(a-aa,a+aa,x)*(1.0-smoothstep(b-aa,b+aa,x));}
void mainImage(out float4 c,float2 p){
    float2 uv=p/iResolution.xy,q=(p-.5*iResolution.xy)/iResolution.y;
    float2 center=float2(.16,-.015);float2 v=q-center;
    float R=swParam_size,aa=1.2/iResolution.y;
    float3 dark=float3(.072,.033,.018),light=float3(.61,.35,.16),ring=float3(.37,.24,.15),sky=float3(.007,.012,.026);
    if(swParam_palette==1){dark=float3(.018,.075,.11);light=float3(.31,.57,.65);ring=float3(.19,.36,.44);sky=float3(.006,.017,.028);}
    if(swParam_palette==2){dark=float3(.059,.025,.11);light=float3(.43,.25,.57);ring=float3(.34,.20,.43);sky=float3(.014,.008,.029);}
    float3 rgb=sky*(.55+.65*exp(-dot(q,q)*1.2));
    float2 starUV=q*87.0;float2 cell=floor(starUV);float h=hash21(cell);float2 off= float2(hash21(cell+float2(17,3)),hash21(cell+float2(11,53)))*.65+.175;
    float dist=length(frac(starUV)-off);float st=(1.0-smoothstep(.02,.12,dist))*step(.982,h);rgb+=st*.12;
    float2 u=float2(.951*v.x+.309*v.y,-.309*v.x+.951*v.y);
    float rr=length(float2(u.x,u.y/.30))/R;
    float ringAA=max(aa/R,.0015)/.30;
    float ringAlpha=(band(rr,1.22,1.49,ringAA)*.48+band(rr,1.54,1.91,ringAA)*.68+band(rr,1.96,2.07,ringAA)*.20)*swParam_rings;
    float phase=rr*74.0+2.0*sin(rr*19.0);
    float striation=.79+.21*sin(phase)*(1.0-smoothstep(1.0,3.14,fwidth(phase)));
    float3 sun=normalize(float3(-.72,.56,.62));
    float3 ringPoint=float3(v.x,v.y,-u.y*sqrt(1.0-.30*.30)/.30);
    float proj=dot(ringPoint,sun);
    float shadow=1.0-smoothstep(R-aa*2.0,R+aa*2.0,length(ringPoint-sun*proj));
    shadow*=1.0-step(0.0,proj);
    float3 ringRGB=ring*striation*(.74+.26*saturate(-u.x/R))*(1.0-.86*shadow);
    if(u.y>=0.0)rgb=lerp(rgb,ringRGB,ringAlpha);
    float d=length(v);float mask=1.0-smoothstep(R-aa,R+aa,d);
    if(d<R+aa){
        float2 a=v/R;float z=sqrt(max(0.0,1.0-dot(a,a)));float3 n=normalize(float3(a,z));
        float latitude=dot(n,normalize(float3(-.28,.9,.22)));
        float lon=atan2(n.x,n.z)+iTime*swParam_speed;
        float2 longitude=float2(cos(lon),sin(lon));
        float turbulence=noise21(longitude*3.7+latitude*float2(5.0,8.0));
        float phaseBands=latitude*24.0+2.1*turbulence+.5*sin(latitude*53.0);
        float bands=.5+.5*sin(phaseBands)*(1.0-smoothstep(1.0,3.14,(34.0*aa/R/max(z,.08))));
        float3 albedo=lerp(dark,light,saturate(.26+.52*bands+.22*turbulence));
        albedo*=.91+.14*noise21(longitude*12.0+latitude*float2(17.0,23.0));
        float illum=saturate(dot(n,sun));
        float3 ringNormal=normalize(float3(-.309*.954,.951*.954,.30));
        float denom=dot(sun,ringNormal);
        float along=-dot(n*R,ringNormal)/(abs(denom)<.001 ? .001 : denom);
        float shadowRadius=length(n*R+sun*along)/R;
        float ringShadow=step(0.0,along)*(band(shadowRadius,1.22,1.49,.025)*.45+band(shadowRadius,1.54,1.91,.025)*.65)*swParam_rings;
        illum*=1.0-ringShadow;
        float limb=pow(1.0-saturate(z),3.0);
        float3 surface=albedo*(.065+.935*illum)+light*limb*.13*illum;
        rgb=lerp(rgb,surface,mask);
    }
    if(u.y<0.0)rgb=lerp(rgb,ringRGB,ringAlpha);
    c=float4(rgb*swParam_brightness,1);
}
