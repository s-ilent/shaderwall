swg 1
hdr
// @shaderwall param float speed 0.045 0 .2 "Animation speed"
// @shaderwall param float scale 1 .65 1.25 "Composition scale"
// @shaderwall param float power 1 .25 2 "Light intensity"
// @shaderwall param enum palette 0 "Palette" "Amber" "Lagoon" "Rose"
// @shaderwall param float bloom 0.49 0 .7 "Bloom scatter"
// @shaderwall param float shape 1.08 .5 1.5 "Bloom falloff"
// @shaderwall param float radius 20 2 24 "Bloom extent (% of height)"
// @shaderwall preset "Amber"
// @shaderwall preset "Lagoon" palette 1
// @shaderwall preset "Rose" palette 2
buffer A rgba16f
pass A
float hash(float x)
{
    return frac(sin((x * 127.09999847412109375f) + 31.700000762939453125f) * 43758.546875f);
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
    float ar = iResolution.x / iResolution.y;
    float3 a = float3(1.0f, 0.449999988079071044921875f, 0.100000001490116119384765625f);
    float3 b = float3(0.36000001430511474609375f, 0.63999998569488525390625f, 1.0f);
    float3 base = float3(0.0030000000260770320892333984375f, 0.0040000001899898052215576171875f, 0.0089999996125698089599609375f);
    if (int(swParam_palette) == 1)
    {
        a = float3(0.1599999964237213134765625f, 0.85000002384185791015625f, 1.0f);
        b = float3(0.3499999940395355224609375f, 1.0f, 0.560000002384185791015625f);
        base = float3(0.001000000047497451305389404296875f, 0.004999999888241291046142578125f, 0.008000000379979610443115234375f);
    }
    if (int(swParam_palette) == 2)
    {
        a = float3(1.0f, 0.2599999904632568359375f, 0.4799999892711639404296875f);
        b = float3(0.62999999523162841796875f, 0.300000011920928955078125f, 1.0f);
        base = float3(0.004999999888241291046142578125f, 0.00200000009499490261077880859375f, 0.008000000379979610443115234375f);
    }
    float3 rgb = base * (0.300000011920928955078125f + (0.699999988079071044921875f * exp((-2.0f) * dot(q, q))));
    float _205;
    float _360;
    for (int i = 0; i < 30; i++)
    {
        float j = float(i);
        float param = j + 1.0f;
        float h = hash(param);
        float param_1 = j + 57.0f;
        float k = hash(param_1);
        float param_2 = j + 91.0f;
        float z = hash(param_2);
        if (i < 15)
        {
            _205 = 0.0f;
        }
        else
        {
            _205 = (i < 25) ? 1.0f : 2.0f;
        }
        float layer = _205;
        float x = (((h - 0.5f) * ar) * 0.87000000476837158203125f) + ((0.01200000010430812835693359375f + (0.0170000009238719940185546875f * layer)) * sin((t * (0.2800000011920928955078125f + (0.17000000178813934326171875f * layer))) + (j * 2.0f)));
        float y = ((0.10999999940395355224609375f * sin(x * 3.400000095367431640625f)) + ((0.5f - k) * (0.4199999868869781494140625f + (0.070000000298023223876953125f * layer)))) + ((0.0130000002682209014892578125f + (0.017999999225139617919921875f * layer)) * sin((t * (0.319999992847442626953125f + (0.10999999940395355224609375f * layer))) + (j * 1.2000000476837158203125f)));
        float r = length(q - float2(x, y));
        float size = ((0.00150000001303851604461669921875f + (0.00179999996908009052276611328125f * z)) + (layer * 0.00230000005103647708892822265625f)) * swParam_scale;
        float width = max(fwidth(r), 1.0f / iResolution.y);
        float s = sqrt((size * size) + ((width * width) / 12.0f));
        float core = ((size * size) / (s * s)) * exp((((-0.5f) * r) * r) / (s * s));
        float pulse = 0.75f + (0.25f * cos((t * 0.85000002384185791015625f) + (j * 2.7000000476837158203125f)));
        float3 col = lerp(a, b, smoothstep(0.60000002384185791015625f, 0.949999988079071044921875f, k).xxx);
        if (layer < 1.5f)
        {
            if (layer < 0.5f)
            {
                _360 = 2.5f + (3.5f * z);
            }
            else
            {
                _360 = 9.0f + (14.0f * z);
            }
            float gain = _360;
            rgb += ((((col * core) * gain) * pulse) * swParam_power);
        }
        else
        {
            float aperture = (0.0170000009238719940185546875f + (0.02300000004470348358154296875f * z)) * swParam_scale;
            float edge = max(0.004999999888241291046142578125f, width);
            float bokeh = 1.0f - smoothstep(aperture - edge, aperture + edge, r);
            float param_3 = r - (aperture * 0.86000001430511474609375f);
            float param_4 = max(0.0024999999441206455230712890625f, width);
            float rim = lightLine(param_3, param_4);
            rgb += (((col * (((bokeh * (0.180000007152557373046875f + (0.119999997317790985107421875f * z))) + (rim * 0.07500000298023223876953125f)) + (core * 0.119999997317790985107421875f))) * pulse) * swParam_power);
        }
        rgb += ((col * 0.008000000379979610443115234375f) * exp(((-r) * r) / (0.00150000001303851604461669921875f + (0.00200000009499490261077880859375f * layer))));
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
