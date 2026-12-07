swg 1
hdr
// @shaderwall param float speed 0.035 0 .2 "Animation speed"
// @shaderwall param float scale 1 .65 1.25 "Composition scale"
// @shaderwall param float power 1 .25 2 "Light intensity"
// @shaderwall param enum palette 0 "Palette" "Sanctum" "Vesper" "Celestial"
// @shaderwall param float bloom 0.29 0 .7 "Bloom scatter"
// @shaderwall param float shape 1.1 .5 1.5 "Bloom falloff"
// @shaderwall param float radius 11 2 24 "Bloom extent (% of height)"
// @shaderwall preset "Sanctum"
// @shaderwall preset "Vesper" palette 1
// @shaderwall preset "Celestial" palette 2
buffer A rgba16f
pass A
float mod(float x, float y)
{
    return x - y * floor(x / y);
}

float2 mod(float2 x, float2 y)
{
    return x - y * floor(x / y);
}

float3 mod(float3 x, float3 y)
{
    return x - y * floor(x / y);
}

float4 mod(float4 x, float4 y)
{
    return x - y * floor(x / y);
}

void slab(float o, float d, float lo, float hi, inout float a, inout float b)
{
    if (abs(d) < 9.9999999747524270787835121154785e-07f)
    {
        if ((o < lo) || (o > hi))
        {
            b = -1.0f;
        }
        return;
    }
    float2 v = (float2(lo, hi) - o.xx) / d.xx;
    a = max(a, min(v.x, v.y));
    b = min(b, max(v.x, v.y));
}

void cylinder(float3 o, float3 d, float cx, float cz, float rad, float lo, float hi, inout float hit, inout float3 normal, inout int surface, int kind)
{
    float2 v = o.xz - float2(cx, cz);
    float A = dot(d.xz, d.xz);
    float B = dot(v, d.xz);
    float C = dot(v, v) - (rad * rad);
    float disc = (B * B) - (A * C);
    if ((disc >= 0.0f) && (A > 1.0000000116860974230803549289703e-07f))
    {
        float root = sqrt(disc);
        float t = ((-B) - root) / A;
        float y = o.y + (t * d.y);
        if ((((t > 0.001000000047497451305389404296875f) && (t < hit)) && (y >= lo)) && (y <= hi))
        {
            hit = t;
            normal = float3((v.x + (t * d.x)) / rad, 0.0f, (v.y + (t * d.z)) / rad);
            surface = kind;
        }
    }
    if (abs(d.y) > 9.9999999747524270787835121154785e-07f)
    {
        float y_1 = (d.y < 0.0f) ? hi : lo;
        float t_1 = (y_1 - o.y) / d.y;
        float2 p = v + (d.xz * t_1);
        bool _494 = (t_1 > 0.001000000047497451305389404296875f) && (t_1 < hit);
        bool _504;
        if (_494)
        {
            _504 = dot(p, p) <= (rad * rad);
        }
        else
        {
            _504 = _494;
        }
        if (_504)
        {
            hit = t_1;
            normal = float3(0.0f, (d.y < 0.0f) ? 1.0f : (-1.0f), 0.0f);
            surface = kind;
        }
    }
}

void rowSegment(float3 o, float3 d, float cx, float rad, float lo, float hi, inout float hit, inout float3 n, inout int surf, int kind)
{
    float a = 0.0f;
    float b = hit;
    float param = o.x;
    float param_1 = d.x;
    float param_2 = cx - rad;
    float param_3 = cx + rad;
    float param_4 = a;
    float param_5 = b;
    slab(param, param_1, param_2, param_3, param_4, param_5);
    a = param_4;
    b = param_5;
    float param_6 = o.y;
    float param_7 = d.y;
    float param_8 = lo;
    float param_9 = hi;
    float param_10 = a;
    float param_11 = b;
    slab(param_6, param_7, param_8, param_9, param_10, param_11);
    a = param_10;
    b = param_11;
    if (b <= a)
    {
        return;
    }
    float start = floor((o.z + (a * d.z)) / 3.599999904632568359375f) * 3.599999904632568359375f;
    float3 param_12 = o;
    float3 param_13 = d;
    float param_14 = cx;
    float param_15 = start;
    float param_16 = rad;
    float param_17 = lo;
    float param_18 = hi;
    float param_19 = hit;
    float3 param_20 = n;
    int param_21 = surf;
    int param_22 = kind;
    cylinder(param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22);
    hit = param_19;
    n = param_20;
    surf = param_21;
    float3 param_23 = o;
    float3 param_24 = d;
    float param_25 = cx;
    float param_26 = start + 3.599999904632568359375f;
    float param_27 = rad;
    float param_28 = lo;
    float param_29 = hi;
    float param_30 = hit;
    float3 param_31 = n;
    int param_32 = surf;
    int param_33 = kind;
    cylinder(param_23, param_24, param_25, param_26, param_27, param_28, param_29, param_30, param_31, param_32, param_33);
    hit = param_30;
    n = param_31;
    surf = param_32;
}

