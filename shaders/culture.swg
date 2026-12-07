swg 1
// @shaderwall encoding linear
// @shaderwall param float feed .028 .018 .06 "Feed"
// @shaderwall param float kill .055 .045 .07 "Decay"
// @shaderwall param float step 1 .25 1 "Simulation speed"
// @shaderwall param enum palette 0 "Palette" "Verdigris" "Amber" "Porcelain" "Amethyst"
// @shaderwall param float relief .75 0 1.5 "Line detail"
// @shaderwall param float brightness 1 .25 1.5 "Brightness"
// @shaderwall param bool reseed true "Occasional new colonies"
// @shaderwall param float brush .055 .02 .15 "Brush radius"
// @shaderwall cursor
// @shaderwall preset "Verdigris" feed .028 kill .055 palette 0 relief .75
// @shaderwall preset "Amber" feed .030 kill .056 palette 1 relief .6
// @shaderwall preset "Porcelain" feed .035 kill .060 palette 2 relief .85
// @shaderwall preset "Amethyst" feed .028 kill .055 palette 3 relief .45
buffer A rg16f scale .25
pass A
// @shaderwall channel 0 buffer A nearest repeat
float hashCell(int2 q)
{
    uint h = (uint(q.x) * 1597334677u) ^ (uint(q.y) * 3812015801u);
    h = (h ^ (h >> 16u)) * 2246822519u;
    h = (h ^ (h >> 13u)) * 3266489917u;
    return float(h ^ (h >> 16u)) * 2.3283064365386962890625e-10f;
}

float2 seed(float2 p, float2 n)
{
    float spacing = clamp(min(n.x, n.y) / 4.0f, 16.0f, 24.0f);
    float2 grid = max(1.0f.xx, floor(n / spacing.xx));
    float2 g = (p / n) * grid;
    int2 cell = int2(floor(g));
    int2 param = cell;
    int2 param_1 = cell + int2(172, 937);
    float2 jitter = float2(hashCell(param), hashCell(param_1)) - 0.5f.xx;
    int2 param_2 = cell + int2(73, 9);
    float radius = ((0.12999999523162841796875f + (0.100000001490116119384765625f * hashCell(param_2))) * (24.0f / spacing)) * lerp(0.800000011920928955078125f, 1.0f, (spacing - 16.0f) / 8.0f);
    float mask = 1.0f - smoothstep(radius * 0.64999997615814208984375f, radius, length((frac(g) - 0.5f.xx) - (jitter * 0.4199999868869781494140625f)));
    return lerp(float2(1.0f, 0.0f), float2(0.449999988079071044921875f, 0.300000011920928955078125f), mask.xx);
}

int2 wrapCell(int2 q, int2 n)
{
    return (q + n) % n;
}

float2 stateAt(int2 q, int2 n)
{
    int2 param = q;
    int2 param_1 = n;
    return iChannel0.Load(int3(wrapCell(param, param_1), 0)).xy;
}

