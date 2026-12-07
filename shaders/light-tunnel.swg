swg 1
hdr
// @shaderwall param float speed 0.065 0 .2 "Animation speed"
// @shaderwall param float scale 1 .65 1.25 "Composition scale"
// @shaderwall param float power 1 .25 2 "Light intensity"
// @shaderwall param enum palette 0 "Palette" "Transit" "Amber" "Violet"
// @shaderwall param float bloom 0.36 0 .7 "Bloom scatter"
// @shaderwall param float shape 1.0 .5 1.5 "Bloom falloff"
// @shaderwall param float radius 12 2 24 "Bloom extent (% of height)"
// @shaderwall preset "Transit"
// @shaderwall preset "Amber" palette 1
// @shaderwall preset "Violet" palette 2
buffer A rgba16f
pass A
float octagon(inout float2 p)
{
    p = abs(p);
    return max(max(p.x, p.y), dot(p, 0.707106769084930419921875f.xx));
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
    q -= float2(0.119999997317790985107421875f * sin(t * 0.23999999463558197021484375f), 0.048000000417232513427734375f * cos(t * 0.189999997615814208984375f));
    float sc = swParam_scale * min(1.0f, (iResolution.x / iResolution.y) / 0.85000002384185791015625f);
    float3 a = float3(0.07999999821186065673828125f, 0.64999997615814208984375f, 1.0f);
    float3 b = float3(0.14000000059604644775390625f, 1.0f, 0.680000007152557373046875f);
    if (int(swParam_palette) == 1)
    {
        a = float3(1.0f, 0.2599999904632568359375f, 0.04500000178813934326171875f);
        b = float3(1.0f, 0.7599999904632568359375f, 0.23000000417232513427734375f);
    }
    if (int(swParam_palette) == 2)
    {
        a = float3(0.62999999523162841796875f, 0.1500000059604644775390625f, 1.0f);
        b = float3(0.1599999964237213134765625f, 0.550000011920928955078125f, 1.0f);
    }
    float2 param = q;
    float _176 = octagon(param);
    float r = _176;
    float theta = atan2(q.y, q.x + 1.0000000116860974230803549289703e-07f);
    float3 rgb = float3(0.00120000005699694156646728515625f, 0.00200000009499490261077880859375f, 0.0040000001899898052215576171875f) + ((a * 0.0130000002682209014892578125f) * exp((-r) * 7.0f));
    rgb += (((a * 0.017999999225139617919921875f) * pow(abs(cos(theta * 4.0f)), 14.0f)) * smoothstep(0.0350000001490116119384765625f, 0.20000000298023223876953125f, r));
    float phase = frac(t * 0.85000002384185791015625f);
    for (int i = 0; i < 18; i++)
    {
        float j = float(i);
        float z = (j + 1.10000002384185791015625f) - phase;
        float R = (0.560000002384185791015625f * sc) / z;
        float dist = r - R;
        float fade = smoothstep(0.100000001490116119384765625f, 0.800000011920928955078125f, z) * (1.0f - smoothstep(13.0f, 17.799999237060546875f, z));
        float width = (0.003800000064074993133544921875f * sc) / z;
        float fw = max(fwidth(dist), 9.9999997473787516355514526367188e-06f);
        float band = 1.0f - smoothstep((width * 4.400000095367431640625f) - fw, (width * 4.400000095367431640625f) + fw, abs(dist));
        float pulse = 0.5f + (0.5f * cos((z * 0.88999998569488525390625f) - (t * 1.10000002384185791015625f)));
        float3 color = lerp(a, b, pulse.xxx);
        rgb += (((color * band) * 0.064999997615814208984375f) * fade);
        float param_1 = dist;
        float param_2 = width;
        rgb += ((((color * lightLine(param_1, param_2)) * (4.5f + (6.0f * pulse))) * fade) * swParam_power);
        float param_3 = dist - (width * 5.0f);
        float param_4 = width * 0.4600000083446502685546875f;
        rgb += ((((color * lightLine(param_3, param_4)) * 0.89999997615814208984375f) * fade) * swParam_power);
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