void traceHall(float3 o, float3 d, bool includeFloor, inout float hit, inout float3 n, inout int surf)
{
    hit = 95.0f;
    surf = 0;
    n = float3(0.0f, 0.0f, -1.0f);
    bool _808;
    if (includeFloor)
    {
        _808 = d.y < (-9.9999997473787516355514526367188e-06f);
    }
    else
    {
        _808 = includeFloor;
    }
    float z;
    if (_808)
    {
        z = (-o.y) / d.y;
        if (z < hit)
        {
            hit = z;
            surf = 1;
            n = float3(0.0f, 1.0f, 0.0f);
        }
    }
    if (abs(d.x) > 9.9999999747524270787835121154785e-07f)
    {
        z = ((sign(d.x) * 3.25f) - o.x) / d.x;
        bool _844 = z < hit;
        bool _856;
        if (_844)
        {
            _856 = (o.y + (d.y * z)) <= 4.25f;
        }
        else
        {
            _856 = _844;
        }
        if (_856)
        {
            hit = z;
            surf = 2;
            n = float3(-sign(d.x), 0.0f, 0.0f);
        }
    }
    float2 v = o.xy - float2(0.0f, 4.25f);
    float A = dot(d.xy, d.xy);
    float B = dot(v, d.xy);
    float D = (B * B) - (A * (dot(v, v) - 10.5625f));
    if ((A > 9.9999999392252902907785028219223e-09f) && (D >= 0.0f))
    {
        z = ((-B) + sqrt(D)) / A;
        float2 h = v + (d.xy * z);
        bool _917 = z > 0.0f;
        bool _923;
        if (_917)
        {
            _923 = z < hit;
        }
        else
        {
            _923 = _917;
        }
        bool _929;
        if (_923)
        {
            _929 = h.y >= 0.0f;
        }
        else
        {
            _929 = _923;
        }
        if (_929)
        {
            hit = z;
            surf = 3;
            n = float3((-h) / 3.25f.xx, 0.0f);
        }
    }
    if (abs(d.x) > 9.9999999747524270787835121154785e-07f)
    {
        float cx = sign(d.x) * 2.1800000667572021484375f;
        float3 param = o;
        float3 param_1 = d;
        float param_2 = cx;
        float param_3 = 0.2700000107288360595703125f;
        float param_4 = 0.25f;
        float param_5 = 4.030000209808349609375f;
        float param_6 = hit;
        float3 param_7 = n;
        int param_8 = surf;
        int param_9 = 4;
        rowSegment(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9);
        hit = param_6;
        n = param_7;
        surf = param_8;
        float3 param_10 = o;
        float3 param_11 = d;
        float param_12 = cx;
        float param_13 = 0.37000000476837158203125f;
        float param_14 = 0.0f;
        float param_15 = 0.23999999463558197021484375f;
        float param_16 = hit;
        float3 param_17 = n;
        int param_18 = surf;
        int param_19 = 5;
        rowSegment(param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19);
        hit = param_16;
        n = param_17;
        surf = param_18;
        float3 param_20 = o;
        float3 param_21 = d;
        float param_22 = cx;
        float param_23 = 0.319999992847442626953125f;
        float param_24 = 0.23999999463558197021484375f;
        float param_25 = 0.3499999940395355224609375f;
        float param_26 = hit;
        float3 param_27 = n;
        int param_28 = surf;
        int param_29 = 5;
        rowSegment(param_20, param_21, param_22, param_23, param_24, param_25, param_26, param_27, param_28, param_29);
        hit = param_26;
        n = param_27;
        surf = param_28;
        float3 param_30 = o;
        float3 param_31 = d;
        float param_32 = cx;
        float param_33 = 0.37000000476837158203125f;
        float param_34 = 3.9300000667572021484375f;
        float param_35 = 4.28999996185302734375f;
        float param_36 = hit;
        float3 param_37 = n;
        int param_38 = surf;
        int param_39 = 5;
        rowSegment(param_30, param_31, param_32, param_33, param_34, param_35, param_36, param_37, param_38, param_39);
        hit = param_36;
        n = param_37;
        surf = param_38;
    }
}

