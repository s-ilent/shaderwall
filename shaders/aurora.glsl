// Slow, dark procedural aurora. No textures or buffers required.
void mainImage(out vec4 fragColor, in vec2 fragCoord)
{
    vec2 uv = (fragCoord - 0.5 * iResolution.xy) / iResolution.y;
    float t = iTime * 0.075;
    vec3 col = vec3(0.003, 0.006, 0.011);
    for (int i = 0; i < 3; ++i) {
        float k = float(i);
        float x = uv.x + 0.18 * sin(t * 0.7 + k * 2.0);
        float y = uv.y + 0.16 * sin(t * 0.5 + k * 2.1);
        float wave = 0.14 * sin(x * 3.0 + t + k * 1.7)
                   + 0.06 * sin(x * 6.0 - t * 0.8 + k);
        float d = abs(y - wave);
        float ribbon = exp(-d * (12.0 + k * 3.0));
        float fade = 0.5 + 0.5 * sin(x * 1.4 + t * 0.6 + k);
        vec3 tint = mix(vec3(0.015, 0.17, 0.13),
                        vec3(0.055, 0.065, 0.23),
                        0.5 + 0.5 * sin(t + k * 2.0));
        col += tint * ribbon * fade * 0.45;
    }
    fragColor = vec4(col, 1.0);
}
