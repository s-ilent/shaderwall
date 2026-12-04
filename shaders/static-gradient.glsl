// Resolution-only shader; no animated inputs.
void mainImage(out vec4 c, in vec2 p) {
    vec2 uv = p / iResolution.xy;
    c = vec4(uv.x * 0.12, uv.y * 0.08, 0.04, 1.0);
}
