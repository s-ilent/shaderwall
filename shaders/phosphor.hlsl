// @shaderwall hdr
// Phosphor — three drifting oscilloscope traces with analytic glow.
float traceGlow(float d,float width) {
    return .72*exp(-abs(d)/max(width,.0001))+.085*exp(-abs(d)*38.0)+.022*exp(-abs(d)*9.0);
}
void mainImage(out float4 c, float2 p) {
    float2 uv=(p-.5*iResolution.xy)/iResolution.y;
    float t=iTime*.17, x=uv.x, y=uv.y;
    float a=x*9.0+t, b=x*17.0-t*.8;
    float y0=.19*sin(a+.8*sin(b*.29))+.03*sin(b);
    float y1=.13*sin(x*12.0-t*.62+.5*sin(x*5.0+t))-.16;
    float y2=.09*sin(x*7.0+t*.54)+.24;
    float w=max(.0015,1.25/iResolution.y);
    float g0=1.71*cos(a+.8*sin(b*.29))+.51*cos(b);
    float d0=abs(y-y0)/sqrt(1.0+g0*g0);
    float g1=1.56*cos(x*12.0-t*.62+.5*sin(x*5.0+t));
    float d1=abs(y-y1)/sqrt(1.0+g1*g1);
    float g2=.63*cos(x*7.0+t*.54);
    float d2=abs(y-y2)/sqrt(1.0+g2*g2);
    float fade=exp(-dot(uv*float2(.9,1.8),uv*float2(.9,1.8)));
    float3 rgb=float3(.001,.004,.003)+fade*(traceGlow(d0,w)*float3(.08,1.45,.63)+traceGlow(d1,w)*float3(.025,.37,.28)+traceGlow(d2,w)*float3(.16,.47,.12));
    c=float4(rgb,1);
}
