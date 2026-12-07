swg 1
hdr
// @shaderwall param float speed 0.035 0 .2 "Animation speed"
// @shaderwall param float scale 1 .65 1.25 "Composition scale"
// @shaderwall param float power 1 .25 2 "Light intensity"
// @shaderwall param enum palette 0 "Palette" "Jade" "Moonlight" "Orchid"
// @shaderwall param float bloom 0.42 0 .7 "Bloom scatter"
// @shaderwall param float shape 1.05 .5 1.5 "Bloom falloff"
// @shaderwall param float radius 15 2 24 "Bloom extent (% of height)"
// @shaderwall preset "Jade"
// @shaderwall preset "Moonlight" palette 1
// @shaderwall preset "Orchid" palette 2
buffer A rgba16f
pass A
float coverAA(float d, float aa)
{
    return 1.0f - smoothstep(-aa, aa, d);
}

float hash(float x)
{
    return frac(sin((x * 127.09999847412109375f) + 31.700000762939453125f) * 43758.546875f);
}

float segment(float2 p, float2 a, float2 b)
{
    float2 v = b - a;
    return length((p - a) - (v * clamp(dot(p - a, v) / dot(v, v), 0.0f, 1.0f)));
}

float lightLine(float d, float width)
{
    float f = max(fwidth(d), 9.9999999747524270787835121154785e-07f);
    float s = sqrt((width * width) + ((f * f) / 12.0f));
    return (width / s) * exp((((-0.5f) * d) * d) / (s * s));
}