float repeatZ(float z)
{
    return mod(z + 1.7999999523162841796875f, 3.599999904632568359375f) - 1.7999999523162841796875f;
}

float2 floorTile(float2 xz)
{
    return (xz / 0.60000002384185791015625f.xx) + float2(0.0f, 0.5f);
}

float inside(float d, float aa)
{
    return 1.0f - smoothstep(-aa, aa, d);
}

float seam(float d, float w, float aa)
{
    float param = abs(d) - w;
    float param_1 = aa;
    return inside(param, param_1) * min(1.0f, w / max(aa, 9.9999997473787516355514526367188e-06f));
}

float panelDistance(float ax, float panelZ)
{
    return max(abs(ax - 1.2000000476837158203125f) - 0.60000002384185791015625f, abs(panelZ) - 0.89999997615814208984375f);
}

float hash21(float2 p)
{
    float3 q = frac(p.xyx * 0.103100001811981201171875f);
    q += dot(q, q.yzx + 33.3300018310546875f.xxx).xxx;
    return frac((q.x + q.y) * q.z);
}

float3 glass(float2 uv, float aa, float3 rose, float3 blue, float3 gold)
{
    float2 v = uv * 1.0f.xx;
    float r = length(v);
    float theta = atan2(v.y, v.x + 1.0000000116860974230803549289703e-07f);
    float2 grid = float2(v.x + v.y, v.y - v.x) * 5.0f;
    float2 cell = floor(grid);
    float2 edge = abs(frac(grid) - 0.5f.xx);
    float2 param = cell;
    float rnd = hash21(param);
    float param_1 = 0.5f - max(edge.x, edge.y);
    float param_2 = 0.0350000001490116119384765625f;
    float param_3 = aa * 5.0f;
    float lead = seam(param_1, param_2, param_3);
    float3 col = lerp(rose, gold, smoothstep(0.4199999868869781494140625f, 0.85000002384185791015625f, rnd).xxx);
    col = lerp(col, blue, (smoothstep(0.839999973773956298828125f, 0.980000019073486328125f, rnd) * 0.75f).xxx);
    float petal = 0.449999988079071044921875f + (0.1500000059604644775390625f * cos(theta * 8.0f));
    float param_4 = r - petal;
    float param_5 = aa;
    float flower = inside(param_4, param_5);
    col = lerp(col, lerp(gold, rose, (0.37999999523162841796875f + (0.3400000035762786865234375f * cos(theta * 8.0f))).xxx), (flower * 0.800000011920928955078125f).xxx);
    float param_6 = r - petal;
    float param_7 = 0.017999999225139617919921875f;
    float param_8 = aa;
    lead = max(lead, seam(param_6, param_7, param_8));
    float param_9 = r - 0.790000021457672119140625f;
    float param_10 = 0.02500000037252902984619140625f;
    float param_11 = aa;
    lead = max(lead, seam(param_9, param_10, param_11));
    col = lerp(col, float3(0.1599999964237213134765625f, 0.0949999988079071044921875f, 0.189999997615814208984375f), (lead * 0.87999999523162841796875f).xxx);
    return lerp(col, lerp(rose, gold, 0.4000000059604644775390625f.xxx), smoothstep(0.0350000001490116119384765625f, 0.20000000298023223876953125f, aa).xxx);
}

float sq(float x)
{
    return x * x;
}

