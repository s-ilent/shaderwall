swg 1
hdr
// @shaderwall param float speed .033 0 .15 "Light drift"
// @shaderwall param float scale 1 .55 1.7 "Flute scale"
// @shaderwall param float frost .4 0 1 "Frost"
// @shaderwall param float brightness 1 .35 1.35 "Brightness"
// @shaderwall param enum palette 0 "Glass" "Aqua" "Smoke" "Champagne"
// @shaderwall param float bloom .8 0 1.5 "Bloom intensity"
// @shaderwall param float threshold .85 .35 2.5 "Bloom threshold"
// @shaderwall param float radius 1.4 .5 3 "Bloom radius"
// @shaderwall preset "Aqua"
// @shaderwall preset "Smoke" palette 1 frost .65 scale 1.25
// @shaderwall preset "Champagne" palette 2 frost .22 scale .8
buffer A rgba16f scale 1
buffer B rgba16f scale 0.5
buffer C rgba16f scale 0.25
buffer D rgba16f scale 0.25
pass A
float3 background(float2 q, float t, float3 a, float3 b, float3 base, float frost)
{
    float2 v = ((q - float2(0.2199999988079071044921875f + (0.12999999523162841796875f * sin(t)), 0.2599999904632568359375f + (0.100000001490116119384765625f * cos(t * 0.730000019073486328125f)))) * float2(1.64999997615814208984375f, 2.2000000476837158203125f)) / (1.0f + (0.449999988079071044921875f * frost)).xx;
    float2 w = ((q - float2((-0.25f) + (0.119999997317790985107421875f * cos(t * 0.62000000476837158203125f)), (-0.2800000011920928955078125f) + (0.0900000035762786865234375f * sin(t * 0.5299999713897705078125f)))) * float2(1.25f, 2.099999904632568359375f)) / (1.0f + (0.449999988079071044921875f * frost)).xx;
    return (base + (a * exp(-dot(v, v)))) + (b * exp(-dot(w, w)));
}

void mainImage(out float4 c, float2 p)
{
    float2 uv = p / iResolution.xy;
    float2 q = (p - (iResolution.xy * 0.5f)) / iResolution.y.xx;
    float t = iTime * swParam_speed;
    float u = ((q.x + (0.054999999701976776123046875f * sin(q.y * 3.400000095367431640625f))) * 12.0f) * swParam_scale;
    float theta = 6.283185482025146484375f * u;
    float coverage = 1.0f - smoothstep(0.300000011920928955078125f, 1.25f, fwidth(u));
    float slope = (0.930000007152557373046875f * sin(theta)) * coverage;
    float3 n = normalize(float3(slope, ((-0.100000001490116119384765625f) * cos(q.y * 3.400000095367431640625f)) * slope, 1.0f));
    float3 ray = refract(float3(0.0f, 0.0f, -1.0f), n, 0.675675690174102783203125f);
    float2 shift = (ray.xy / max(-ray.z, 0.25f).xx) * (0.38999998569488525390625f - (0.12999999523162841796875f * swParam_frost));
    float3 a = float3(0.119999997317790985107421875f, 0.38999998569488525390625f, 0.430000007152557373046875f);
    float3 b = float3(0.0439999997615814208984375f, 0.119999997317790985107421875f, 0.2700000107288360595703125f);
    float3 base = float3(0.0089999996125698089599609375f, 0.02500000037252902984619140625f, 0.034000001847743988037109375f);
    if (int(swParam_palette) == 1)
    {
        a = float3(0.14000000059604644775390625f, 0.180000007152557373046875f, 0.20999999344348907470703125f);
        b = float3(0.054999999701976776123046875f, 0.07500000298023223876953125f, 0.12999999523162841796875f);
        base = float3(0.008000000379979610443115234375f, 0.01200000010430812835693359375f, 0.0199999995529651641845703125f);
    }
    if (int(swParam_palette) == 2)
    {
        a = float3(0.4099999964237213134765625f, 0.2700000107288360595703125f, 0.14000000059604644775390625f);
        b = float3(0.23999999463558197021484375f, 0.092000000178813934326171875f, 0.07500000298023223876953125f);
        base = float3(0.02700000070035457611083984375f, 0.01899999938905239105224609375f, 0.01400000043213367462158203125f);
    }
    float2 param = q + shift;
    float param_1 = t;
    float3 param_2 = a;
    float3 param_3 = b;
    float3 param_4 = base;
    float param_5 = swParam_frost;
    float3 light = background(param, param_1, param_2, param_3, param_4, param_5);
    float f = 0.039999999105930328369140625f + (0.959999978542327880859375f * pow(1.0f - clamp(n.z, 0.0f, 1.0f), 5.0f));
    float3 r = reflect(float3(0.0f, 0.0f, -1.0f), n);
    float2 reflection = r.xy - float2((-0.4799999892711639404296875f) + (0.12999999523162841796875f * sin(t * 0.800000011920928955078125f)), 0.119999997317790985107421875f);
    float2 panel = reflection * lerp(float2(7.5f, 3.0f), float2(3.0f, 1.5f), swParam_frost.xx);
    float highlight = exp(-dot(panel, panel));
    float stripe = pow(0.5f + (0.5f * cos(theta)), 12.0f) * coverage;
    float3 rgb = (((light * (1.0f - f)) * (0.839999973773956298828125f + (0.1599999964237213134765625f * n.z))) + ((float3(0.300000011920928955078125f, 0.3499999940395355224609375f, 0.4000000059604644775390625f) * highlight) * (0.2199999988079071044921875f + (0.119999997317790985107421875f * swParam_frost)))) + (base * f);
    rgb += ((a * stripe) * 0.064999997615814208984375f);
    rgb *= (0.560000002384185791015625f + (0.439999997615814208984375f * smoothstep(0.02999999932944774627685546875f, 0.829999983310699462890625f, uv.x)));
    float2 spot = (q - float2(0.25f + (0.119999997317790985107421875f * sin(t)), 0.119999997317790985107421875f + (0.100000001490116119384765625f * cos(t * 0.699999988079071044921875f)))) * float2(3.2000000476837158203125f, 3.7999999523162841796875f);
    float3 reflectedLight = ((float3(0.769999980926513671875f, 0.87000000476837158203125f, 1.0f) * highlight) * exp(-dot(spot, spot))) * 2.599999904632568359375f;
    c = float4(((rgb * 1.5f) + reflectedLight) * swParam_brightness, 1.0f);
}
pass B
// @shaderwall channel 0 buffer A linear clamp
float3 bright(float3 x)
{
    float v = max(x.x, max(x.y, x.z));
    float k = 0.3499999940395355224609375f * swParam_threshold;
    float s = clamp((v - swParam_threshold) + k, 0.0f, 2.0f * k);
    float excess = max(v - swParam_threshold, (s * s) / (4.0f * k));
    return x * (max(excess, 0.0f) / max(v, 9.9999997473787516355514526367188e-06f));
}

