// @shaderwall encoding linear
// @shaderwall param float speed 0.11 0.02 0.6 "Animation speed"
// @shaderwall param float folds 1.0 0.5 2.0 "Fold density"
// @shaderwall param float brightness 1.0 0.15 1.5 "Brightness"
// @shaderwall param color tint 1 1 1 "Colour tint"
// @shaderwall preset "Original"
// @shaderwall preset "Amber" speed 0.08 folds 0.8 tint 1 0.72 0.35
// @shaderwall preset "Glacier" speed 0.08 folds 1.3 tint 0.55 0.85 1
// @shaderwall preset "Night" speed 0.05 brightness 0.4 tint 0.65 0.8 1
// Silk — flowing folds of dark teal fabric with warm, grazing highlights.
void mainImage(out float4 c, float2 p) {
    float2 uv=(p-.5*iResolution.xy)/iResolution.y;
    float t=iTime*swParam_speed;
    float x=uv.x, y=uv.y;
    float f=y+.26*sin(x*2.5+t)+.085*sin(x*5.4-y*2.2-t*.7);
    float phase=f*(11.0*swParam_folds)+1.1*sin(x*2.1+t*.8);
    float s=sin(phase), k=cos(phase);
    float fold=.5+.5*s;
    float sheen=pow(max(0.0,k*.65+s*.35),7.0);
    float rim=pow(max(0.0,-k),16.0);
    float warm=.5+.5*sin(x*2.0-y*3.1+t*.6);
    float3 deep=float3(.004,.009,.018);
    float3 teal=float3(.028,.19,.20);
    float3 copper=float3(.35,.13,.055);
    float3 rgb=deep+lerp(teal,copper,warm*warm)*fold*fold*.56;
    rgb+=sheen*lerp(float3(.025,.10,.12),float3(.26,.10,.035),warm)*.65;
    rgb+=rim*float3(.014,.026,.033);
    rgb*=.35+.65*exp(-dot(uv*float2(.8,1.3),uv*float2(.8,1.3))*.9);
    c=float4(rgb*swParam_tint*swParam_brightness,1);
}
