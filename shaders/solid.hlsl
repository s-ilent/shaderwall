// Diagnostic: almost zero shader ALU. Isolates host/composition costs.
void mainImage(out float4 fragColor, float2 fragCoord) {
    fragColor=float4(.025,.045,.065,1);
}
