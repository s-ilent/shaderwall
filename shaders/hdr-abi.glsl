// @shaderwall hdr
void mainImage(out vec4 c, vec2 p){
    if(iDisplay.whiteNits!=200. || iDisplay.peakNits!=1000. || iDisplay.headroom!=5. || iDisplay.hdr!=1u || iDisplay.preview!=0u){c=vec4(0);return;}
    c = vec4(p.x < 2.0 ? 2.5 : 12.5, -0.25, p.y < 1.0 ? 0.5 : 1.0, 0.125);
}
