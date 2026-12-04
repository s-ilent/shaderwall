void mainImage(out vec4 c, in vec2 p) {
    vec2 q=p/iResolution.xy*16.;
    float f=sin(q.x)*sin(q.y);
    float w=max(fwidth(f),.00001);
    c=vec4(vec3(.1*smoothstep(-w,w,f)),1.);
}
