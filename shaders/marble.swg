swg 1
// @shaderwall encoding linear
// @shaderwall param float speed .22 .04 .65 "Flow speed"
// @shaderwall param float veins .75 0 1 "Fine veins"
// @shaderwall param float brightness 1 .25 1.5 "Brightness"
// @shaderwall param enum palette 0 "Pigment" "Jade" "Onyx" "Lapis"
// @shaderwall cursor
// @shaderwall preset "Jade"
// @shaderwall preset "Onyx" palette 1 veins .9 brightness .8
// @shaderwall preset "Lapis" palette 2 speed .14 veins .45
buffer A rgba16f scale .25
pass A
// @shaderwall channel 0 buffer A linear repeat
float2 field(float2 uv, float t)
{
    float a = (6.283185482025146484375f * (uv.x + uv.y)) + (t * 0.180000007152557373046875f);
    float b = (6.283185482025146484375f * ((-uv.x) + (2.0f * uv.y))) - (t * 0.12999999523162841796875f);
    float c = (6.283185482025146484375f * ((3.0f * uv.x) - (2.0f * uv.y))) + (t * 0.10999999940395355224609375f);
    return float2((cos(a) + (0.85000002384185791015625f * cos(b))) - (0.2599999904632568359375f * cos(c)), ((-cos(a)) + (0.425000011920928955078125f * cos(b))) - (0.38999998569488525390625f * cos(c))) * 0.085000000894069671630859375f;
}

float2 pigment(float2 uv, float t)
{
    float f = ((6.283185482025146484375f * ((3.0f * uv.x) + (2.0f * uv.y))) + (1.7000000476837158203125f * sin((6.283185482025146484375f * (uv.y + uv.x)) + (t * 0.100000001490116119384765625f)))) + (0.75f * sin(6.283185482025146484375f * (uv.x - (2.0f * uv.y))));
    return float2(0.5f + (0.5f * sin(f)), 0.5f + (0.5f * sin((f * 2.0f) + 0.60000002384185791015625f)));
}

void mainImage(out float4 c, float2 p)
{
    float2 n = iResolution.xy;
    float2 uv = p / n;
    float2 param = uv;
    float param_1 = iTime * 0.60000002384185791015625f;
    float2 flow = field(param, param_1);
    if (int(iFrame) == 0)
    {
        float2 param_2 = uv;
        float param_3 = 0.0f;
        c = float4(pigment(param_2, param_3), flow);
        return;
    }
    float4 prev = iChannel0.Sample(_iChannel0_sampler, uv);
    float2 vel = lerp(prev.zw, flow, 0.0350000001490116119384765625f.xx);
    float dt = min(max(iTimeDelta, 0.0f), 0.100000001490116119384765625f) * swParam_speed;
    float4 s = iChannel0.Sample(_iChannel0_sampler, frac(uv - (vel * dt)));
    float2 param_4 = uv;
    float param_5 = iTime * 0.4000000059604644775390625f;
    float2 ink = lerp(s.xy, pigment(param_4, param_5), (1.0f - exp((-dt) * 0.319999992847442626953125f)).xx);
    bool _258 = iCursorValid != 0u;
    bool _266;
    if (_258)
    {
        _266 = (iCursorButtons & 1u) != 0u;
    }
    else
    {
        _266 = _258;
    }
    if (_266)
    {
        float2 d = ((frac((uv - (iCursor / n)) + 0.5f.xx) - 0.5f.xx) * n) / n.y.xx;
        float w = exp((-dot(d, d)) / 0.006000000052154064178466796875f);
        vel += ((((float2(-d.y, d.x) * w) * 1.60000002384185791015625f) * n.y) / n);
        ink = lerp(ink, float2(0.939999997615814208984375f, 0.1599999964237213134765625f), (w * 0.07999999821186065673828125f).xx);
    }
    c = float4(clamp(ink, 0.0f.xx, 1.0f.xx), clamp(vel, (-1.25f).xx, 1.25f.xx));
}
image
// @shaderwall channel 0 buffer A linear repeat
float2 smoothState(float2 uv)
{
    float3 _225[4] = { sw_channels.channel_resolution[0].xyz, sw_channels.channel_resolution[1].xyz, sw_channels.channel_resolution[2].xyz, sw_channels.channel_resolution[3].xyz };
    float2 n = _225[0].xy;
    float2 q = (uv * n) - 0.5f.xx;
    float2 i = floor(q);
    float2 t = frac(q);
    float2 t2 = t * t;
    float2 t3 = t2 * t;
    float2 w0 = (((1.0f.xx - t) * (1.0f.xx - t)) * (1.0f.xx - t)) / 6.0f.xx;
    float2 w1 = (((t3 * 3.0f) - (t2 * 6.0f)) + 4.0f.xx) / 6.0f.xx;
    float2 w2 = ((((t3 * (-3.0f)) + (t2 * 3.0f)) + (t * 3.0f)) + 1.0f.xx) / 6.0f.xx;
    float2 w3 = t3 / 6.0f.xx;
    float2 g0 = w0 + w1;
    float2 g1 = w2 + w3;
    float2 a = ((i - 0.5f.xx) + (w1 / g0)) / n;
    float2 b = ((i + 1.5f.xx) + (w3 / g1)) / n;
    return lerp(lerp(iChannel0.Sample(_iChannel0_sampler, a).xy, iChannel0.Sample(_iChannel0_sampler, float2(b.x, a.y)).xy, g1.x.xx), lerp(iChannel0.Sample(_iChannel0_sampler, float2(a.x, b.y)).xy, iChannel0.Sample(_iChannel0_sampler, b).xy, g1.x.xx), g1.y.xx);
}