void mainImage(out float4 c, float2 p)
{
    float2 q = (p - (iResolution.xy * 0.5f)) / iResolution.y.xx;
    float t = iTime * swParam_speed;
    float sc = swParam_scale;
    float3 glow = float3(0.07500000298023223876953125f, 1.0f, 0.560000002384185791015625f);
    float3 alt = float3(0.180000007152557373046875f, 0.430000007152557373046875f, 1.0f);
    if (int(swParam_palette) == 1)
    {
        glow = float3(0.20000000298023223876953125f, 0.4799999892711639404296875f, 1.0f);
        alt = float3(0.62999999523162841796875f, 0.23999999463558197021484375f, 1.0f);
    }
    if (int(swParam_palette) == 2)
    {
        glow = float3(0.85000002384185791015625f, 0.1599999964237213134765625f, 0.60000002384185791015625f);
        alt = float3(1.0f, 0.60000002384185791015625f, 0.189999997615814208984375f);
    }
    float3 fog = glow * 0.02500000037252902984619140625f;
    float horizon = -0.0900000035762786865234375f;
    float3 rgb = float3(0.001000000047497451305389404296875f, 0.00200000009499490261077880859375f, 0.0040000001899898052215576171875f) + (fog * exp(((-5.0f) * abs(q.y - horizon)) - ((1.2999999523162841796875f * q.x) * q.x)));
    float param = q.y - horizon;
    float param_1 = 1.0f / iResolution.y;
    float ground = coverAA(param, param_1);
    float z = 0.3400000035762786865234375f / max(horizon - q.y, 0.006000000052154064178466796875f);
    float gx = (q.x * z) / sc;
    float path = (0.20000000298023223876953125f * sin(z * 0.62000000476837158203125f)) + (0.0900000035762786865234375f * sin(z * 1.2999999523162841796875f));
    float bank = smoothstep(0.20000000298023223876953125f, 0.540000021457672119140625f, abs(gx - path));
    float2 g = float2(gx, z) * 8.0f;
    float2 cell = floor(g);
    float param_2 = dot(cell, float2(19.0f, 71.0f));
    float h = hash(param_2);
    float footprint = min(1.0f, ((z * z) / iResolution.y) * 8.0f);
    float moss = lerp(h, 0.5f, footprint);
    rgb += (((glow * ground) * (0.0030000000260770320892333984375f + ((0.010999999940395355224609375f * bank) * (0.4000000059604644775390625f + (0.60000002384185791015625f * moss))))) * exp((-z) * 0.1500000059604644775390625f));
    rgb += ((((alt * ground) * 0.0040000001899898052215576171875f) * (1.0f - bank)) * exp((-z) * 0.180000007152557373046875f));
    for (int i = 0; i < 5; i++)
    {
        float j = float(4 - i);
        float depth = 1.14999997615814208984375f + (j * 1.03999996185302734375f);
        float x = (((q.x + ((0.02099999971687793731689453125f * sin(t * 0.319999992847442626953125f)) / depth)) * depth) / sc) + (0.38999998569488525390625f * j);
        float cell_1 = floor(x / 0.7599999904632568359375f);
        for (int n = -1; n <= 1; n++)
        {
            float id = cell_1 + float(n);
            float seed = id + (53.0f * j);
            float param_3 = seed + 4.0f;
            float h_1 = hash(param_3);
            float param_4 = seed + 14.0f;
            float k = hash(param_4);
            float param_5 = seed + 24.0f;
            float l = hash(param_5);
            float d = depth * (0.839999973773956298828125f + (0.319999992847442626953125f * k));
            float base = horizon - ((0.300000011920928955078125f + (0.054999999701976776123046875f * sin(seed * 2.099999904632568359375f))) / d);
            float2 v = float2(x - ((id + 0.5f) * 0.7599999904632568359375f), ((q.y - base) * d) / sc);
            float cx = (h_1 - 0.5f) * 0.37999999523162841796875f;
            float top = 0.980000019073486328125f + (0.7200000286102294921875f * l);
            float w = 0.0350000001490116119384765625f + (0.085000000894069671630859375f * k);
            float aa = max(d / (sc * iResolution.y), 0.0003000000142492353916168212890625f);
            bool _482 = abs(v.x) > (0.7200000286102294921875f + (aa * 3.0f));
            bool _493;
            if (!_482)
            {
                _493 = v.y < ((-0.12999999523162841796875f) - (aa * 3.0f));
            }
            else
            {
                _493 = _482;
            }
            bool _504;
            if (!_493)
            {
                _504 = v.y > (2.2999999523162841796875f + (aa * 3.0f));
            }
            else
            {
                _504 = _493;
            }
            if (_504)
            {
                continue;
            }
            float height = clamp(v.y / top, 0.0f, 1.0f);
            float bend = ((0.1599999964237213134765625f * (h_1 - 0.5f)) * sin(height * 4.0f)) + (0.054999999701976776123046875f * sin((height * 8.0f) + (k * 6.0f)));
            float center = cx + bend;
            float param_6 = abs(v.x - center) - (w * (1.0f - (0.689999997615814208984375f * height)));
            float param_7 = aa;
            float trunk = (coverAA(param_6, param_7) * smoothstep(-aa, aa, v.y)) * (1.0f - smoothstep(top - aa, top + aa, v.y));
            float2 param_8 = v;
            float2 param_9 = float2(cx, 0.37000000476837158203125f * top);
            float2 param_10 = float2((cx + (0.2599999904632568359375f * ((2.0f * k) - 1.0f))) + 0.180000007152557373046875f, 0.819999992847442626953125f * top);
            float fork = segment(param_8, param_9, param_10);
            float param_11 = fork - (w * 0.310000002384185791015625f);
            float param_12 = aa;
            float branch = coverAA(param_11, param_12);
            float2 param_13 = v;
            float2 param_14 = float2(cx, 0.519999980926513671875f * top);
            float2 param_15 = float2(cx - 0.3300000131130218505859375f, 0.910000026226043701171875f * top);
            fork = segment(param_13, param_14, param_15);
            float param_16 = fork - (w * 0.2199999988079071044921875f);
            float param_17 = aa;
            branch = max(branch, coverAA(param_16, param_17));
            float crown = length((v - float2(cx + 0.0599999986588954925537109375f, top * 0.910000026226043701171875f)) / float2(0.2899999916553497314453125f + (0.100000001490116119384765625f * h_1), 0.3499999940395355224609375f + (0.119999997317790985107421875f * l)));
            float param_18 = (crown - 1.0f) + ((0.07999999821186065673828125f * sin((v.x * 24.0f) + seed)) * sin(v.y * 19.0f));
            float param_19 = aa * 3.0f;
            float canopy = coverAA(param_18, param_19);
            float rootWidth = w * (1.0f + (2.5f * exp((-max(v.y, 0.0f)) * 31.0f)));
            float param_20 = abs(v.x - cx) - rootWidth;
            float param_21 = aa;
            float roots = (coverAA(param_20, param_21) * smoothstep(-0.0350000001490116119384765625f, -0.004999999888241291046142578125f, v.y)) * (1.0f - smoothstep(0.0199999995529651641845703125f, 0.14000000059604644775390625f, v.y));
            float tree = max(max(max(trunk, branch), roots), canopy * 0.930000007152557373046875f);
            float3 bark = float3(0.0010999999940395355224609375f, 0.001700000022538006305694580078125f, 0.0024999999441206455230712890625f) + (fog * (0.02999999932944774627685546875f + (0.119999997317790985107421875f * j)));
            float grain = 0.550000011920928955078125f + (0.449999988079071044921875f * sin(((v.x - center) * 112.0f) + (8.0f * sin((v.y * 5.0f) + seed))));
            bark += ((((glow * trunk) * exp((-(((v.x - center) - (w * 0.60000002384185791015625f)) / max(0.008000000379979610443115234375f, w * 0.2599999904632568359375f))) * (((v.x - center) - (w * 0.60000002384185791015625f)) / max(0.008000000379979610443115234375f, w * 0.2599999904632568359375f)))) * (0.004999999888241291046142578125f + (0.008000000379979610443115234375f * grain))) * exp((-max(v.y, 0.0f)) * 0.949999988079071044921875f));
            rgb = lerp(rgb, bark, (tree * 0.9700000286102294921875f).xxx);
            for (int k2 = 0; k2 < 3; k2++)
            {
                float m = float(k2);
                float param_22 = (seed + 83.0f) + (m * 17.0f);
                float u = hash(param_22);
                float param_23 = (seed + 31.0f) + (m * 39.0f);
                float r = hash(param_23);
                float off = cx + ((u - 0.5f) * 0.560000002384185791015625f);
                float root = (-0.01400000043213367462158203125f) + (0.0280000008642673492431640625f * (r - 0.5f));
                float2 f = v - float2(off, root);
                float size = 0.0170000009238719940185546875f + ((0.039999999105930328369140625f * r) * r);
                float cy = 0.02500000037252902984619140625f + (0.09600000083446502685546875f * u);
                float lean = (r - 0.5f) * 0.23000000417232513427734375f;
                f.x -= (lean * f.y);
                float dist = length(float2(f.x / 1.37999999523162841796875f, f.y - cy)) - size;
                float param_24 = dist;
                float param_25 = aa;
                float cap = coverAA(param_24, param_25) * smoothstep(cy - (aa * 2.0f), cy + aa, f.y);
                float rim = (exp((-0.5f) * pow(dist / max(0.00200000009499490261077880859375f, aa * 0.75f), 2.0f)) * min(1.0f, 0.00200000009499490261077880859375f / max(aa * 0.75f, 0.00200000009499490261077880859375f))) * smoothstep(cy - aa, cy + aa, f.y);
                float param_26 = abs(f.x) - 0.0035000001080334186553955078125f;
                float param_27 = aa;
                float stem = (coverAA(param_26, param_27) * smoothstep(-aa, aa, f.y)) * (1.0f - smoothstep(cy - aa, cy + aa, f.y));
                float clearing = smoothstep(0.07999999821186065673828125f, 0.300000011920928955078125f, abs((((id + 0.5f) * 0.7599999904632568359375f) - (0.38999998569488525390625f * j)) + off) / depth);
                float param_28 = (seed + (m * 13.0f)) + 8.0f;
                float present = step(0.300000011920928955078125f, hash(param_28)) * clearing;
                float3 color = lerp(glow, alt, (u * 0.800000011920928955078125f).xxx);
                rgb = lerp(rgb, color * 0.064999997615814208984375f, (stem * present).xxx);
                rgb += (((((color * ((cap * 0.37999999523162841796875f) + (rim * 4.5f))) * (0.839999973773956298828125f + (0.1599999964237213134765625f * sin(((t * 0.800000011920928955078125f) + seed) + m)))) * swParam_power) * exp((-j) * 0.23999999463558197021484375f)) * present);
            }
        }
    }
    float2 tuft = frac(g) - 0.5f.xx;
    float tuftMask = 1.0f - smoothstep(0.119999997317790985107421875f, 0.449999988079071044921875f, length(tuft));
    float blade = abs(sin((atan2(tuft.y, tuft.x + 9.9999999747524270787835121154785e-07f) * 5.0f) + (h * 6.280000209808349609375f)));
    rgb += (((((((glow * (ground * bank)) * 0.017999999225139617919921875f) * tuftMask) * blade) * (1.0f - footprint)) * step(0.4699999988079071044921875f, h)) * exp((-z) * 0.119999997317790985107421875f));
    float param_29 = dot(cell, float2(13.0f, 29.0f));
    float spot = length(frac(g) - float2(0.20000000298023223876953125f + (0.60000002384185791015625f * h), 0.20000000298023223876953125f + (0.60000002384185791015625f * hash(param_29))));
    rgb += (((((((glow * (ground * bank)) * 0.0350000001490116119384765625f) * swParam_power) * (1.0f - smoothstep(0.039999999105930328369140625f, 0.100000001490116119384765625f, spot))) * (1.0f - footprint)) * step(0.7599999904632568359375f, h)) * exp((-z) * 0.100000001490116119384765625f));
    for (int i_1 = 0; i_1 < 14; i_1++)
    {
        float j_1 = float(i_1);
        float param_30 = j_1 + 17.0f;
        float h_2 = hash(param_30);
        float param_31 = j_1 + 81.0f;
        float k_1 = hash(param_31);
        float2 xy = float2((((h_2 - 0.5f) * iResolution.x) / iResolution.y) * 0.87999999523162841796875f, (k_1 - 0.5f) * 0.64999997615814208984375f) + (float2(sin((t * 0.60000002384185791015625f) + j_1), cos((t * 0.4699999988079071044921875f) + (j_1 * 3.0f))) * 0.02199999988079071044921875f);
        float d_1 = length(q - xy);
        float param_32 = d_1;
        float param_33 = 0.0013999999500811100006103515625f + (0.00120000005699694156646728515625f * h_2);
        rgb += ((((lerp(glow, alt, k_1.xxx) * lightLine(param_32, param_33)) * (1.5f + (2.0f * h_2))) * (0.64999997615814208984375f + (0.3499999940395355224609375f * sin(t + j_1)))) * swParam_power);
    }
    c = float4(rgb, 1.0f);
}
image
// @shaderwall channel 0 buffer A mipmap clamp
float3 cubicLevel(float2 uv, int lod)
{
    uint _538_dummy_parameter;
    float2 size = float2(int2(spvTextureSize(iChannel0, uint(lod), _538_dummy_parameter)));
    float2 p = (uv * size) - 0.5f.xx;
    float2 cell = floor(p);
    float2 f = p - cell;
    float2 a = 1.0f.xx - f;
    float2 w0 = ((a * a) * a) / 6.0f.xx;
    float2 w3 = ((f * f) * f) / 6.0f.xx;
    float2 w1 = ((4.0f.xx - ((f * 6.0f) * f)) + (((f * 3.0f) * f) * f)) / 6.0f.xx;
    float2 w2 = ((1.0f.xx - w0) - w1) - w3;
    float2 lo = w0 + w1;
    float2 hi = w2 + w3;
    float2 x = ((cell - 0.5f.xx) + (w1 / lo)) / size;
    float2 y = ((cell + 1.5f.xx) + (w3 / hi)) / size;
    float k = float(lod);
    float3 left = lerp(iChannel0.SampleLevel(_iChannel0_sampler, x, k).xyz, iChannel0.SampleLevel(_iChannel0_sampler, float2(x.x, y.y), k).xyz, hi.y.xxx);
    float3 right = lerp(iChannel0.SampleLevel(_iChannel0_sampler, float2(y.x, x.y), k).xyz, iChannel0.SampleLevel(_iChannel0_sampler, y, k).xyz, hi.y.xxx);
    return lerp(left, right, hi.x.xxx);
}

