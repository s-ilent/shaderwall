// @shaderwall hdr
// Linear Rec.709. 1.0 neutral = reference white. Dark OLED-friendly background.
// No tone mapping, sRGB encoding or PQ encoding is required.
void mainImage(out float4 c, float2 p) {
    float2 uv=p/iResolution.xy;
    float y=uv.y-.48-.13*sin(uv.x*5+iTime*.12);
    float ribbon=exp(-abs(y)*28);
    float fil=exp(-abs(y-.016*sin(uv.x*17-iTime*.17))*180);
    float3 rgb=float3(.002,.006,.012)+ribbon*float3(.015,.12,.19);
    rgb+=fil*float3(.2,2.0,1.1)*(.5+.5*sin(uv.x*8+iTime*.13));
    c=float4(rgb,1);
}
