void mainImage(out vec4 c, in vec2 p) {
    vec2 uv=p/iResolution.xy;
    float w=0.5+0.5*cos(iTime*0.2+uv.x*6.2831853);
    c=vec4(uv.x*0.1,uv.y*0.08,w*0.12,1.0);
}
