#include "settings.h"
#include "recovery_policy.h"
#include <cassert>
#include <iostream>
#include <vector>
using namespace swsettings;
int main() {
    unsigned passed = 0;
    auto test = [&](bool ok) {assert(ok);++passed; };
    auto bad = [&](const std::string& value) {try{(void)parse(value);return false;}catch(const std::runtime_error&){return true;} };
    const auto d = parse("version=1\n");
    test(d.fps == 20 && d.scale == .5 && !d.hdr && d.pause && d.recovery && d.shader.empty() && d.monitor == "primary");
    auto s = parse(u8"\uFEFF# comment\r\nversion=1\r\nshader=shader folder/星=abc #.glsl\r\nfps=23.75\r\nscale=0.375\r\nhdr=true\r\npause=false\r\nrecovery=false\r\nmonitor=\\\\?\\DISPLAY#DELL#1\r\n");
    test(s.shader == u8"shader folder/星=abc #.glsl");
    test(s.fps == 23.75 && s.scale == .375 && s.hdr && !s.pause && !s.recovery);
    test(s.monitor == "\\\\?\\DISPLAY#DELL#1");
    test(serialize(parse(serialize(s))) == serialize(s));
    test(resolve_shader(s, "config/settings.ini", "app") == std::filesystem::u8path(u8"config/shader folder/星=abc #.glsl"));
    test(resolve_shader(d, "config/settings.ini", "app") == std::filesystem::path("app/shaders/aurora.hlsl"));
    auto h = d;
    h.hdr = true;
    test(resolve_shader(h, "config/settings.ini", "app") == std::filesystem::path("app/shaders/hdr-aurora.hlsl"));
    for (const auto* suffix : {"fps=nan", "fps=inf", "fps=60.01", "fps=0", "fps=20x", "fps= 20", "fps=20 ", "scale=0.01", "scale=1.1", "pause=1", "recovery=yes", "hdr=TRUE", "version=1", "monitor=DISPLAY1", "monitor=", "unknown=x", "shader=a\tb", "shader=\xc0\x80", "shader=\xed\xa0\x80", "shader=\xf4\x90\x80\x80", "shader=\xf0\x9f", "fps=20\nfps=21", "bad"}) test(bad(std::string("version=1\n") + suffix + "\n"));
    test(bad("version=2\n"));
    test(bad("fps=20\n"));
    test(bad(""));
    test(bad(std::string("version=1\nshader=a") + std::string("\0b", 2)));
    test(bad(std::string(max_bytes + 1, 'x')));
    auto bytes = serialize(d);
    test(parse(bytes).shader.empty());
    // All fields are part of the same cheap equality used by the editor.
    test(same(d, parse(serialize(d))));
    auto different = [&](auto member, auto value) {auto changed=d;changed.*member=value;test(!same(d,changed)&&!same(changed,d)); };
    different(&Settings::shader, std::string("other.hlsl"));
    different(&Settings::monitor, std::string("\\\\?\\DISPLAY#OTHER"));
    different(&Settings::fps, 21.);
    different(&Settings::scale, .25);
    different(&Settings::hdr, true);
    different(&Settings::pause, false);
    different(&Settings::recovery, false);
    different(&Settings::adaptiveResolution, true);
    different(&Settings::pauseFullscreen, true);
    different(&Settings::pauseGpu, false);
    different(&Settings::pauseApps, std::string("test.exe"));
    different(&Settings::gpuBudget, 25.);
    different(&Settings::fps, std::numeric_limits<double>::quiet_NaN());
    test(serialize(d) == "version=1\nshader=\nmonitor=primary\nfps=20\nscale=0.5\nhdr=false\nadaptive_resolution=false\npause=true\nrecovery=true\npause_fullscreen=false\npause_gpu=true\npause_apps=\ngpu_budget=0\n");
    test(bad("version=1\ndevice=primary\n"));
    using namespace swrecovery;
    Retry r;
    std::vector<unsigned> delays{1000, 2000, 4000, 8000, 8000, 8000, 8000, 8000};
    for (auto ms : delays) {
        test(!r.exhausted() && r.delay_ms() == ms);
        r.attempted();
    }
    test(r.exhausted());
    r.healthy(std::chrono::seconds(29));
    test(r.exhausted());
    r.healthy(std::chrono::seconds(30));
    test(r.attempts == 0 && !r.exhausted() && r.delay_ms() == 1000);
    // Missing and duplicate physical monitor identities must never select a different monitor.
    auto match = [](const std::string& id) { return id == "target"; };
    test(unique_index(std::vector<std::string>{"other", "target"}, match) == 1);
    test(unique_index(std::vector<std::string>{"target", "other"}, match) == 0);
    test(unique_index(std::vector<std::string>{"other"}, match) == -1);
    test(unique_index(std::vector<std::string>{"target", "target"}, match) == -1);
    test(unique_index(std::vector<std::string>{}, match) == -1);
    std::cout << "PASS: " << passed << " settings and recovery policy assertions\n";
}
