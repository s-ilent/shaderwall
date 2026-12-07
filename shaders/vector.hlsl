// @shaderwall encoding linear
// @shaderwall param float speed .055 0 .22 "Travel speed"
// @shaderwall param float density 1 .6 1.6 "Grid density"
// @shaderwall param float terrain .65 0 1 "Terrain deformation"
// @shaderwall param float brightness 1 .35 1.35 "Brightness"
// @shaderwall param enum palette 0 "Atmosphere" "Midnight" "Ember" "Blueprint"
// @shaderwall preset "Midnight"
// @shaderwall preset "Ember" palette 1 speed .035 terrain .85
// @shaderwall preset "Blueprint" palette 2 density 1.25 terrain .3
// @shaderwall preset "Dusk" brightness .65 terrain .9 speed .08
// Integrate periodic stripes across their derivative footprint to reduce moire.
float stripeIntegral(float x,float w){return floor(x)*w+min(frac(x),w);}
float stripe(float f,float width){
 float a=max(fwidth(f),.0001),w=min(width,.45),x=f+w*.5;
 return saturate((stripeIntegral(x+a*.5,w)-stripeIntegral(x-a*.5,w))/a)*(1.0-smoothstep(.45,1.4,a));
}
float gridLine(float f,float pixels){return stripe(f,clamp(fwidth(f)*pixels,.001,.32));}
float ridge(float x,float t){return .028*sin(x*8.1+t*.17)+.016*sin(x*17.6-t*.11)+.009*cos(x*29.3+t*.08);}
void mainImage(out float4 c,float2 p){
 float2 q=(p-.5*iResolution.xy)/iResolution.y;float aspect=iResolution.x/iResolution.y,aa=1.0/iResolution.y,t=iTime*swParam_speed;
 float3 sky=float3(.005,.011,.031),fog=float3(.055,.12,.18),ink=float3(.08,.49,.52),sun=float3(.38,.62,.61);
 if(swParam_palette==1){sky=float3(.018,.006,.018);fog=float3(.15,.047,.035);ink=float3(.74,.27,.10);sun=float3(.82,.31,.105);}
 if(swParam_palette==2){sky=float3(.006,.017,.042);fog=float3(.043,.085,.19);ink=float3(.17,.46,.79);sun=float3(.38,.57,.83);}
 float horizon=.055,depth=max(horizon-q.y,0.0);
 float3 rgb=lerp(fog*.69,sky,smoothstep(0.0,.47,abs(q.y-horizon)));
 float2 sv=q-float2((.10+.26*sin(t*.61))*min(aspect,1.7),.205+.07*cos(t*.47));float sd=length(sv)-.148;
 float disk=1.0-smoothstep(-aa,aa,sd);
 float stripes=1.0-.64*stripe(sv.y*48.0,.23)*(1.0-smoothstep(-.04,.10,sv.y));
 rgb+=sun*.065*exp(-max(sd,0.0)*12.0);
 rgb=lerp(rgb,sun*(.16+.39*saturate(sv.y/.15+.5))*stripes,disk);
 float farRidge=horizon+.018+swParam_terrain*(.022+ridge(q.x*.66+.31,t));
 float nearRidge=horizon-.004+swParam_terrain*(.014+ridge(q.x+.12,t*.8));
 rgb=lerp(rgb,lerp(sky,fog,.48),1.0-smoothstep(farRidge-aa,farRidge+aa,q.y));
 rgb=lerp(rgb,lerp(sky,fog,.24),1.0-smoothstep(nearRidge-aa,nearRidge+aa,q.y));
 float swell=sin(q.x*7.1+t*.36)+.48*sin(q.x*12.0-t*.24+depth*8.0);
 float y=q.y+swParam_terrain*.062*swell*exp(-depth*3.8)*smoothstep(0.0,.19,depth);
 float z=.50/max(horizon-y,.004);
 float gx=(q.x-.065)*z*4.1*swParam_density,gz=(z*1.20-t)*swParam_density;
 float lx=gridLine(gx,.66),lz=gridLine(gz,.66),mx=gridLine(gx*.25,1.0),mz=gridLine(gz*.25,1.0);
 float fade=exp(-z*.105)*(.60+.40*smoothstep(-aspect*.42,aspect*.17,q.x));
 float floorMask=(1.0-smoothstep(horizon-aa,horizon+aa,y))*smoothstep(.012,.085,depth);
 float3 ground=lerp(sky*.16,fog*.24,exp(-depth*4.8));
 ground+=ink*fade*(max(lx,lz)*.38+max(mx,mz)*.21);
 rgb=lerp(rgb,ground,floorMask);rgb+=fog*.075*exp(-abs(q.y-horizon)*39.0);
 c=float4(saturate(rgb*swParam_brightness),1);
}
