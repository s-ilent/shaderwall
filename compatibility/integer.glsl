void mainImage(out vec4 c,in vec2 p){
    uvec2 q=uvec2(p); uint h=(q.x*1664525u+q.y*1013904223u)^uint(iFrame);
    h^=h>>16; h*=2246822519u;
    c=vec4(vec3(float(h&255u)/255.*.1),1.);
}
