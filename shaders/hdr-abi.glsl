void mainImage(out vec4 c, vec2 p){
    c = vec4(p.x < 2.0 ? 2.5 : 12.5, -0.25, p.y < 1.0 ? 0.5 : 1.0, 0.125);
}
