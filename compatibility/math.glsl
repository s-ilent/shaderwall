// Original small shader fixture, exercises GLSL math and vector overloads.
void mainImage(out vec4 c, in vec2 p) {
    vec2 uv=p/iResolution.xy;
    mat2 m=mat2(cos(iTime),sin(iTime),-sin(iTime),cos(iTime));
    vec2 q=m*(uv-.5);
    float w=fract(dot(q,q)*7.0);
    c=vec4(mix(vec3(.02),vec3(.12,.06,.03),smoothstep(.1,.8,w)),1.);
}
