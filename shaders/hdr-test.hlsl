// Short-duration HDR visual test, not calibration. Five small squares.
// Nominal neutral values: 40, 80, 200, 400 and 1000 nits.
void mainImage(out float4 c,float2 p){
    float2 uv=p/iResolution.xy;
    float3 rgb=float3(.005,.005,.005);
    float values[5]={.5,1,2.5,5,12.5};
    for(int i=0;i<5;++i){
        float2 q=uv-float2(.14+.18*i,.5);
        q.x*=iResolution.x/iResolution.y;
        if(max(abs(q.x),abs(q.y))<.035)rgb=values[i].xxx;
    }
    c=float4(rgb,1);
}
