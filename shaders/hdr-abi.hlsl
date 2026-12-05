// @shaderwall hdr
void mainImage(out float4 c,float2 p){
    if(iDisplay.whiteNits!=200 || iDisplay.peakNits!=1000 || iDisplay.headroom!=5 || iDisplay.hdr!=1 || iDisplay.preview!=0){c=0;return;}
    c=float4(p.x<2.0?2.5:12.5,-0.25,p.y<1.0?0.5:1.0,0.125);
}