float3 floorReflection(float3 x, float3 d, float checker, float af, float3 stone, float3 pink, float3 blue, float3 gold, float power)
{
    float3 r = float3(d.x, -d.y, d.z);
    float3 param = x + float3(0.0f, 0.001000000047497451305389404296875f, 0.0f);
    float3 param_1 = r;
    bool param_2 = false;
    float param_3;
    float3 param_4;
    int param_5;
    traceHall(param, param_1, param_2, param_3, param_4, param_5);
    float t = param_3;
    float3 n = param_4;
    int surf = param_5;
    float3 h = (x + float3(0.0f, 0.001000000047497451305389404296875f, 0.0f)) + (r * t);
    float param_6 = h.z - 1.7999999523162841796875f;
    float z = repeatZ(param_6);
    float spread = clamp((0.23000000417232513427734375f + (t * 0.02099999971687793731689453125f)) + (af * 0.4000000059604644775390625f), 0.23000000417232513427734375f, 1.35000002384185791015625f);
    float3 light = 0.0f.xxx;
    if (surf == 3)
    {
        float2 uv = float2(h.x / 1.14999997615814208984375f, z / 0.910000026226043701171875f);
        float dist = length(uv / float2(1.12000000476837158203125f, 1.0f)) - 1.0f;
        float blur = spread / 0.910000026226043701171875f;
        float param_7 = dist;
        float param_8 = blur;
        float aperture = inside(param_7, param_8);
        float2 param_9 = uv;
        float param_10 = clamp(blur * 0.800000011920928955078125f, 0.070000000298023223876953125f, 0.5f);
        float3 param_11 = pink;
        float3 param_12 = blue;
        float3 param_13 = gold;
        float3 col = glass(param_9, param_10, param_11, param_12, param_13);
        float param_14 = 1.0f + (blur * 0.680000007152557373046875f);
        float attenuation = 1.0f / sq(param_14);
        light = (stone * 0.300000011920928955078125f) + ((((((pink * 0.800000011920928955078125f) + (col * 0.550000011920928955078125f)) * 2.2000000476837158203125f) * power) * aperture) * attenuation);
    }
    else
    {
        if (surf == 2)
        {
            float2 uv_1 = float2(z / 0.680000007152557373046875f, (h.y - 3.3299999237060546875f) / 0.730000019073486328125f);
            float blur_1 = spread / 0.680000007152557373046875f;
            float param_15 = max(abs(uv_1.x), abs(uv_1.y)) - 1.0f;
            float param_16 = blur_1;
            float aperture_1 = inside(param_15, param_16);
            float2 param_17 = uv_1;
            float param_18 = clamp(blur_1 * 0.800000011920928955078125f, 0.070000000298023223876953125f, 0.5f);
            float3 param_19 = pink;
            float3 param_20 = blue;
            float3 param_21 = gold;
            float3 col_1 = glass(param_17, param_18, param_19, param_20, param_21);
            float param_22 = length(float2(z, max(h.y - 1.62000000476837158203125f, 0.0f))) - 0.920000016689300537109375f;
            float param_23 = spread;
            float niche = inside(param_22, param_23) * smoothstep(0.319999992847442626953125f, 0.4799999892711639404296875f, h.y);
            float param_24 = 1.0f + (blur_1 * 0.85000002384185791015625f);
            light = (stone * lerp(0.550000011920928955078125f, 0.0900000035762786865234375f, niche)) + ((((col_1 * power) * 1.64999997615814208984375f) * aperture_1) / sq(param_24).xxx);
        }
        else
        {
            if (surf >= 4)
            {
                light = stone * (0.550000011920928955078125f + (0.89999997615814208984375f * max(dot(n, normalize(float3(-sign(h.x), 0.4000000059604644775390625f, -0.60000002384185791015625f))), 0.0f)));
                light += (((pink * power) * 0.300000011920928955078125f) * exp((-2.099999904632568359375f) * h.y));
            }
        }
    }
    float cosTheta = clamp((-d.y) / length(d), 0.0f, 1.0f);
    float fresnel = 0.04500000178813934326171875f + (0.954999983310699462890625f * pow(1.0f - cosTheta, 5.0f));
    float weight = (0.430000007152557373046875f + (0.569999992847442626953125f * fresnel)) * lerp(0.89999997615814208984375f, 0.60000002384185791015625f, checker);
    return (light * weight) * exp((-0.039999999105930328369140625f) * t);
}

float nicheHit(float3 entry, float3 d, float side, out float3 normal)
{
    float depth = 0.730000019073486328125f;
    float rad = 0.920000016689300537109375f;
    float base = 0.37999999523162841796875f;
    float head = 1.62000000476837158203125f;
    float param = entry.z - 1.7999999523162841796875f;
    float z = repeatZ(param);
    float y = entry.y;
    float t = depth / max(side * d.x, 9.9999999747524270787835121154785e-07f);
    normal = float3(-side, 0.0f, 0.0f);
    if (abs(d.z) > 9.9999999747524270787835121154785e-07f)
    {
        float k = ((sign(d.z) * rad) - z) / d.z;
        float yy = y + (k * d.y);
        if ((((k >= 0.0f) && (k < t)) && (yy >= base)) && (yy <= head))
        {
            t = k;
            normal = float3(0.0f, 0.0f, -sign(d.z));
        }
    }
    if (d.y < (-9.9999999747524270787835121154785e-07f))
    {
        float k_1 = (base - y) / d.y;
        if ((k_1 >= 0.0f) && (k_1 < t))
        {
            t = k_1;
            normal = float3(0.0f, 1.0f, 0.0f);
        }
    }
    float2 v = float2(z, y - head);
    float2 r = d.zy;
    float A = dot(r, r);
    float B = dot(v, r);
    float D = (B * B) - (A * (dot(v, v) - (rad * rad)));
    if ((A > 9.999999717180685365747194737196e-10f) && (D >= 0.0f))
    {
        float k_2 = ((-B) + sqrt(D)) / A;
        float2 h = v + (r * k_2);
        bool _1197 = (k_2 >= 0.0f) && (k_2 < t);
        bool _1203;
        if (_1197)
        {
            _1203 = h.y >= 0.0f;
        }
        else
        {
            _1203 = _1197;
        }
        if (_1203)
        {
            t = k_2;
            normal = float3(0.0f, (-h.y) / rad, (-h.x) / rad);
        }
    }
    return t;
}

