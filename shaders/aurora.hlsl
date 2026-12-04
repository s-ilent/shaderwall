// Single pass, SDR-encoded RGB. No textures or external assets.
void mainImage(out float4 fragColor, float2 fragCoord) {
    float2 uv=fragCoord/iResolution.xy;
    float t=iTime*.075;
    float curve=.48+.15*sin(uv.x*5.0+t)+.07*sin(uv.x*9.0-t*.7);
    float d=(uv.y-curve)*4.5;
    float glow=exp(-d*d*4.0);
    float3 a=float3(.025,.085,.105),b=float3(.065,.025,.11);
    float blend=.5+.5*sin(uv.x*4.0+t*.6);
    fragColor=float4(lerp(a,b,blend)*glow,1);
}