void mainImage(out float4 c, float2 p)
{
    int2 n = int2(iResolution.xy);
    int2 q = int2(p);
    if (int(iFrame) == 0)
    {
        float2 param = p;
        float2 param_1 = float2(n);
        c = float4(seed(param, param_1), 0.0f, 1.0f);
        return;
    }
    int2 param_2 = q;
    int2 param_3 = n;
    float2 s = stateAt(param_2, param_3);
    float2 lap = -s;
    int2 param_4 = q + int2(1, 0);
    int2 param_5 = n;
    int2 param_6 = q + int2(-1, 0);
    int2 param_7 = n;
    int2 param_8 = q + int2(0, 1);
    int2 param_9 = n;
    int2 param_10 = q + int2(0, -1);
    int2 param_11 = n;
    lap += ((((stateAt(param_4, param_5) + stateAt(param_6, param_7)) + stateAt(param_8, param_9)) + stateAt(param_10, param_11)) * 0.20000000298023223876953125f);
    int2 param_12 = q + int2(1, 1);
    int2 param_13 = n;
    int2 param_14 = q + int2(-1, 1);
    int2 param_15 = n;
    int2 param_16 = q + int2(1, -1);
    int2 param_17 = n;
    int2 param_18 = q + int2(-1, -1);
    int2 param_19 = n;
    lap += ((((stateAt(param_12, param_13) + stateAt(param_14, param_15)) + stateAt(param_16, param_17)) + stateAt(param_18, param_19)) * 0.0500000007450580596923828125f);
    float reaction = (s.x * s.y) * s.y;
    float2 rate = (float2(1.0f, 0.5f) * lap) + float2((-reaction) + (swParam_feed * (1.0f - s.x)), reaction - ((swParam_feed + swParam_kill) * s.y));
    s = clamp(s + (rate * swParam_step), 0.0f.xx, 1.0f.xx);
    bool _364 = swParam_reseed != 0u;
    bool _374;
    if (_364)
    {
        _374 = (int(iFrame) % 180) == 0;
    }
    else
    {
        _374 = _364;
    }
    if (_374)
    {
        int2 epoch = int2(int(iFrame) / 180, 27);
        int2 param_20 = epoch;
        int2 param_21 = epoch + int2(41, 113);
        float2 center = float2(hashCell(param_20), hashCell(param_21)) * float2(n);
        float2 d = abs(p - center);
        d = min(d, float2(n) - d);
        float m = 1.0f - smoothstep(2.0f, 5.0f, length(d));
        s = lerp(s, float2(0.449999988079071044921875f, 0.300000011920928955078125f), (m * 0.64999997615814208984375f).xx);
    }
    bool _429 = iCursorValid != 0u;
    bool _437;
    if (_429)
    {
        _437 = (iCursorButtons & 1u) != 0u;
    }
    else
    {
        _437 = _429;
    }
    if (_437)
    {
        float2 d_1 = abs(p - iCursor);
        d_1 = min(d_1, float2(n) - d_1);
        float r = max(1.0f, swParam_brush * min(iResolution.x, iResolution.y));
        float m_1 = 1.0f - smoothstep(r * 0.4000000059604644775390625f, r, length(d_1));
        s = lerp(s, float2(0.3499999940395355224609375f, 0.449999988079071044921875f), (m_1 * 0.75f).xx);
    }
    c = float4(s, 0.0f, 1.0f);
}
image
// @shaderwall channel 0 buffer A linear repeat
float2 smoothState(float2 uv)
{
    float3 _232[4] = { sw_channels.channel_resolution[0].xyz, sw_channels.channel_resolution[1].xyz, sw_channels.channel_resolution[2].xyz, sw_channels.channel_resolution[3].xyz };
    float2 n = _232[0].xy;
    float2 q = (uv * n) - 0.5f.xx;
    float2 cell = floor(q);
    float2 t = frac(q);
    float2 t2 = t * t;
    float2 t3 = t2 * t;
    float2 w0 = (((1.0f.xx - t) * (1.0f.xx - t)) * (1.0f.xx - t)) / 6.0f.xx;
    float2 w1 = (((t3 * 3.0f) - (t2 * 6.0f)) + 4.0f.xx) / 6.0f.xx;
    float2 w2 = ((((t3 * (-3.0f)) + (t2 * 3.0f)) + (t * 3.0f)) + 1.0f.xx) / 6.0f.xx;
    float2 w3 = t3 / 6.0f.xx;
    float2 g0 = w0 + w1;
    float2 g1 = w2 + w3;
    float2 a = ((cell - 0.5f.xx) + (w1 / g0)) / n;
    float2 b = ((cell + 1.5f.xx) + (w3 / g1)) / n;
    float2 row0 = lerp(iChannel0.Sample(_iChannel0_sampler, a).xy, iChannel0.Sample(_iChannel0_sampler, float2(b.x, a.y)).xy, g1.x.xx);
    float2 row1 = lerp(iChannel0.Sample(_iChannel0_sampler, float2(a.x, b.y)).xy, iChannel0.Sample(_iChannel0_sampler, b).xy, g1.x.xx);
    return lerp(row0, row1, g1.y.xx);
}

float contour(float f, float level, float width, float aa)
{
    return 1.0f - smoothstep(width, width + aa, abs(f - level));
}