float pulseIntegral(float z, float halfWidth)
{
    float q = (z + halfWidth) / 3.599999904632568359375f;
    return ((floor(q) * 2.0f) * halfWidth) + clamp(frac(q) * 3.599999904632568359375f, 0.0f, 2.0f * halfWidth);
}

float beam(float3 o, float3 d, float limit, float side, float width)
{
    float a = 0.0f;
    float b = min(limit, 28.0f);
    float param = o.x * side;
    float param_1 = d.x * side;
    float param_2 = 0.949999988079071044921875f;
    float param_3 = 3.25f;
    float param_4 = a;
    float param_5 = b;
    slab(param, param_1, param_2, param_3, param_4, param_5);
    a = param_4;
    b = param_5;
    float param_6 = o.y - ((1.559999942779541015625f * o.x) * side);
    float param_7 = d.y - ((1.559999942779541015625f * d.x) * side);
    float param_8 = (-1.64999997615814208984375f) - width;
    float param_9 = (-1.64999997615814208984375f) + width;
    float param_10 = a;
    float param_11 = b;
    slab(param_6, param_7, param_8, param_9, param_10, param_11);
    a = param_10;
    b = param_11;
    if (b <= a)
    {
        return 0.0f;
    }
    float z0 = (o.z + (a * d.z)) - 1.7999999523162841796875f;
    float z1 = (o.z + (b * d.z)) - 1.7999999523162841796875f;
    float param_12 = z1;
    float param_13 = 0.569999992847442626953125f + (width * 0.300000011920928955078125f);
    float param_14 = z0;
    float param_15 = 0.569999992847442626953125f + (width * 0.300000011920928955078125f);
    float l = (pulseIntegral(param_12, param_13) - pulseIntegral(param_14, param_15)) / d.z;
    return max(l, 0.0f) * exp((-0.054999999701976776123046875f) * a);
}