void mainImage(out float4 c, float2 p)
{
    float2 q = (p - (iResolution.xy * 0.5f)) / iResolution.y.xx;
    float2 param = p / iResolution.xy;
    float2 s = smoothState(param);
    float f = clamp((s.x * 0.829999983310699462890625f) + (s.y * 0.17000000178813934326171875f), 0.0f, 1.0f);
    float mineral = smoothstep(0.3499999940395355224609375f, 0.7599999904632568359375f, s.y);
    float3 deep = float3(0.007000000216066837310791015625f, 0.0240000002086162567138671875f, 0.02500000037252902984619140625f);
    float3 body = float3(0.02500000037252902984619140625f, 0.14000000059604644775390625f, 0.104999996721744537353515625f);
    float3 pale = float3(0.2199999988079071044921875f, 0.37000000476837158203125f, 0.2800000011920928955078125f);
    float3 _line = float3(0.5f, 0.3499999940395355224609375f, 0.1500000059604644775390625f);
    if (int(swParam_palette) == 1)
    {
        deep = float3(0.008000000379979610443115234375f, 0.006000000052154064178466796875f, 0.00999999977648258209228515625f);
        body = float3(0.0579999983310699462890625f, 0.039999999105930328369140625f, 0.0379999987781047821044921875f);
        pale = float3(0.25f, 0.17000000178813934326171875f, 0.100000001490116119384765625f);
        _line = float3(0.550000011920928955078125f, 0.3499999940395355224609375f, 0.1599999964237213134765625f);
    }
    if (int(swParam_palette) == 2)
    {
        deep = float3(0.008000000379979610443115234375f, 0.0170000009238719940185546875f, 0.064999997615814208984375f);
        body = float3(0.026000000536441802978515625f, 0.07500000298023223876953125f, 0.23000000417232513427734375f);
        pale = float3(0.180000007152557373046875f, 0.2599999904632568359375f, 0.4199999868869781494140625f);
        _line = float3(0.430000007152557373046875f, 0.3499999940395355224609375f, 0.17000000178813934326171875f);
    }
    float3 rgb = lerp(deep, body, smoothstep(0.07999999821186065673828125f, 0.60000002384185791015625f, f).xxx);
    rgb = lerp(rgb, pale, (smoothstep(0.589999973773956298828125f, 0.959999978542327880859375f, f) * (0.319999992847442626953125f + (0.4799999892711639404296875f * mineral))).xxx);
    float aa = max(fwidth(f), 9.9999997473787516355514526367188e-05f);
    float gate = smoothstep(0.00015000000712461769580841064453125f, 0.00150000001303851604461669921875f, aa);
    float widthMod = 0.64999997615814208984375f + (0.64999997615814208984375f * mineral);
    float v = (1.0f - smoothstep(0.64999997615814208984375f * aa, 1.64999997615814208984375f * aa, abs(f - 0.5299999713897705078125f) / widthMod)) * gate;
    float v2 = (1.0f - smoothstep(0.449999988079071044921875f * aa, 1.4500000476837158203125f * aa, abs(f - 0.730000019073486328125f) / widthMod)) * gate;
    float v3 = (1.0f - smoothstep(0.3499999940395355224609375f * aa, 1.35000002384185791015625f * aa, abs(f - 0.319999992847442626953125f) / widthMod)) * gate;
    rgb = lerp(rgb, _line, (min(1.0f, ((v * 0.62999999523162841796875f) + ((v2 * 0.300000011920928955078125f) * mineral)) + ((v3 * 0.180000007152557373046875f) * (1.0f - mineral))) * swParam_veins).xxx);
    rgb *= (0.63999998569488525390625f + (0.36000001430511474609375f * exp((-dot(q, q)) * 1.10000002384185791015625f)));
    c = float4(rgb * swParam_brightness, 1.0f);
    c = float4(swPresentSDRLinearLook(c.rgb), 1.0f);
}
