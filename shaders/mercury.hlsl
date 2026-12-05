// @shaderwall hdr
// Mercury — analytical heightfield normals and softbox reflections.
// Linear Rec.709; the host owns tone/gamut mapping and output encoding.
void mainImage(out float4 c, float2 p) {
    float2 uv=(p-.5*iResolution.xy)/iResolution.y;
    float t=iTime*.15;
    float a=dot(uv,float2(5.4,2.1))+t;
    float b=dot(uv,float2(-3.5,6.2))-.76*t;
    float d=dot(uv,float2(11.1,-4.8))+1.3*t;
    float f=a+.6*sin(b);
    float2 g=.105*cos(f)*(float2(5.4,2.1)+.6*cos(b)*float2(-3.5,6.2));
    g+=.075*cos(b)*float2(-3.5,6.2)+.019*cos(d)*float2(11.1,-4.8);
    float3 N=normalize(float3(-g.x,-g.y,1));
    float3 V=normalize(float3(-uv.x*.22,-uv.y*.22,1));
    float3 R=reflect(-V,N);
    float sy=(R.y-.32)*3.4, sx=(R.x+.48)*8.0;
    float softbox=exp(-sy*sy)*smoothstep(-.9,-.55,R.x)*(1.0-smoothstep(.5,.9,R.x));
    float strip=exp(-sx*sx)*smoothstep(-.35,.1,R.y);
    float horizon=exp(-abs(R.y+.25)*7.0);
    float fresnel=pow(1.0-saturate(dot(N,V)),3.0);
    float3 rgb=float3(.008,.012,.019)+softbox*float3(.67,.83,1.0)*1.15;
    rgb+=strip*float3(1.32,.75,.34)+horizon*float3(.035,.085,.13);
    rgb*=.5+.5*saturate(R.z)+.12*fresnel;
    rgb*=.5+.5*exp(-dot(uv,uv)*.85);
    c=float4(rgb,1);
}
