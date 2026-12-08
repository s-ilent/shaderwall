// @shaderwall encoding linear
// @shaderwall param float speed .085 0 .16 "Drift speed"
// @shaderwall param float scale 1 .5 1.7 "Light scale"
// @shaderwall param float contrast .85 0 1 "Contrast"
// @shaderwall param float brightness 1 .25 1.4 "Brightness"
// @shaderwall param enum palette 0 "Light" "Lagoon" "Ember" "Lilac"
// @shaderwall preset "Lagoon"
// @shaderwall preset "Ember" palette 1 speed .065 contrast .85 brightness 1 scale 1
// @shaderwall preset "Lilac" palette 2 scale .75 contrast .55
// @shaderwall preset "Nocturne" contrast 1 brightness .65 scale 1.2
// Three broad drifting light lobes; no texture, noise or loops.
float lobe(float2 q,float2 center,float2 stretch){float2 v=(q-center)*stretch;return exp(-dot(v,v));}
void mainImage(out float4 c,float2 p){
    float2 uv=p/iResolution.xy;
    // Preserve near-16:9 framing without extreme stretching.
    float aspect=clamp(iResolution.x/iResolution.y, .55, 3.5);
    float rootAspect=sqrt(aspect);
    float2 q=(uv-float2(.56,.5))*float2(1.2*rootAspect,1.333333/rootAspect)*swParam_scale;
    q=float2(.96*q.x-.28*q.y,.28*q.x+.96*q.y);
    float t=iTime*swParam_speed;
    float a=lobe(q,float2(.48*sin(t*.83),.40*cos(t*.61)),float2(2.15,2.7));
    float b=lobe(q,float2(.57*cos(t*.43+2),.46*sin(t*.79+1)),float2(2.45,2.05));
    float d=lobe(q,float2(.55*sin(t*.37+4),.43*cos(t*.53+3)),float2(1.95,2.8));
    float3 base=float3(.006,.014,.024),A=float3(.014,.17,.19),B=float3(.046,.060,.19),C=float3(.030,.070,.075);
    if(swParam_palette==1){base=float3(.024,.009,.008);A=float3(.24,.075,.025);B=float3(.19,.028,.052);C=float3(.060,.035,.019);}
    if(swParam_palette==2){base=float3(.020,.012,.031);A=float3(.16,.09,.25);B=float3(.055,.085,.22);C=float3(.14,.065,.12);}
    float3 lit=(A*a+B*b+C*d)/(1.0+.12*(a+b+d));
    float quiet=.52+.48*smoothstep(.02,.82,uv.x);
    float3 rgb=base*lerp(.60,.075,swParam_contrast)+pow(max(lit,float3(0,0,0)),float3(1.0+.35*swParam_contrast,1.0+.35*swParam_contrast,1.0+.35*swParam_contrast))*quiet;
    c=float4(saturate(rgb*swParam_brightness),1);
}
