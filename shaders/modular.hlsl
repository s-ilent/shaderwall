// @shaderwall encoding linear
// @shaderwall param float speed .08 0 .18 "Motion speed"
// @shaderwall param float size .24 .16 .36 "Module size"
// @shaderwall param float contrast .8 .25 1 "Contrast"
// @shaderwall param float brightness 1 .35 1.25 "Brightness"
// @shaderwall param enum palette 0 "Print colours" "Bauhaus" "Marine" "Mineral"
// @shaderwall preset "Bauhaus"
// @shaderwall preset "Marine" palette 1 size .28 contrast .7
// @shaderwall preset "Mineral" palette 2 size .2 speed .055
// @shaderwall preset "Afterhours" contrast 1 brightness .65 speed .1
// Quarter-circle tracks meet at shared tile-edge midpoints. Repeated 2x2
// blocks supply a coherent print composition instead of isolated fragments.
float hash21(float2 p){float3 q=frac(float3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return frac((q.x+q.y)*q.z);}
float mask(float d,float aa){return 1.0-smoothstep(-aa,aa,d);}
void mainImage(out float4 c,float2 p){
 float2 q=(p-.5*iResolution.xy)/iResolution.y;float aspect=iResolution.x/iResolution.y,t=iTime*swParam_speed;
 float3 base=float3(.018,.019,.021),paper=float3(.56,.46,.30),accent=float3(.63,.20,.065),second=float3(.075,.29,.26);
 if(swParam_palette==1){base=float3(.008,.023,.033);paper=float3(.31,.47,.46);accent=float3(.10,.34,.48);second=float3(.49,.34,.15);}
 if(swParam_palette==2){base=float3(.024,.019,.031);paper=float3(.45,.36,.42);accent=float3(.49,.24,.30);second=float3(.17,.39,.32);}
 float tileSize=min(swParam_size,aspect*.23);
 float2 drift=float2(.35*sin(t*.54),.25*cos(t*.47));
 float2 g=(q-drift)/tileSize+float2(8,8);
 float2 id=floor(g),uv=frac(g),block=floor(id*.5);float aa=1.0/iResolution.y/tileSize;
 float r=hash21(block+float2(7,11)),parity=frac((id.x+id.y)*.5)*2.0;
 if(hash21(id+float2(31,9))<.5)uv.x=1.0-uv.x;
 float radA=length(uv),radB=length(1.0-uv),arc=min(abs(radA-.5),abs(radB-.5));
 float width=.105+.025*sin(t);
 float track=mask(arc-width,aa);
 float3 panel=lerp(second,paper,smoothstep(.29,.76,r)),path=lerp(accent,paper,.18+.32*sin(g.x*.56+g.y*.83)*sin(g.x*.56+g.y*.83));
 float3 tile=lerp(base,panel,.22+.16*parity);
 float corner=mask(min(radA,radB)-.37,aa);
 if(r<.43)tile=lerp(tile,panel,corner*.85);
 if(r>.73)tile=lerp(tile,panel,1.0-corner);
 tile=lerp(tile,path,track);
 float2 blockUV=frac(g*.5)*2.0-1.0;
 float disk=mask(length(blockUV)-(.27+.035*sin(t*.8+r*6.283185)),aa);
 if(r>.43&&r<.73)tile=lerp(tile,paper,disk*.9);
 
 float quiet=.52+.48*smoothstep(-aspect*.42,aspect*.15,q.x);
 float illumination=pow(.5+.5*cos(g.x*.92+g.y*.63-t*1.15),3.0);
 float2 focus=q-float2(.42*aspect*sin(t*.31),.24*cos(t*.37));
 illumination*=exp(-dot(focus*float2(.9,1.35),focus*float2(.9,1.35))*2.0);
 float3 rgb=base*.18;
 rgb=lerp(base*.10,tile,swParam_contrast)*quiet*(.025+.975*illumination);
 c=float4(saturate(rgb*swParam_brightness),1);
}
