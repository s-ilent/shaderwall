// Resolution-only shader; no animated inputs.
void mainImage(out float4 c, float2 p) {
    float2 uv = p / iResolution.xy;
    c = float4(uv.x * 0.12, uv.y * 0.08, 0.04, 1.0);
}
