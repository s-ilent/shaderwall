// @shaderwall encoding linear
// @shaderwall param float speed .035 0 .16 "Light drift"
// @shaderwall param float scale 1 .55 1.7 "Fracture scale"
// @shaderwall param float polish .72 .15 1 "Polish"
// @shaderwall param float brightness 1 .35 1.35 "Brightness"
// @shaderwall param enum palette 0 "Stone" "Midnight" "Bronze" "Ash"
// @shaderwall preset "Midnight"
// @shaderwall preset "Bronze" palette 1 polish .58 scale .82
// @shaderwall preset "Ash" palette 2 polish .43 scale 1.25
float hash21(float2 p){float3 q=frac(float3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return frac((q.x+q.y)*q.z);}
// Irregular convex fracture cells with planar facets and a broad reflected environment.
float2 seed(float2 p){return .19+.62*float2(hash21(p),hash21(p+float2(43,17)));}
void mainImage(out float4 c,float2 p){
    float2 uv=p/iResolution.xy;
    float2 q=(p-.5*iResolution.xy)/iResolution.y*7.2*swParam_scale;
    q=float2(.94*q.x-.342*q.y,.342*q.x+.94*q.y);
    q+=.115*float2(sin(q.y*1.7+.4*sin(q.x*1.3)),sin(q.x*1.4));
    float2 ip=floor(q),f=frac(q),nearest=float2(0,0),second=float2(1,1),cell=ip;
    float d1=100.0,d2=100.0;
    [unroll] for(int y=-1;y<=1;y++){
        [unroll] for(int x=-1;x<=1;x++){
            float2 g=float2(x,y),r=g+seed(ip+g)-f;float d=dot(r,r);
            if(d<d1){d2=d1;second=nearest;d1=d;nearest=r;cell=ip+g;}
            else if(d<d2){d2=d;second=r;}
        }
    }
    float edge=(d2-d1)/(2.0*max(length(second-nearest),.001));
    float a=hash21(cell+float2(16,3)),b=hash21(cell+float2(2,61));
    float2 axis=float2(cos(a*6.2831853),sin(a*6.2831853));
    float aa=7.2*swParam_scale/iResolution.y;
    // Curved conchoidal fracture surfaces rather than split planar facets.
    float2 radial=-nearest-axis*(.56+.24*b);
    float rr=length(radial);
    float ripple=sin(rr*32.0+3.0*a)*(1.0-smoothstep(.4,1.5,32.0*aa));
    float2 slope=(float2(a,b)-.5)*.83+radial*.86+radial/max(rr,.04)*ripple*.064;
    float3 n=normalize(float3(slope,1.0));
    float t=iTime*swParam_speed;
    float3 l=normalize(float3(-.48+.22*sin(t),.58+.16*cos(t*.7),.78));
    float3 r=reflect(float3(0,0,-1),n);
    float broad=pow(saturate(dot(r,l)),lerp(5.0,18.0,swParam_polish));
    float2 window=(r.xy-l.xy)*float2(2.8,8.0);
    float gloss=exp(-dot(window,window))*swParam_polish;
    float diffuse=.35+.65*saturate(dot(n,l));
    float3 base=float3(.010,.015,.023),shine=float3(.17,.26,.38);
    if(swParam_palette==1){base=float3(.023,.014,.010);shine=float3(.37,.20,.085);}
    if(swParam_palette==2){base=float3(.026,.030,.034);shine=float3(.32,.39,.44);}
    float inclusion=smoothstep(.73,.97,b)*exp(-dot(nearest,nearest)*9.0);
    if(swParam_palette==2)base+=inclusion*.045;
    float seam=smoothstep(.014-aa,.014+aa,edge);
    float lip=exp(-max(edge-.021,0.0)*32.0)*seam;
    float striae=ripple;
    float3 rgb=(base*(.65+.70*b)*diffuse+shine*(.018+.33*broad+.60*gloss)*swParam_polish)*(1.0+.035*striae);
    rgb=lerp(base*.28,rgb,seam)+shine*lip*.045*diffuse;
    float quiet=.48+.52*smoothstep(.02,.83,uv.x);
    c=float4(saturate(rgb*quiet*swParam_brightness),1);
}
