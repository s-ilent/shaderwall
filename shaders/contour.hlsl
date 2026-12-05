// @shaderwall encoding linear
// @shaderwall param float speed 0.065 0.02 0.6 "Animation speed"
// @shaderwall param float spacing 1.0 0.45 2.0 "Contour density"
// @shaderwall param float brightness 1.0 0.15 1.5 "Brightness"
// @shaderwall param color tint 1 1 1 "Colour tint"
// @shaderwall preset "Original"
// @shaderwall preset "Survey" spacing 1.55 brightness 0.85 tint 0.7 0.9 1
// @shaderwall preset "Copper" spacing 0.8 tint 1 0.74 0.42
// @shaderwall preset "Night" spacing 0.65 brightness 0.35 tint 0.65 0.85 1
// Contour — antialiased topographic isolines, without textures or feedback.
void mainImage(out float4 c, float2 p) {
    float2 uv=(p-.5*iResolution.xy)/iResolution.y;
    float t=iTime*swParam_speed;
    float2 q=uv*2.5;
    float h=sin(q.x*1.8+.7*sin(q.y*1.4+t))+cos(q.y*2.0-.7*sin(q.x*1.2-t));
    h+=.40*sin(q.x*2.7+q.y*2.5+t*.8)+.18*cos(q.x*5.2-q.y*3.7-t*.5);
    float z=h*(3.7*swParam_spacing);
    float d=abs(frac(z+.5)-.5);
    float aa=max(fwidth(z),.0001);
    float iso=(1.0-smoothstep(.018,.018+aa,d))*saturate(1.0-aa);
    float major=1.0-smoothstep(.014,.014+aa/4.0,abs(frac(z*.25+.5)-.5));
    float light=.5+.5*sin(h*1.6+.5);
    float3 base=float3(.003,.008,.012)+light*float3(.003,.012,.016);
    float3 ink=lerp(float3(.015,.16,.19),float3(.22,.14,.055),light*light);
    float3 rgb=base+ink*(iso*.5+major*.22);
    rgb*=.55+.45*exp(-dot(uv,uv)*1.2);
    c=float4(rgb*swParam_tint*swParam_brightness,1);
}
