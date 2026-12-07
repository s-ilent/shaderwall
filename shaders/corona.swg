swg 1
hdr
// @shaderwall param float speed 0.045 0 .2 "Animation speed"
// @shaderwall param float scale 1 .65 1.25 "Composition scale"
// @shaderwall param float power 1 .25 2 "Light intensity"
// @shaderwall param enum palette 0 "Palette" "Solar" "Ion" "Gold"
// @shaderwall param float bloom 0.46 0 .7 "Bloom scatter"
// @shaderwall param float shape 1.0 .5 1.5 "Bloom falloff"
// @shaderwall param float radius 15 2 24 "Bloom extent (% of height)"
// @shaderwall preset "Solar"
// @shaderwall preset "Ion" palette 1
// @shaderwall preset "Gold" palette 2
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
    q.x -= (0.064999997615814208984375f * min(iResolution.x / iResolution.y, 1.0f));
    q.y += 0.01200000010430812835693359375f;
    float R = (0.23700000345706939697265625f * swParam_scale) * min(1.0f, (iResolution.x / iResolution.y) / 0.75f);
    float t = iTime * swParam_speed;
    float r = length(q);
    float d = r - R;
    float a = atan2(q.y, q.x + 9.9999999392252902907785028219223e-09f);
    float z = max(d, 0.0f) / R;
    float3 base = float3(0.00150000001303851604461669921875f, 0.002199999988079071044921875f, 0.0040000001899898052215576171875f);
    float3 hot = float3(1.0f, 0.36000001430511474609375f, 0.064999997615814208984375f);
    float3 cold = float3(0.12999999523162841796875f, 0.2800000011920928955078125f, 0.550000011920928955078125f);
    if (int(swParam_palette) == 1)
    {
        hot = float3(0.2800000011920928955078125f, 0.680000007152557373046875f, 1.0f);
        cold = float3(0.07500000298023223876953125f, 0.189999997615814208984375f, 0.4199999868869781494140625f);
        base = float3(0.00150000001303851604461669921875f, 0.0030000000260770320892333984375f, 0.006000000052154064178466796875f);
    }
    if (int(swParam_palette) == 2)
    {
        hot = float3(1.0f, 0.790000021457672119140625f, 0.4199999868869781494140625f);
        cold = float3(0.319999992847442626953125f, 0.100000001490116119384765625f, 0.1500000059604644775390625f);
        base = float3(0.0030000000260770320892333984375f, 0.001599999959580600261688232421875f, 0.0030000000260770320892333984375f);
    }
    float az = (a + (0.14000000059604644775390625f * sin((3.0f * a) + (0.20000000298023223876953125f * t)))) + ((0.37000000476837158203125f * log(1.0f + (3.0f * z))) * sin((2.0f * a) - (0.180000007152557373046875f * t)));
    float phase = ((24.0f * az) + (1.7000000476837158203125f * sin(7.0f * az))) + (0.2800000011920928955078125f * sin((t * 0.4000000059604644775390625f) + (6.0f * az)));
    float strand = pow(0.5f + (0.5f * cos(phase)), 9.0f);
    float da = (1.0f + (0.4199999868869781494140625f * cos((3.0f * a) + (0.20000000298023223876953125f * t)))) + ((0.7400000095367431640625f * log(1.0f + (3.0f * z))) * cos((2.0f * a) - (0.180000007152557373046875f * t)));
    float dz = (1.11000001430511474609375f * sin((2.0f * a) - (0.180000007152557373046875f * t))) / (1.0f + (3.0f * z));
    float2 grad = (float2(-q.y, q.x) * da) / max(r * r, 1.0000000133514319600180897396058e-10f).xx;
    grad += (((q * dz) / (max(r, 9.9999997473787516355514526367188e-06f) * R).xx) * step(0.0f, d));
    grad *= (((24.0f + (11.8999996185302734375f * cos(7.0f * az))) + (1.67999994754791259765625f * cos((t * 0.4000000059604644775390625f) + (6.0f * az)))) / iResolution.y);
    float footprint = abs(grad.x) + abs(grad.y);
    strand = lerp(0.18546999990940093994140625f, strand, exp(((-footprint) * footprint) / 12.0f));
    float broad = pow(0.5f + (0.5f * cos((2.0f * az) - 0.300000011920928955078125f)), 3.0f);
    float corona = (((0.0350000001490116119384765625f + (0.60000002384185791015625f * strand)) + (0.1599999964237213134765625f * broad)) * exp((-z) * (6.0f - (3.099999904632568359375f * broad)))) + ((0.119999997317790985107421875f * broad) * exp((-z) * 2.7999999523162841796875f));
    float activeRim = pow(0.5f + (0.5f * cos((a - 0.550000011920928955078125f) - (0.25f * sin(t)))), 7.0f);
    float beads = 0.699999988079071044921875f + (0.300000011920928955078125f * cos((29.0f * a) + (0.85000002384185791015625f * sin((9.0f * a) + t))));
    float param = d;
    float param_1 = 0.0010999999940395355224609375f;
    float rim = (lightLine(param, param_1) * (0.17000000178813934326171875f + (1.5f * activeRim))) * beads;
    float arc = 0.0f;
    for (int i = 0; i < 3; i++)
    {
        float j = float(i);
        float theta = (0.560000002384185791015625f + (j * 2.0899999141693115234375f)) + (0.07999999821186065673828125f * sin((t * 0.36000001430511474609375f) + j));
        float2 n = float2(cos(theta), sin(theta));
        float2 v = float2(-n.y, n.x);
        float2 local = float2(dot(q, v), dot(q, n) - R);
        float2 axes = float2(0.100000001490116119384765625f + (0.02500000037252902984619140625f * j), 0.070000000298023223876953125f + (0.02099999971687793731689453125f * j)) * R;
        float ed = (length(local / axes) - 1.0f) * min(axes.x, axes.y);
        float param_2 = ed;
        float param_3 = 0.000750000006519258022308349609375f;
        arc += ((lightLine(param_2, param_3) * smoothstep(-0.00200000009499490261077880859375f, 0.0040000001899898052215576171875f, local.y)) * (0.550000011920928955078125f + (0.449999988079071044921875f * cos((t * 0.60000002384185791015625f) + j))));
    }
    float fw = max(fwidth(r), 9.9999997473787516355514526367188e-05f);
    float mask = smoothstep(-fw, fw, d);
    float3 rgb = base * (0.449999988079071044921875f + (0.550000011920928955078125f * exp((-2.5f) * dot(q, q))));
    rgb *= lerp(0.180000007152557373046875f, 1.0f, mask);
    rgb += ((((hot * corona) * 0.75f) + (((cold * broad) * exp((-z) * 2.5f)) * 0.0900000035762786865234375f)) * mask);
    rgb += (((hot * ((rim * 24.0f) + (arc * 4.0f))) * swParam_power) + ((((float3(1.0f, 0.87000000476837158203125f, 0.670000016689300537109375f) * rim) * activeRim) * 8.0f) * swParam_power));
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