void mainImage(out float4 c, float2 p)
{
    float2 uv = p / iResolution.xy;
    float3 _121[4] = { sw_channels.channel_resolution[0].xyz, sw_channels.channel_resolution[1].xyz, sw_channels.channel_resolution[2].xyz, sw_channels.channel_resolution[3].xyz };
    float2 h = 0.5f.xx / _121[0].xy;
    float3 param = iChannel0.Sample(_iChannel0_sampler, uv + float2(-h.x, -h.y)).xyz;
    float3 param_1 = iChannel0.Sample(_iChannel0_sampler, uv + float2(h.x, -h.y)).xyz;
    float3 param_2 = iChannel0.Sample(_iChannel0_sampler, uv + float2(-h.x, h.y)).xyz;
    float3 param_3 = iChannel0.Sample(_iChannel0_sampler, uv + h).xyz;
    c = float4((((bright(param) + bright(param_1)) + bright(param_2)) + bright(param_3)) * 0.25f, 1.0f);
}
pass C
// @shaderwall channel 0 buffer B linear clamp
void mainImage(out float4 c, float2 p)
{
    float2 uv = p / iResolution.xy;
    float2 stepUV = (((float2(1.0f, 0.0f) * swParam_radius) * 0.008000000379979610443115234375f) * iResolution.y) / iResolution.xy;
    float3 s = iChannel0.Sample(_iChannel0_sampler, uv).xyz * 0.2270270287990570068359375f;
    s += ((iChannel0.Sample(_iChannel0_sampler, uv + (stepUV * 1.384615421295166015625f)).xyz + iChannel0.Sample(_iChannel0_sampler, uv - (stepUV * 1.384615421295166015625f)).xyz) * 0.3162162303924560546875f);
    s += ((iChannel0.Sample(_iChannel0_sampler, uv + (stepUV * 3.23076915740966796875f)).xyz + iChannel0.Sample(_iChannel0_sampler, uv - (stepUV * 3.23076915740966796875f)).xyz) * 0.0702702701091766357421875f);
    c = float4(s, 1.0f);
}
pass D
// @shaderwall channel 0 buffer C linear clamp
void mainImage(out float4 c, float2 p)
{
    float2 uv = p / iResolution.xy;
    float2 stepUV = (((float2(0.0f, 1.0f) * swParam_radius) * 0.008000000379979610443115234375f) * iResolution.y) / iResolution.xy;
    float3 s = iChannel0.Sample(_iChannel0_sampler, uv).xyz * 0.2270270287990570068359375f;
    s += ((iChannel0.Sample(_iChannel0_sampler, uv + (stepUV * 1.384615421295166015625f)).xyz + iChannel0.Sample(_iChannel0_sampler, uv - (stepUV * 1.384615421295166015625f)).xyz) * 0.3162162303924560546875f);
    s += ((iChannel0.Sample(_iChannel0_sampler, uv + (stepUV * 3.23076915740966796875f)).xyz + iChannel0.Sample(_iChannel0_sampler, uv - (stepUV * 3.23076915740966796875f)).xyz) * 0.0702702701091766357421875f);
    c = float4(s, 1.0f);
}
image
// @shaderwall channel 0 buffer A linear clamp
// @shaderwall channel 1 buffer D linear clamp
void mainImage(out float4 c, float2 p)
{
    float2 uv = p / iResolution.xy;
    float3 scene = iChannel0.Sample(_iChannel0_sampler, uv).xyz;
    float3 bloom = iChannel1.Sample(_iChannel1_sampler, uv).xyz;
    c = float4(scene + (bloom * swParam_bloom), 1.0f);
}
