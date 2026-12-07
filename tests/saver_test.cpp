#include "saver_policy.h"
#include "utf8_path.h"
#include <iostream>
#include <stdexcept>
using namespace swsaver;
int main() {
    unsigned n = 0;
    auto ok = [&](bool b) {++n;if(!b)throw std::runtime_error("assertion "+std::to_string(n)); };
    auto rejects = [&](auto f) {bool bad=false;try{f();}catch(const std::exception&){bad=true;}ok(bad); };
    ok(parse_args({}).mode == Mode::Config);
    ok(parse_args({L"/S"}).mode == Mode::Full);
    ok(parse_args({L"-s"}).mode == Mode::Full);
    ok(parse_args({L"/c"}).parent == 0);
    ok(parse_args({L"/C:42"}).parent == 42);
    ok(parse_args({L"/c", L"42"}).parent == 42);
    ok(parse_args({L"/p", L"123456789"}).parent == 123456789);
    ok(parse_args({L"/P:0xAb"}).parent == 171);
    ok(parse_args({L"/p:3"}).mode == Mode::Preview);
    for (auto a : std::vector<std::vector<std::wstring>>{{L"/p"}, {L"/p:0"}, {L"/p:-1"}, {L"/p:0x"}, {L"/p:xyz"}, {L"/s", L"1"}, {L"/a"}, {L"/c:"}, {L"/p:1", L"2"}, {L"/p:99999999999999999999999999999999"}}) rejects([&] { parse_args(a); });
    auto c = parse("version=2\n");
    ok(c.fps == 20 && c.scale == .5 && c.allowHDR && c.packedHDR && c.shader.empty());
    for (double fps : {60., 120., 144., 240., 360., 1000.}) {
        auto high = c;
        high.fps = fps;
        ok(parse(serialize(high)).fps == fps);
    }
    rejects([] { parse("version=2\nfps=1000.01\n"); });
    auto fp16 = parse("version=2\npacked_hdr=false\n");
    ok(!fp16.packedHDR && !same(c, fp16) && same(fp16, parse(serialize(fp16))));
    rejects([] { parse("version=2\npacked_hdr=1\n"); });
    c = parse("\xef\xbb\xbf"
              "version=2\r\nfps=30\r\nscale=0.25\r\nhdr=false\r\n");
    ok(c.fps == 30 && c.scale == .25 && !c.allowHDR);
    ok(serialize(parse(serialize(c))) == serialize(c));
#ifdef _WIN32
    c.shader = swutf8::bytes(u8"C:\\shaders\\\u65e5\u672c.hlsl");
#else
    c.shader = swutf8::bytes(u8"/shaders/\u65e5\u672c.hlsl");
#endif
    c.parameters = {{"gain", .5f}, {"enabled", true}};
    ok(same(c, parse(serialize(c))));
    c.parameters.clear();
    ok(parse(serialize(c)).shader == c.shader);
    ok(!parse(serialize(c)).allowHDR);
    c.shader = swutf8::path(std::filesystem::path(swutf8::widen(c.shader)).replace_extension(".swp"));
    ok(parse(serialize(c)).shader == c.shader);
    c.shader = swutf8::path(std::filesystem::path(swutf8::widen(c.shader)).replace_extension(".glsl"));
    rejects([&] { serialize(c); });
    ok(parse(serialize(Config{})).shader.empty() && parse(serialize(Config{})).allowHDR);
    for (const std::string s : {"", "version=1\n", "version=3\n", "version=2\nfps=0\n", "version=2\nfps=nan\n", "version=2\nscale=2\n", "version=2\nhdr=yes\n", "version=2\nhdr=true\nhdr=false\n", "version=2\nunknown=x\n", "version=2\nshader='relative.hlsl'\n", "version=2\nshader='a.glsl'\n", "version=2\nshader='bad\tpath'\n", "version=2\nsdr_shader=''\n", "version=2\nhdr_shader=''\n", "version=2\nshader=''\nshader=''\n"}) rejects([&] { parse(s); });
    rejects([] { parse(std::string(swsettings::max_bytes + 1, 'x')); });
    ok(!moved(0, 0, 3, -3));
    ok(moved(0, 0, 4, 0));
    ok(moved(-10, -4, -10, 0));
    ok(moved(INT32_MIN, INT32_MAX, INT32_MAX, INT32_MIN));
    std::cout << "PASS " << n << " screensaver policy assertions\n";
}