void mainImage(out float4 c, float2 p)
{
    float2 q = (p - (iResolution.xy * 0.5f)) / iResolution.y.xx;
    float t = iTime * swParam_speed;
    float sc = swParam_scale * min(1.0f, (iResolution.x / iResolution.y) / 0.89999997615814208984375f);
    float3 o = float3(0.0f, 1.269999980926513671875f, mod((t * 0.85000002384185791015625f) + 0.2199999988079071044921875f, 3.599999904632568359375f));
    float3 d = float3((q.x * 1.7200000286102294921875f) / sc, ((q.y + 0.02500000037252902984619140625f) * 1.7200000286102294921875f) / sc, 1.0f);
    float3 pink = float3(1.0f, 0.054999999701976776123046875f, 0.4000000059604644775390625f);
    float3 blue = float3(0.119999997317790985107421875f, 0.319999992847442626953125f, 0.939999997615814208984375f);
    float3 gold = float3(1.0f, 0.730000019073486328125f, 0.310000002384185791015625f);
    if (int(swParam_palette) == 1)
    {
        pink = float3(0.62999999523162841796875f, 0.07500000298023223876953125f, 1.0f);
        blue = float3(0.12999999523162841796875f, 0.20000000298023223876953125f, 0.680000007152557373046875f);
        gold = float3(0.910000026226043701171875f, 0.37999999523162841796875f, 0.5299999713897705078125f);
    }
    if (int(swParam_palette) == 2)
    {
        pink = float3(0.1500000059604644775390625f, 0.62999999523162841796875f, 1.0f);
        blue = float3(0.20000000298023223876953125f, 0.23999999463558197021484375f, 0.7599999904632568359375f);
        gold = float3(0.75f, 0.829999983310699462890625f, 1.0f);
    }
    float3 param = o;
    float3 param_1 = d;
    bool param_2 = true;
    float param_3;
    float3 param_4;
    int param_5;
    traceHall(param, param_1, param_2, param_3, param_4, param_5);
    float hit = param_3;
    float3 n = param_4;
    int surf = param_5;
    float3 x = o + (d * hit);
    float param_6 = x.z;
    float az = repeatZ(param_6);
    float param_7 = x.z - 1.7999999523162841796875f;
    float panelZ = repeatZ(param_7);
    float ax = abs(x.x);
    float aa = clamp((hit * 1.7200000286102294921875f) / (sc * iResolution.y), 0.0005000000237487256526947021484375f, 0.699999988079071044921875f);
    float af = clamp(aa * max(1.0f, 0.64999997615814208984375f / max(abs(d.y), 0.02500000037252902984619140625f)), aa, 1.2000000476837158203125f);
    float3 stone = float3(0.017999999225139617919921875f, 0.02500000037252902984619140625f, 0.0489999987185001373291015625f) + (blue * 0.03599999845027923583984375f);
    float power = swParam_power;
    float3 rgb = 0.0f.xxx;
    if (surf == 1)
    {
        float2 param_8 = float2(ax, x.z);
        float2 tile = floorTile(param_8);
        float2 g = abs(frac(tile + 0.5f.xx) - 0.5f.xx);
        float checker = mod(floor(tile.x) + floor(tile.y), 2.0f);
        checker = lerp(checker, 0.5f, smoothstep(0.180000007152557373046875f, 0.550000011920928955078125f, af / 0.60000002384185791015625f));
        float param_9 = g.x;
        float param_10 = 0.01899999938905239105224609375f;
        float param_11 = aa / 0.60000002384185791015625f;
        float param_12 = g.y;
        float param_13 = 0.01899999938905239105224609375f;
        float param_14 = af / 0.60000002384185791015625f;
        float joints = max(seam(param_9, param_10, param_11), seam(param_12, param_13, param_14));
        rgb = (stone * (0.14000000059604644775390625f + (0.579999983310699462890625f * checker))) * (1.0f - (0.7200000286102294921875f * joints));
        float2 uv = float2((ax - 1.2000000476837158203125f) / 0.60000002384185791015625f, panelZ / 0.89999997615814208984375f);
        float param_15 = ax;
        float param_16 = panelZ;
        float rect = panelDistance(param_15, param_16);
        float param_17 = rect;
        float param_18 = af;
        float panel = inside(param_17, param_18);
        float param_19 = rect + 0.054999999701976776123046875f;
        float param_20 = af;
        float border = inside(param_19, param_20);
        float2 param_21 = uv;
        float param_22 = max(aa / 0.60000002384185791015625f, af / 0.89999997615814208984375f);
        float3 param_23 = pink;
        float3 param_24 = blue;
        float3 param_25 = gold;
        float3 gcol = glass(param_21, param_22, param_23, param_24, param_25);
        float param_26 = max(rect, 0.0f);
        float param_27 = ax - 1.2000000476837158203125f;
        rgb += ((((pink * power) * 0.119999997317790985107421875f) * exp((-5.599999904632568359375f) * sq(param_26))) * (0.300000011920928955078125f + (0.699999988079071044921875f * exp((-1.7999999523162841796875f) * sq(param_27)))));
        float param_28 = panelZ;
        float param_29 = ax - 0.20000000298023223876953125f;
        rgb += ((((pink * power) * 0.02300000004470348358154296875f) * exp((-2.0f) * sq(param_28))) * exp((-0.89999997615814208984375f) * sq(param_29)));
        rgb = lerp(rgb, stone * 0.85000002384185791015625f, panel.xxx);
        rgb = lerp(rgb, (((gcol * 1.2200000286102294921875f) + 0.1599999964237213134765625f.xxx) * power) * 2.5f, border.xxx);
        float param_30 = ax / 1.25f;
        float param_31 = panelZ / 1.0499999523162841796875f;
        float wash = exp(((-1.10000002384185791015625f) * sq(param_30)) - (1.89999997615814208984375f * sq(param_31)));
        rgb += ((((pink * power) * 0.0350000001490116119384765625f) * wash) * (1.0f - panel));
        if (panel < 0.999000012874603271484375f)
        {
            float3 param_32 = x;
            float3 param_33 = d;
            float param_34 = checker;
            float param_35 = af;
            float3 param_36 = stone;
            float3 param_37 = pink;
            float3 param_38 = blue;
            float3 param_39 = gold;
            float param_40 = power;
            float3 reflection = floorReflection(param_32, param_33, param_34, param_35, param_36, param_37, param_38, param_39, param_40);
            rgb += ((reflection * (1.0f - panel)) * (1.0f - (0.7799999713897705078125f * joints)));
        }
    }
    else
    {
        if (surf == 2)
        {
            float arch = length(float2(panelZ, max(x.y - 1.62000000476837158203125f, 0.0f))) - 0.920000016689300537109375f;
            float param_41 = arch;
            float param_42 = aa;
            float recess = inside(param_41, param_42) * smoothstep(0.319999992847442626953125f, 0.4000000059604644775390625f, x.y);
            float param_43 = arch;
            float param_44 = 0.054999999701976776123046875f;
            float param_45 = aa;
            float frame = seam(param_43, param_44, param_45) * smoothstep(0.300000011920928955078125f, 0.4000000059604644775390625f, x.y);
            rgb = stone * (0.7200000286102294921875f + (0.2599999904632568359375f * sin(x.y * 0.699999988079071044921875f)));
            if (recess > 0.0f)
            {
                float3 param_46 = x;
                float3 param_47 = d;
                float param_48 = sign(x.x);
                float3 param_49;
                float _1973 = nicheHit(param_46, param_47, param_48, param_49);
                float3 nn = param_49;
                float nt = _1973;
                float3 h = x + (d * nt);
                float depth = clamp(abs(h.x) - 3.25f, 0.0f, 0.730000019073486328125f);
                float opening = clamp((-arch) / 0.3499999940395355224609375f, 0.0f, 1.0f);
                float sideLight = 0.25f + (0.75f * max(dot(nn, normalize(float3(-sign(x.x), 0.449999988079071044921875f, -0.64999997615814208984375f))), 0.0f));
                float ao = exp((-4.19999980926513671875f) * depth) * (0.699999988079071044921875f + (0.300000011920928955078125f * opening));
                float sill = exp((-6.0f) * max(h.y - 0.37999999523162841796875f, 0.0f));
                float jamb = 1.0f - abs(nn.x);
                float3 interior = ((stone * (0.054999999701976776123046875f + (((1.2999999523162841796875f + (1.0f * jamb)) * ao) * sideLight))) + ((blue * 0.01400000043213367462158203125f) * ao)) + ((((pink * 0.017999999225139617919921875f) * power) * sill) * ao);
                rgb = lerp(rgb, interior, recess.xxx);
            }
            float contact = exp((-7.0f) * abs(az)) * exp((-0.20000000298023223876953125f) * max(x.y - 0.300000011920928955078125f, 0.0f));
            rgb *= (1.0f - ((0.3400000035762786865234375f * contact) * (1.0f - recess)));
            rgb += ((stone * (0.550000011920928955078125f + (0.5f * clamp(-sign(panelZ), 0.0f, 1.0f)))) * frame);
            float param_50 = arch + 0.07500000298023223876953125f;
            float param_51 = 0.0280000008642673492431640625f;
            float param_52 = aa;
            rgb += (((stone * 0.23999999463558197021484375f) * seam(param_50, param_51, param_52)) * smoothstep(0.300000011920928955078125f, 0.4000000059604644775390625f, x.y));
            float upper = max(abs(panelZ) - 0.680000007152557373046875f, abs(x.y - 3.3299999237060546875f) - 0.730000019073486328125f);
            float param_53 = upper;
            float param_54 = aa;
            float window = inside(param_53, param_54);
            float param_55 = upper;
            float param_56 = 0.054999999701976776123046875f;
            float param_57 = aa;
            float frame2 = seam(param_55, param_56, param_57);
            rgb += ((stone * frame2) * 1.2000000476837158203125f);
            float2 param_58 = float2(panelZ / 0.680000007152557373046875f, (x.y - 3.3299999237060546875f) / 0.730000019073486328125f);
            float param_59 = aa * 2.0f;
            float3 param_60 = pink;
            float3 param_61 = blue;
            float3 param_62 = gold;
            rgb = lerp(rgb, (glass(param_58, param_59, param_60, param_61, param_62) * power) * 1.64999997615814208984375f, window.xxx);
            float param_63 = max(upper, 0.0f);
            rgb += ((((pink * 0.100000001490116119384765625f) * power) * exp((-5.0f) * sq(param_63))) * (1.0f - window));
            float param_64 = x.y - 2.5699999332427978515625f;
            float param_65 = 0.07500000298023223876953125f;
            float param_66 = aa;
            float param_67 = x.y - 0.319999992847442626953125f;
            float param_68 = 0.054999999701976776123046875f;
            float param_69 = aa;
            rgb += (((blue * 0.085000000894069671630859375f) * seam(param_64, param_65, param_66)) + ((stone * 0.89999997615814208984375f) * seam(param_67, param_68, param_69)));
        }
        else
        {
            if (surf == 3)
            {
                float param_70 = az;
                float param_71 = 0.119999997317790985107421875f;
                float param_72 = aa;
                float rib = seam(param_70, param_71, param_72);
                rgb = (stone * (0.4199999868869781494140625f + ((0.449999988079071044921875f * ax) / 3.25f))) + ((stone * 1.10000002384185791015625f) * rib);
                float ellipse = length(float2(x.x / 1.14999997615814208984375f, panelZ / 0.910000026226043701171875f));
                float param_73 = ellipse - 1.0f;
                float param_74 = aa;
                float aperture = inside(param_73, param_74);
                float param_75 = ellipse - 1.0299999713897705078125f;
                float param_76 = 0.0900000035762786865234375f;
                float param_77 = aa;
                float frame_1 = seam(param_75, param_76, param_77);
                float2 param_78 = float2(x.x / 1.14999997615814208984375f, panelZ / 0.910000026226043701171875f);
                float param_79 = aa;
                float3 param_80 = pink;
                float3 param_81 = blue;
                float3 param_82 = gold;
                float3 gcol_1 = glass(param_78, param_79, param_80, param_81, param_82);
                rgb += ((stone * 1.5f) * frame_1);
                float param_83 = max(ellipse - 1.0f, 0.0f);
                rgb += (((pink * 0.119999997317790985107421875f) * power) * exp((-8.0f) * sq(param_83)));
                rgb = lerp(rgb, (((pink * 0.800000011920928955078125f) + (gcol_1 * 0.550000011920928955078125f)) * power) * 2.2000000476837158203125f, aperture.xxx);
            }
            else
            {
                if (surf >= 4)
                {
                    float u = atan2(n.z, n.x + 1.0000000116860974230803549289703e-07f);
                    float flute = 0.87000000476837158203125f + ((0.12999999523162841796875f * cos(u * 18.0f)) * (1.0f - smoothstep(0.02500000037252902984619140625f, 0.119999997317790985107421875f, aa)));
                    float light = 0.4799999892711639404296875f + (0.519999980926513671875f * max(dot(n, normalize(float3(-sign(x.x), 0.4000000059604644775390625f, -0.60000002384185791015625f))), 0.0f));
                    rgb = stone * (((1.39999997615814208984375f * light) * flute) + 0.23999999463558197021484375f);
                    rgb += ((((pink * power) * 0.560000002384185791015625f) * exp((-2.099999904632568359375f) * x.y)) * (0.550000011920928955078125f + (0.449999988079071044921875f * max(0.0f, (-sign(x.x)) * n.x))));
                    float param_84 = x.y - 4.25f;
                    rgb += ((blue * 0.0900000035762786865234375f) * exp((-2.5f) * sq(param_84)));
                    if (surf == 5)
                    {
                        rgb *= (0.819999992847442626953125f + ((0.180000007152557373046875f * cos(x.y * 65.0f)) * (1.0f - smoothstep(0.014999999664723873138427734375f, 0.07999999821186065673828125f, aa))));
                    }
                }
            }
        }
    }
    float fade = exp((-0.054999999701976776123046875f) * hit);
    rgb *= fade;
    float fog = (1.0f - exp((-0.1599999964237213134765625f) * hit)) * exp((-0.04500000178813934326171875f) * hit);
    rgb += ((blue * 0.006000000052154064178466796875f) * fog);
    float rays = 0.0f;
    for (int i = 0; i < 2; i++)
    {
        float side = (float(i) * 2.0f) - 1.0f;
        float3 param_85 = o;
        float3 param_86 = d;
        float param_87 = hit;
        float param_88 = side;
        float param_89 = 0.23999999463558197021484375f;
        float3 param_90 = o;
        float3 param_91 = d;
        float param_92 = hit;
        float param_93 = side;
        float param_94 = 0.4900000095367431640625f;
        rays += ((0.62000000476837158203125f * beam(param_85, param_86, param_87, param_88, param_89)) + (0.37999999523162841796875f * beam(param_90, param_91, param_92, param_93, param_94)));
    }
    rgb += ((((lerp(blue, pink, 0.4799999892711639404296875f.xxx) * power) * 0.100000001490116119384765625f) * rays) * exp((-0.017999999225139617919921875f) * hit));
    c = float4(max(rgb, 0.0f.xxx), 1.0f);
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
