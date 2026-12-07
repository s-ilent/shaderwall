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
// A kinetic print: independently turning square modules. Quarter turns are
// exact, and the plate contracts just enough to stay within its own cell.
// Dark regions are negative space in the design, not lighting masks.
float hash21(float2 p){float3 q=frac(float3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return frac((q.x+q.y)*q.z);}
float mask(float d,float aa){return 1.0-smoothstep(-aa,aa,d);}
float2 rot(float2 p,float a){float s=sin(a),co=cos(a);return float2(co*p.x-s*p.y,s*p.x+co*p.y);}
void mainImage(out float4 c,float2 p){
 float2 q=(p-.5*iResolution.xy)/iResolution.y;float aspect=iResolution.x/iResolution.y,t=iTime*swParam_speed;
 float3 base=float3(.009,.011,.015),paper=float3(.34,.24,.115),accent=float3(.40,.095,.029),second=float3(.038,.16,.145);
 if(swParam_palette==1){base=float3(.006,.014,.022);paper=float3(.19,.31,.30);accent=float3(.046,.18,.30);second=float3(.31,.20,.064);}
 if(swParam_palette==2){base=float3(.015,.009,.020);paper=float3(.27,.19,.25);accent=float3(.31,.12,.17);second=float3(.078,.24,.17);}
 float tileSize=min(swParam_size,aspect*.23);
 // Shared translation gives edge-to-edge travel. Rotation phases are coherent
 // across diagonals with a small block-specific stagger.
 float2 g=q/tileSize+float2(8,8)+float2(t*.12,-t*.077);
 float2 id=floor(g),local=frac(g)-.5,block=floor(id*.5);
 float aa=max(1.0/(iResolution.y*tileSize),.001);
 float r=hash21(block+float2(7,11));
 float phase=t*.33+(id.x+id.y)*.135+r*.36;
 float stepIndex=floor(phase),u=frac(phase);
 float turn=smoothstep(.18,.78,u);
 float theta=(stepIndex+turn)*1.57079632679;
 float extent=abs(cos(theta))+abs(sin(theta));
 float2 v=rot(local,-theta)*extent/.965;
 float vaa=aa*extent/.965;
 float plate=mask(max(abs(v.x),abs(v.y))-.5,vaa);
 float2 uv=v+.5;
 float parity=frac((id.x+id.y)*.5)*2.0;
 if(hash21(id+float2(31,9))<.5)uv.x=1.0-uv.x;
 float ra=length(uv),rb=length(1.0-uv);
 float track=mask(min(abs(ra-.5),abs(rb-.5))-.084,vaa);
 float inner=mask(min(ra,rb)-.31,vaa);
 float disk=mask(length(v)-.26,vaa);
 float3 ink=lerp(second,accent,step(.5,r));
 float3 tile=base;
 if(r<.44){
   tile=lerp(tile,ink,inner*(.65+.35*parity));
   tile=lerp(tile,paper,track);
 }else if(r<.78){
   tile=lerp(tile,ink,disk);
   tile=lerp(tile,paper,mask(abs(v.x)-.045,vaa)*disk);
   tile=lerp(tile,paper,mask(abs(length(v)-.39)-.047,vaa));
 }else{
   float halfDisk=mask(length(float2(v.x,v.y+.5))-.44,vaa);
   tile=lerp(tile,ink,halfDisk);
   tile=lerp(tile,paper,track);
 }
 // No spotlights: contrast controls pigment density only.
 float3 rgb=lerp(base,tile,plate*swParam_contrast);
 c=float4(saturate(rgb*swParam_brightness),1);
}