float3 multiscale(float2 uv)
{
    uint _681_dummy_parameter;
    float2 size = float2(int2(spvTextureSize(iChannel0, uint(0), _681_dummy_parameter)));
    float maxLevel = floor(log2(min(size.x, size.y)));
    float last = min(maxLevel, max(1.0f, log2((size.y * swParam_radius) * 0.00999999977648258209228515625f)));
    float3 sum = 0.0f.xxx;
    float total = 0.0f;
    float w = 1.0f;
    for (int k = 1; k <= 14; k++)
    {
        if (float(k) > ceil(last))
        {
            break;
        }
        float weight = w * clamp((last - float(k)) + 1.0f, 0.0f, 1.0f);
        float2 param = uv;
        int param_1 = k;
        sum += (cubicLevel(param, param_1) * weight);
        total += weight;
        w *= swParam_shape;
    }
    float3 _760;
    if (total > 0.0f)
    {
        _760 = sum / total.xxx;
    }
    else
    {
        _760 = iChannel0.SampleLevel(_iChannel0_sampler, uv, 0.0f).xyz;
    }
    return _760;
}

void mainImage(out float4 c, float2 p)
{
    float2 uv = p / iResolution.xy;
    float3 scene = iChannel0.SampleLevel(_iChannel0_sampler, uv, 0.0f).xyz;
    bool _794 = swParam_bloom <= 0.0f;
    bool _837;
    if (!_794)
    {
        float3 _818[4] = { sw_channels.channel_resolution[0].xyz, sw_channels.channel_resolution[1].xyz, sw_channels.channel_resolution[2].xyz, sw_channels.channel_resolution[3].xyz };
        float3 _832[4] = { sw_channels.channel_resolution[0].xyz, sw_channels.channel_resolution[1].xyz, sw_channels.channel_resolution[2].xyz, sw_channels.channel_resolution[3].xyz };
        _837 = min(_818[0].x, _832[0].y) < 2.0f;
    }
    else
    {
        _837 = _794;
    }
    if (_837)
    {
        c = float4(scene, 1.0f);
        return;
    }
    float2 param = uv;
    c = float4(lerp(scene, multiscale(param), swParam_bloom.xxx), 1.0f);
}
