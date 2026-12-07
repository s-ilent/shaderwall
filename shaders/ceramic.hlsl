// @shaderwall encoding linear
// @shaderwall param float speed .026 0 .14 "Light drift"
// @shaderwall param float scale 1 .55 1.7 "Tile scale"
// @shaderwall param float glaze .70 0 1 "Glaze"
// @shaderwall param float brightness 1 .35 1.35 "Brightness"
// @shaderwall param enum palette 0 "Glaze colour" "Celadon" "Cobalt" "Ivory"
// @shaderwall preset "Celadon"
// @shaderwall preset "Cobalt" palette 1 glaze .88 scale .85
// @shaderwall preset "Ivory" palette 2 glaze .42 scale 1.2
float hash21(float2 p){float3 q=frac(float3(p.xyx)*.1031);q+=dot(q,q.yzx+33.33);return frac((q.x+q.y)*q.z);}
float noise2(float2 p){float2 i=floor(p),f=frac(p);f=f*f*(3.0-2.0*f);return lerp(lerp(hash21(i),hash21(i+float2(1,0)),f.x),lerp(hash21(i+float2(0,1)),hash21(i+float2(1,1)),f.x),f.y)-.5;}
// Staggered handmade glazed tiles, bevel normals and broad window reflections.
void mainImage(out float4 c,float2 p){
    float2 uv=p/iResolution.xy;
    float2 q=(p-.5*iResolution.xy)/iResolution.y*5.4*swParam_scale;
    q=float2(q.x*.985-q.y*.17365,q.x*.17365+q.y*.985)*float2(.85,1.0);
    q.x+=frac(floor(q.y)*.5);
    float2 cell=floor(q),f=frac(q)-.5;
    f+=.012*float2(noise2(q*4.0),noise2(q*4.0+float2(7,13)));
    float2 roundBox=abs(f)-float2(.425,.425);
    float dist=length(max(roundBox,float2(0,0)))+min(max(roundBox.x,roundBox.y),0.0)-.056;
    float aa=6.0*swParam_scale/iResolution.y;
    float mask=1.0-smoothstep(-aa,aa,dist);
    float depth=max(-dist,0.0);float bevel=exp(-depth*33.0);
    float2 outside=max(roundBox,float2(0,0));
    float2 direction=(length(outside)>.0001 ? outside/max(length(outside),.0001) : (roundBox.x>roundBox.y ? float2(1,0) : float2(0,1)))*sign(f);
    float ripple=noise2(q*7.0+float2(19,7));
    float3 n=normalize(float3(direction*bevel*.24+float2(ripple*.045,noise2(q*7.0+float2(3,59))*.045),1));
    float t=iTime*swParam_speed;
    float3 l=normalize(float3(-.55+.18*sin(t),.7,.85));
    float diffuse=.61+.39*saturate(dot(n,l));
    float3 reflected=reflect(float3(0,0,-1),n);
    // A rectangular area-light approximation on the reflected direction.
    float2 reflectedOffset=reflected.xy-l.xy*float2(.24,.18);
    float softbox=exp(-dot(reflectedOffset*float2(5.0,13.0),reflectedOffset*float2(5.0,13.0)));
    float rim=exp(-depth*48.0)*saturate(dot(direction,l.xy));
    float window=exp(-dot((uv-float2(.70+.09*sin(t*.8),.68))*float2(2.6,1.4),(uv-float2(.70+.09*sin(t*.8),.68))*float2(2.6,1.4)));
    float variation=hash21(cell)*.21+.90;
    float mottling=noise2(q*3.2)+.35*noise2(q*17.0)*(1.0-smoothstep(.25,1.1,17.0*aa));
    float3 base=float3(.085,.23,.19),glint=float3(.37,.53,.48),grout=float3(.020,.032,.030);
    if(swParam_palette==1){base=float3(.024,.081,.23);glint=float3(.31,.46,.70);grout=float3(.012,.018,.035);}
    if(swParam_palette==2){base=float3(.45,.39,.30);glint=float3(.65,.62,.54);grout=float3(.14,.115,.09);}
    float wash=.86+.14*sin((f.x+f.y)*4.0+hash21(cell+float2(7,21))*6.28);
    float pooling=exp(-depth*20.0);
    float3 rgb=base*diffuse*variation*wash*(1.0+.25*mottling)*(1.0-.24*pooling);
    rgb+=glint*swParam_glaze*(softbox*(.025+.22*window)+.08*rim);
    rgb=lerp(grout,rgb,mask);rgb*=.63+.37*smoothstep(.02,.85,uv.x);
    c=float4(saturate(rgb*swParam_brightness),1);
}
