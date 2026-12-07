#include "authored_color.h"
#include "utf8_path.h"
#include <cassert>
#include <iostream>
using namespace swparam;
int main() {
    unsigned count = 0;
    auto ok = [&](bool b) { assert(b); ++count; };
    auto rejects = [&](auto f) {
        bool rejected = false;
        try {
            f();
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        ok(rejected);
    };
    const std::string body = "void mainImage(out float4 c, float2 p) { c = 1; }\n";
    const auto metadata = swcolor::authored_metadata(
        "\xef\xbb\xbf// @shaderwall hdr\r\n"
        "// @shaderwall gamut rec2020\n"
        "// @shaderwall param float flow 0.36 0.05 0.9 \"Flow speed\"\n"
        "// @shaderwall param int samples 9 3 12 \"Spectral samples\"\n"
        "// @shaderwall param bool glints true \"Glints\"\n"
        "// @shaderwall param enum film 1 \"Film\" \"Pure\" \"Oil\" \"Soap\" \"Dichroic\"\n"
        "// @shaderwall param color tint 0.05 0.35 0.5 \"Tint\"\n"
        "// @shaderwall cursor\n" +
        body);
    const auto& s = metadata.schema;
    ok(metadata.description.color == swcolor::AuthoredColor::HDR_linear);
    ok(metadata.description.gamut == swcolor::Gamut::Rec2020);
    ok(s.parameters.size() == 5 && s.cursor && !s.empty());
    ok(s.parameters[0].key == "flow" && s.parameters[0].label == "Flow speed");
    ok(std::get<float>(s.parameters[0].initial) == .36f);
    ok(valid(s.parameters[0], .05f) && valid(s.parameters[0], .9f));
    ok(!valid(s.parameters[0], 1.f) && !valid(s.parameters[0], int32_t(1)));
    ok(!valid(s.parameters[0], std::numeric_limits<float>::quiet_NaN()));
    ok(valid(s.parameters[1], int32_t(3)) && valid(s.parameters[1], int32_t(12)) && !valid(s.parameters[1], int32_t(13)));
    ok(valid(s.parameters[2], false) && !valid(s.parameters[2], int32_t(1)));
    ok(s.parameters[3].options[1] == "Oil" && !valid(s.parameters[3], int32_t(-1)) && !valid(s.parameters[3], int32_t(4)));
    ok(valid(s.parameters[4], Color{0, 1, .5f}) && !valid(s.parameters[4], Color{0, 1.01f, 0}));
    const auto packed = defaults(s);
    ok(packed.size() == 5 && packed[0].words[0] == bits(.36f));
    ok(packed[1].words[0] == 9 && packed[2].words[0] == 1 && packed[3].words[0] == 1);
    ok(packed[4].words[0] == bits(srgb_to_linear(.05f)) && packed[4].words[2] == bits(srgb_to_linear(.5f)));
    ok(std::abs(srgb_to_linear(.5f) - .21404114f) < 1e-6f);
    for (const auto& p : packed) ok(p.words[3] == 0);
    ok(packed[0].words[1] == 0 && packed[0].words[2] == 0);
    ok(pack(s.parameters[2], false).words[0] == 0);
    rejects([&] { (void)pack(s.parameters[0], 2.f); });
    auto a = pack_overrides(s, {{"flow", .5f}, {"glints", false}});
    auto b = pack_overrides(s, {{"flow", .6f}, {"film", int32_t(2)}});
    ok(a[0].words[0] == bits(.5f) && b[0].words[0] == bits(.6f));
    ok(a[2].words[0] == 0 && b[2].words[0] == 1 && b[3].words[0] == 2);
    ok(defaults(s)[0].words[0] == bits(.36f));
    rejects([&] { (void)pack_overrides(s, {{"flow", .5f}, {"flow", .6f}}); });
    rejects([&] { (void)pack_overrides(s, {{"missing", 1.f}}); });
    rejects([&] { (void)pack_overrides(s, {{"film", 2.f}}); });
    auto negative = swcolor::authored_metadata("// @shaderwall param int signedValue -2 -4 0 \"Signed\"\n");
    ok(defaults(negative.schema)[0].words[0] == 0xfffffffeu);
    auto code = hlsl(s);
    ok(code.find("register(b3)") != std::string::npos && code.find("register(b4)") != std::string::npos);
    ok(code.find("float swParam_flow : packoffset(c0.x)") != std::string::npos);
    ok(code.find("int swParam_samples : packoffset(c1.x)") != std::string::npos);
    ok(code.find("uint swParam_glints : packoffset(c2.x)") != std::string::npos);
    ok(code.find("int swParam_film : packoffset(c3.x)") != std::string::npos);
    ok(code.find("float3 swParam_tint : packoffset(c4.x)") != std::string::npos);
    const auto empty = swcolor::authored_metadata(body);
    ok(empty.schema.empty() && hlsl(empty.schema).empty());
    ok(swcolor::authored_color(body) == swcolor::AuthoredColor::SDR_sRGB);
    ok(swcolor::authored_color("// @shaderwall encoding linear\n" + body) == swcolor::AuthoredColor::SDR_linear);
    ok(swcolor::authored_color("// @shaderwall hdr\n" + body) == swcolor::AuthoredColor::HDR_linear);
    ok(swcolor::authored_metadata("/* // @shaderwall cursor */\n" + body).schema.empty());
    ok(swcolor::authored_metadata("// @shaderwall param float a 1 0 2 \"A\"\n// @shaderwall param bool A false \"B\"\n").schema.parameters.size() == 2);
    auto quoted = swcolor::authored_metadata(swutf8::bytes(u8"// @shaderwall param bool a true \"日本語 \\\"quoted\\\" \\\\ slash\"\r\n"));
    ok(quoted.schema.parameters[0].label == swutf8::bytes(u8"日本語 \"quoted\" \\ slash"));
    ok(swcolor::authored_metadata("// @shaderwall param float a \\\n1 0 2 \"A\"\n").schema.parameters.size() == 1);
    rejects([&] { (void)swcolor::authored_description("// @shaderwall cursor\n" + body); });
    rejects([&] { (void)swcolor::authored_description("// @shaderwall param bool a true \"A\"\n" + body); });
    for (const std::string invalid : {
             "// @shaderwall param", "// @shaderwall cursor yes", "// @shaderwall cursor\n// @shaderwall cursor",
             "// @shaderwall param float 1a 0 0 1 \"A\"", "// @shaderwall param float a-b 0 0 1 \"A\"",
             "// @shaderwall param float a 0 1 -1 \"A\"", "// @shaderwall param float a 2 0 1 \"A\"",
             "// @shaderwall param float a nan 0 1 \"A\"", "// @shaderwall param float a inf 0 1 \"A\"",
             "// @shaderwall param float a 1e99 0 1 \"A\"", "// @shaderwall param float a 1x 0 1 \"A\"",
             "// @shaderwall param float a 0x1p0 0 1 \"A\"", "// @shaderwall param float a 1,0 0 1 \"A\"",
             "// @shaderwall param float a 0 0 1 A", "// @shaderwall param float a 0 0 1 \"\"",
             "// @shaderwall param float a 0 0 1 \"A", "// @shaderwall param float a 0 0 1 \"A\"x",
             "// @shaderwall param float a 0 0 1 \"A\\q\"", "// @shaderwall param float a 0 0 1 \"A\tB\"",
             "// @shaderwall param float a 0 0 1 \"\xc0\x80\"", "// @shaderwall param float a 0 0 1 \"\xed\xa0\x80\"",
             "// @shaderwall param int a 1.5 0 2 \"A\"", "// @shaderwall param int a 2147483648 0 2 \"A\"",
             "// @shaderwall param bool a 1 \"A\"", "// @shaderwall param enum a 1 \"A\" \"Only\"",
             "// @shaderwall param enum a 0 \"A\" \"X\" \"X\"", "// @shaderwall param color a 0 0 1.1 \"A\"",
             "// @shaderwall param bool a true \"A\"\n// @shaderwall param bool a false \"B\"",
             "/* note */ // @shaderwall cursor", "// @shaderwall unknown", "// @shaderwall hdr yes",
             "// @shaderwall hdr\n// @shaderwall hdr", "// @shaderwall gamut rec2020",
             "// @shaderwall encoding linear\n// @shaderwall encoding linear", "/* unterminated"}) {
        rejects([&] { (void)swcolor::authored_metadata(invalid); });
    }
    rejects([&] { (void)swcolor::authored_metadata(body + "// @shaderwall cursor\n"); });
    rejects([&] { (void)swcolor::authored_metadata("// @shaderwall param bool a true \"" + std::string(97, 'x') + "\"\n"); });
    std::string many;
    for (unsigned i = 0; i < maxParams; ++i) many += "// @shaderwall param bool p" + std::to_string(i) + " true \"P\"\n";
    ok(swcolor::authored_metadata(many).schema.parameters.size() == maxParams);
    rejects([&] { (void)swcolor::authored_metadata(many + "// @shaderwall param bool extra true \"Extra\"\n"); });
    rejects([&] { (void)swcolor::authored_metadata("// @shaderwall cursor" + std::string(maxMetadataBytes, ' ') + "\n"); });
    auto cursor = cursor_at(-1920, 0, -1920, 0, 0, 1080, 960, 540, 9, true);
    ok(cursor.valid == 1 && cursor.buttons == 1 && cursor.x == .25f && cursor.y == 539.75f);
    cursor = cursor_at(-1, 1079, -1920, 0, 0, 1080, 960, 540, 6, true);
    ok(cursor.valid == 1 && cursor.buttons == 6 && cursor.x == 959.75f && cursor.y == .25f);
    ok(!cursor_at(0, 0, -1920, 0, 0, 1080, 960, 540, 7, true).valid);
    ok(!cursor_at(-1, 1080, -1920, 0, 0, 1080, 960, 540, 7, true).valid);
    cursor = cursor_at(-1, 5, -1920, 0, 0, 1080, 960, 540, 7, false);
    ok(!cursor.valid && !cursor.buttons && cursor.x == 0 && cursor.y == 0);
    ok(!cursor_at(1, 1, 0, 0, 0, 2, 10, 10, 0, true).valid);
    ok(!cursor_at(1, 1, 0, 0, 2, 2, 0, 10, 0, true).valid);
    cursor = cursor_at(3840, -2160, 3840, -2160, 7680, 0, 1536, 864, 0, true);
    ok(cursor.valid && std::abs(cursor.x - .2f) < 1e-6f && std::abs(cursor.y - 863.8f) < 1e-4f);
    std::cout << "PASS: " << count << " shader metadata, packing and cursor geometry assertions\n";
}
