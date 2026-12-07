// @shaderwall hdr
// @shaderwall param float speed 1 0 3 "Drift speed"
// @shaderwall param float width 1 .4 2.5 "Ribbon width"
// @shaderwall param float curvature 1 0 1.8 "Ribbon curvature"
// @shaderwall param float filament 1 0 2 "Filament strength"
// @shaderwall param float radiance 2 0 6 "Light radiance"
// @shaderwall param color ribbon_color .128354 .381092 .473121 "Ribbon colour"
// @shaderwall param color filament_color .34919 1 .767376 "Filament colour"
// @shaderwall preset "Default"
// @shaderwall preset "Polar" ribbon_color .148318 .381092 .288278 filament_color .423366 1 .627012 radiance 2.8 curvature 1.4 speed .6
// @shaderwall preset "Violet" ribbon_color .306752 .165132 .473121 filament_color .829463 .506069 1 radiance 2.4 width 1.5 speed .5
// @shaderwall preset "Still" speed 0 filament .6 width 1.6
// Linear Rec.709. 1.0 neutral = reference white. Dark OLED-friendly background.
// No tone mapping, sRGB encoding or PQ encoding is required.
// Colours are stored as sRGB metadata by the colour parameter ABI, so decode
// them back to linear before the linear-light artwork and radiance multiply.
void mainImage(out float4 c, float2 p) {
    float2 uv=p/iResolution.xy;
    float y=uv.y-.48-.13*swParam_curvature*sin(uv.x*5+iTime*swParam_speed*.12);
    float ribbon=exp(-abs(y)*28/swParam_width);
    float fil=exp(-abs(y-.016*sin(uv.x*17-iTime*swParam_speed*.17))*180/swParam_width);
    float3 rgb=float3(.002,.006,.012)+ribbon*swParam_ribbon_color;
    rgb+=fil*swParam_filament_color*swParam_radiance*swParam_filament*(.5+.5*sin(uv.x*8+iTime*swParam_speed*.13));
    c=float4(rgb,1);
}
