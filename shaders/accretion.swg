swg 1
hdr
// @shaderwall param float speed 0.04 0 .2 "Animation speed"
// @shaderwall param float scale 1 .65 1.25 "Composition scale"
// @shaderwall param float power 1 .25 2 "Light intensity"
// @shaderwall param enum palette 0 "Palette" "Ember" "Quasar" "Ruby"
// @shaderwall param float bloom 0.38 0 .7 "Bloom scatter"
// @shaderwall param float shape 1.12 .5 1.5 "Bloom falloff"
// @shaderwall param float radius 18 2 24 "Bloom extent (% of height)"
// @shaderwall preset "Ember"
// @shaderwall preset "Quasar" palette 1
// @shaderwall preset "Ruby" palette 2
buffer A rgba16f
pass A
float2 rot(float2 p, float a)
{
    float c = cos(a);
    float s = sin(a);
    return float2((c * p.x) - (s * p.y), (s * p.x) + (c * p.y));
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
    q /= (min(1.0f, (iResolution.x / iResolution.y) / 0.939999997615814208984375f) * swParam_scale).xx;
    float t = iTime * swParam_speed;
    float2 param = q;
    float param_1 = -0.1500000059604644775390625f;
    q = rot(param, param_1);
    float3 hot = float3(1.0f, 0.38999998569488525390625f, 0.07500000298023223876953125f);
    float3 cool = float3(0.550000011920928955078125f, 0.119999997317790985107421875f, 0.0350000001490116119384765625f);
    if (int(swParam_palette) == 1)
    {
        hot = float3(0.2599999904632568359375f, 0.660000026226043701171875f, 1.0f);
        cool = float3(0.07500000298023223876953125f, 0.20000000298023223876953125f, 0.60000002384185791015625f);
    }
    if (int(swParam_palette) == 2)
    {
        hot = float3(1.0f, 0.180000007152557373046875f, 0.36000001430511474609375f);
        cool = float3(0.36000001430511474609375f, 0.070000000298023223876953125f, 0.5f);
    }
    float r = length(q);
    float R = 0.14499999582767486572265625f;
    float3 rgb = float3(0.0007999999797903001308441162109375f, 0.0010999999940395355224609375f, 0.002199999988079071044921875f) * (1.0f + (0.60000002384185791015625f * exp(((-4.0f) * r) * r)));
    float2 d = float2(q.x, q.y / 0.24500000476837158203125f);
    float rad = length(d);
    float phi = atan2(d.y, d.x + 1.0000000116860974230803549289703e-07f);
    float edge = smoothstep(0.15199999511241912841796875f, 0.16599999368190765380859375f, rad) * (1.0f - smoothstep(0.430000007152557373046875f, 0.540000021457672119140625f, rad));
    float phase = ((118.0f * rad) + (2.2000000476837158203125f * sin(((5.0f * phi) - (19.0f * rad)) + t))) + (1.2999999523162841796875f * sin(((11.0f * phi) + (13.0f * rad)) - (0.64999997615814208984375f * t)));
    float bands = 0.519999980926513671875f + ((0.4799999892711639404296875f * cos(phase)) * exp((-pow(fwidth(phase), 2.0f)) / 12.0f));
    float temp = exp((-7.80000019073486328125f) * max(rad - 0.1550000011920928955078125f, 0.0f));
    float boost = 0.3400000035762786865234375f + (1.7000000476837158203125f * pow(0.5f + (0.5f * cos(phi + 0.2700000107288360595703125f)), 2.0f));
    float fw = max(fwidth(r), 9.9999997473787516355514526367188e-06f);
    float mask = lerp(smoothstep(R - fw, R + fw, r), 1.0f, step(q.y, 0.0f));
    rgb += (((((((lerp(cool, hot, temp.xxx) * mask) * edge) * temp) * boost) * (0.3499999940395355224609375f + (1.7000000476837158203125f * bands))) * swParam_power) * 4.5f);
    float ang = atan2(q.y, q.x + 1.0000000116860974230803549289703e-07f);
    float upper = smoothstep(-0.14000000059604644775390625f, 0.3499999940395355224609375f, sin(ang));
    float arc = (R + 0.017999999225139617919921875f) + (0.046999998390674591064453125f * pow(max(sin(ang), 0.0f), 1.35000002384185791015625f));
    float wave = 0.579999983310699462890625f + (0.4199999868869781494140625f * sin(((18.0f * ang) + (1.2000000476837158203125f * sin(5.0f * ang))) + t));
    float taper = 0.20000000298023223876953125f + (0.800000011920928955078125f * pow(0.5f + (0.5f * cos(ang - 0.319999992847442626953125f)), 0.699999988079071044921875f));
    float param_2 = r - arc;
    float param_3 = 0.00449999980628490447998046875f;
    rgb += (((((hot * upper) * taper) * lightLine(param_2, param_3)) * (0.60000002384185791015625f + (2.0f * wave))) * swParam_power);
    float param_4 = r - (R + 0.0040000001899898052215576171875f);
    float param_5 = 0.00120000005699694156646728515625f;
    rgb += ((((lerp(hot, float3(1.0f, 0.85000002384185791015625f, 0.64999997615814208984375f), 0.449999988079071044921875f.xxx) * lightLine(param_4, param_5)) * (1.2000000476837158203125f + (3.7999999523162841796875f * upper))) * taper) * swParam_power);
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
