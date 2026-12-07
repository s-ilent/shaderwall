swg 1
hdr
// @shaderwall param float speed 0.07 0 .2 "Animation speed"
// @shaderwall param float scale 1 .65 1.25 "Composition scale"
// @shaderwall param float power 1 .25 2 "Light intensity"
// @shaderwall param enum palette 0 "Palette" "Ember" "Tidal" "Orchid"
// @shaderwall param float bloom 0.42 0 .7 "Bloom scatter"
// @shaderwall param float shape 1.08 .5 1.5 "Bloom falloff"
// @shaderwall param float radius 16 2 24 "Bloom extent (% of height)"
// @shaderwall preset "Ember"
// @shaderwall preset "Tidal" palette 1
// @shaderwall preset "Orchid" palette 2
buffer A rgba16f
pass A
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
    float3 a = float3(0.119999997317790985107421875f, 0.519999980926513671875f, 1.0f);
    float3 b = float3(1.0f, 0.2700000107288360595703125f, 0.054999999701976776123046875f);
    float3 base = float3(0.00150000001303851604461669921875f, 0.0030000000260770320892333984375f, 0.007000000216066837310791015625f);
    if (int(swParam_palette) == 1)
    {
        a = float3(0.1599999964237213134765625f, 1.0f, 0.579999983310699462890625f);
        b = float3(0.07999999821186065673828125f, 0.300000011920928955078125f, 1.0f);
        base = float3(0.001000000047497451305389404296875f, 0.004999999888241291046142578125f, 0.006000000052154064178466796875f);
    }
    if (int(swParam_palette) == 2)
    {
        a = float3(0.829999983310699462890625f, 0.14000000059604644775390625f, 1.0f);
        b = float3(1.0f, 0.4699999988079071044921875f, 0.2800000011920928955078125f);
        base = float3(0.004999999888241291046142578125f, 0.00200000009499490261077880859375f, 0.006000000052154064178466796875f);
    }
    float x = q.x * swParam_scale;
    float3 rgb = base * (0.550000011920928955078125f + (0.449999988079071044921875f * exp((-2.2000000476837158203125f) * dot(q, q))));
    for (int i = 0; i < 9; i++)
    {
        float j = (float(i) - 4.0f) / 4.0f;
        float phase = (3.4500000476837158203125f * x) + (0.300000011920928955078125f * sin(t * 0.60000002384185791015625f));
        float tw = ((5.0f * x) + (t * 0.4000000059604644775390625f)) + (j * 0.89999997615814208984375f);
        float ep = (2.7999999523162841796875f * x) + (0.60000002384185791015625f * sin(t * 0.2199999988079071044921875f));
        float envelope = 0.0430000014603137969970703125f + (0.125f * (0.5f + (0.5f * cos(ep))));
        float y = ((((0.1369999945163726806640625f * sin(phase)) + (0.0379999987781047821044921875f * sin((7.19999980926513671875f * x) + (t * 0.319999992847442626953125f)))) + (j * envelope)) + (0.01400000043213367462158203125f * sin(tw))) - 0.02500000037252902984619140625f;
        float tangent = swParam_scale * ((((0.472649991512298583984375f * cos(phase)) + (0.2736000120639801025390625f * cos((7.19999980926513671875f * x) + (t * 0.319999992847442626953125f)))) - (((j * 0.0625f) * 2.7999999523162841796875f) * sin(ep))) + (0.070000000298023223876953125f * cos(tw)));
        float d = (q.y - y) * rsqrt(1.0f + (tangent * tangent));
        float pulse = 0.20000000298023223876953125f + (0.800000011920928955078125f * pow(0.5f + (0.5f * cos(((5.0f * x) + t) + (j * 2.2000000476837158203125f))), 5.0f));
        float fall = (0.2199999988079071044921875f + (0.7799999713897705078125f * exp(((-1.10000002384185791015625f) * x) * x))) * (0.64999997615814208984375f + (0.3499999940395355224609375f * cos(j * 1.39999997615814208984375f)));
        float3 col = lerp(a, b, (0.5f + (0.5f * sin(((j * 1.64999997615814208984375f) + (x * 0.920000016689300537109375f)) + (t * 0.0900000035762786865234375f)))).xxx);
        rgb += (((col * exp(-((d * d) / 3.6000001273350790143013000488281e-05f))) * 0.054999999701976776123046875f) * fall);
        float param = d;
        float param_1 = 0.0008500000112690031528472900390625f + (0.000349999987520277500152587890625f * pulse);
        rgb += ((((col * lightLine(param, param_1)) * (1.2999999523162841796875f + (16.0f * pulse))) * fall) * swParam_power);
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