void mainImage(out float4 c, float2 p)
{
    float2 uv = p / iResolution.xy;
    float2 q = (p - (iResolution.xy * 0.5f)) / iResolution.y.xx;
    float2 param = uv;
    float2 s = smoothState(param);
    float f = clamp(((1.0f - s.x) * 0.7200000286102294921875f) + (s.y * 0.36000001430511474609375f), 0.0f, 1.0f);
    float aa = max(fwidth(f), 9.9999997473787516355514526367188e-05f);
    float broad = smoothstep(0.119999997317790985107421875f, 0.5f, f);
    float fill = smoothstep(0.2599999904632568359375f - aa, 0.2599999904632568359375f + aa, f);
    float param_1 = f;
    float param_2 = 0.2599999904632568359375f;
    float param_3 = 0.0030000000260770320892333984375f;
    float param_4 = aa;
    float edge = contour(param_1, param_2, param_3, param_4);
    float param_5 = f;
    float param_6 = 0.4000000059604644775390625f;
    float param_7 = 0.00200000009499490261077880859375f;
    float param_8 = aa;
    float fine = contour(param_5, param_6, param_7, param_8);
    float focus = exp(-dot((uv - float2(0.660000026226043701171875f, 0.4799999892711639404296875f)) * float2(1.64999997615814208984375f, 1.10000002384185791015625f), (uv - float2(0.660000026226043701171875f, 0.4799999892711639404296875f)) * float2(1.64999997615814208984375f, 1.10000002384185791015625f)));
    float sweep = 0.5f + (0.5f * sin(((q.x * 1.7000000476837158203125f) + (q.y * 2.0f)) + (0.699999988079071044921875f * sin(q.y * 3.0f))));
    float weight = 0.2800000011920928955078125f + (0.7200000286102294921875f * focus);
    float3 rgb;
    if (int(swParam_palette) == 0)
    {
        float3 bg = lerp(float3(0.0024999999441206455230712890625f, 0.006000000052154064178466796875f, 0.0089999996125698089599609375f), float3(0.006000000052154064178466796875f, 0.017999999225139617919921875f, 0.02199999988079071044921875f), sweep.xxx);
        float3 ink = lerp(float3(0.008000000379979610443115234375f, 0.0350000001490116119384765625f, 0.0379999987781047821044921875f), float3(0.026000000536441802978515625f, 0.10999999940395355224609375f, 0.08699999749660491943359375f), sweep.xxx);
        rgb = lerp(bg, ink, (broad * 0.800000011920928955078125f).xxx) * (0.64999997615814208984375f + (0.3499999940395355224609375f * focus));
        rgb += (((lerp(float3(0.017999999225139617919921875f, 0.085000000894069671630859375f, 0.07500000298023223876953125f), float3(0.23999999463558197021484375f, 0.17000000178813934326171875f, 0.054999999701976776123046875f), sweep.xxx) * edge) * weight) * swParam_relief);
        rgb += (((float3(0.014999999664723873138427734375f, 0.0500000007450580596923828125f, 0.054999999701976776123046875f) * fine) * weight) * swParam_relief);
    }
    else
    {
        if (int(swParam_palette) == 1)
        {
            float3 bg_1 = lerp(float3(0.0089999996125698089599609375f, 0.006000000052154064178466796875f, 0.0040000001899898052215576171875f), float3(0.01600000075995922088623046875f, 0.010999999940395355224609375f, 0.007000000216066837310791015625f), sweep.xxx);
            float3 ink_1 = lerp(float3(0.034000001847743988037109375f, 0.017999999225139617919921875f, 0.008000000379979610443115234375f), float3(0.17000000178813934326171875f, 0.0810000002384185791015625f, 0.017999999225139617919921875f), sweep.xxx);
            rgb = lerp(bg_1, ink_1, (fill * 0.699999988079071044921875f).xxx) * weight;
            rgb += (((float3(0.319999992847442626953125f, 0.20000000298023223876953125f, 0.064999997615814208984375f) * edge) * weight) * swParam_relief);
        }
        else
        {
            if (int(swParam_palette) == 2)
            {
                float3 bg_2 = lerp(float3(0.0040000001899898052215576171875f, 0.0089999996125698089599609375f, 0.0199999995529651641845703125f), float3(0.01200000010430812835693359375f, 0.02700000070035457611083984375f, 0.0489999987185001373291015625f), sweep.xxx);
                rgb = bg_2 + ((float3(0.008000000379979610443115234375f, 0.01899999938905239105224609375f, 0.02999999932944774627685546875f) * broad) * weight);
                rgb += (((lerp(float3(0.039999999105930328369140625f, 0.0900000035762786865234375f, 0.1599999964237213134765625f), float3(0.25f, 0.36000001430511474609375f, 0.4199999868869781494140625f), sweep.xxx) * edge) * weight) * swParam_relief);
                rgb += (((float3(0.0500000007450580596923828125f, 0.0900000035762786865234375f, 0.14000000059604644775390625f) * fine) * weight) * swParam_relief);
            }
            else
            {
                float3 bg_3 = lerp(float3(0.0040000001899898052215576171875f, 0.0030000000260770320892333984375f, 0.01400000043213367462158203125f), float3(0.01200000010430812835693359375f, 0.006000000052154064178466796875f, 0.0280000008642673492431640625f), sweep.xxx);
                float3 wash = lerp(float3(0.0170000009238719940185546875f, 0.032999999821186065673828125f, 0.10999999940395355224609375f), float3(0.12999999523162841796875f, 0.01899999938905239105224609375f, 0.0719999969005584716796875f), sweep.xxx);
                rgb = bg_3 + ((wash * broad) * weight);
                rgb += (((lerp(float3(0.070000000298023223876953125f, 0.189999997615814208984375f, 0.319999992847442626953125f), float3(0.2700000107288360595703125f, 0.054999999701976776123046875f, 0.180000007152557373046875f), sweep.xxx) * edge) * weight) * swParam_relief);
                rgb += (((wash * exp((-abs(f - 0.2599999904632568359375f)) * 18.0f)) * 0.3499999940395355224609375f) * weight);
            }
        }
    }
    c = float4(clamp(rgb * swParam_brightness, 0.0f.xxx, 1.0f.xxx), 1.0f);
    c = float4(swPresentSDRLinearLook(c.rgb), 1.0f);
}
