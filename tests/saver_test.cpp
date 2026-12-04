#include "saver_policy.h"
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
    auto c = parse("version=1\n");
    ok(c.fps == 20 && c.scale == .5 && !c.advanced && c.sdr.empty());
    c = parse("\xef\xbb\xbf"
              "version=1\r\nfps=30\r\nscale=0.25\r\nhdr=true\r\n");
    ok(c.fps == 30 && c.scale == .25 && c.advanced);
    ok(serialize(parse(serialize(c))) == serialize(c));
#ifdef _WIN32
    c.sdr = u8"C:\\shaders\\\u65e5\u672c.hlsl";
    c.hdr = "C:\\a.swp";
#else
    c.sdr = u8"/shaders/\u65e5\u672c.hlsl";
    c.hdr = "/a.swp";
#endif
    ok(parse(serialize(c)).sdr == c.sdr);
    ok(parse(serialize(c)).hdr == c.hdr);
    for (const std::string s : {"", "version=2\n", "version=1\nfps=0\n", "version=1\nfps=nan\n", "version=1\nscale=2\n", "version=1\nhdr=yes\n", "version=1\nhdr=true\nhdr=false\n", "version=1\nunknown=x\n", "version=1\nsdr_shader=relative.hlsl\n", "version=1\nsdr_shader=a.glsl\n", "version=1\nsdr_shader=bad\tpath\n"}) rejects([&] { parse(s); });
    rejects([] { parse(std::string(swsettings::max_bytes + 1, 'x')); });
    ok(!moved(0, 0, 3, -3));
    ok(moved(0, 0, 4, 0));
    ok(moved(-10, -4, -10, 0));
    ok(moved(INT32_MIN, INT32_MAX, INT32_MAX, INT32_MIN));
    std::cout << "PASS " << n << " screensaver policy assertions\n";
}
