#include "settings.h"
#include "cli.h"
#include "recovery_policy.h"
#include "utf8_path.h"
#include <cassert>
#include <iostream>
#include <vector>
using namespace swsettings;

int main() {
    unsigned passed = 0;
    auto test = [&](bool ok) {assert(ok);++passed; };
    auto bad = [&](const std::string& value) {try{(void)parse(value);return false;}catch(const std::runtime_error&){return true;} };
    const auto d = parse("version=1\n");
    test(d.fps == 20 && d.scale == .5 && d.hdr && d.pause && d.recovery && d.shader.empty() && d.monitor == "primary");
    auto s = parse(swutf8::bytes(u8"\uFEFF# comment\r\nversion=1\r\nshader='shader folder/星=abc #.glsl'\r\nfps=23.75\r\nscale=0.375\r\nhdr=true\r\npause=false\r\nrecovery=false\r\nmonitor='\\\\?\\DISPLAY#DELL#1'\r\n"));
    test(s.shader == swutf8::bytes(u8"shader folder/星=abc #.glsl"));
    test(s.fps == 23.75 && s.scale == .375 && s.hdr && !s.pause && !s.recovery);
    test(s.monitor == "\\\\?\\DISPLAY#DELL#1");
    test(serialize(parse(serialize(s))) == serialize(s));
    test(resolve_shader(s, "config/settings.toml", "app") == std::filesystem::path(u8"config/shader folder/星=abc #.glsl"));
    test(resolve_shader(d, "config/settings.toml", "app") == std::filesystem::path("app/shaders/aurora.hlsl"));
    auto h = d;
    h.hdr = false;
    test(resolve_shader(h, "config/settings.toml", "app") == std::filesystem::path("app/shaders/aurora.hlsl"));
    // A catalogue decides the built-in default and resolves bundled ids. The
    // stored value stays the id, so a bundled update reaches the profile.
    test(resolve_shader(d, "config/settings.toml", "app", "app/shaders/silk.hlsl", {}) == std::filesystem::path("app/shaders/silk.hlsl"));
    auto bundled = d;
    bundled.shader = "bundled:spectra-fire";
    test(is_bundled(bundled.shader) && bundled_id(bundled.shader) == "spectra-fire");
    test(resolve_shader(bundled, "config/settings.toml", "app", "app/shaders/aurora.hlsl", "app/shaders/spectra-fire.hlsl") == std::filesystem::path("app/shaders/spectra-fire.hlsl"));
    bool unknown_bundled = false;
    try {
        (void)resolve_shader(bundled, "config/settings.toml", "app", "app/shaders/aurora.hlsl", {});
    } catch (const std::runtime_error&) {
        unknown_bundled = true;
    }
    test(unknown_bundled);
    test(parse(serialize(bundled)).shader == "bundled:spectra-fire");
    test(parse("version=1\nshader='bundled:silk'\n").shader == "bundled:silk");
    for (const auto* bad_id : {"version=1\nshader='bundled:'\n", "version=1\nshader='bundled:SILK'\n", "version=1\nshader='bundled:a b'\n"}) test(bad(bad_id));
    for (const auto* suffix : {"fps=nan", "fps=inf", "fps=1000.01", "fps=0", "fps=20x", "scale=0.01", "scale=1.1", "pause=1", "recovery=yes", "hdr=TRUE", "version=1", "monitor='DISPLAY1'", "monitor=''", "unknown=x", "shader='a\tb'", "shader='\xc0\x80'", "shader='\xed\xa0\x80'", "shader='\xf4\x90\x80\x80'", "shader='\xf0\x9f'", "fps=20\nfps=21", "bad"}) test(bad(std::string("version=1\n") + suffix + "\n"));
    for (double fps : {60., 120., 144., 240., 360., 1000.}) {
        auto high = d;
        high.fps = fps;
        test(parse(serialize(high)).fps == fps);
    }
    test(parse("version = 1\nfps = 20 # comment\n").fps == 20);
    test(bad("version=2\n"));
    test(bad("fps=20\n"));
    test(bad(""));
    test(bad(std::string("version=1\nshader='a'") + std::string("\0b", 2)));
    test(bad(std::string(max_bytes + 1, 'x')));
    auto apps = parse("version=1\npause_apps=['Game.exe', 'Other Game.exe']\n");
    test(apps.pauseApps == "Game.exe;Other Game.exe");
    test(same(apps, parse(serialize(apps))));
    for (const auto* badApps : {"pause_apps='Game.exe'", "pause_apps=[1]", "pause_apps=['Game.exe;Other.exe']", "pause_apps=['']"}) test(bad(std::string("version=1\n") + badApps));
    auto typed = parse("version=1\n[parameters]\ngain=0.75\ncount=3\nactive=true\ntint=[0.1,0.2,0.3]\n");
    test(typed.parameters.size() == 4);
    test(same(typed, parse(serialize(typed))));
    auto reversed = typed;
    std::reverse(reversed.parameters.begin(), reversed.parameters.end());
    test(same(typed, reversed));
    reversed.parameters.clear();
    test(!same(typed, reversed));
    for (auto invalid : {"gain=nan", "gain=inf", "gain=1e100", "count=2147483648", "tint=[1,0,2]", "tint=[0,1]", "bad-key=true"}) test(bad(std::string("version=1\n[parameters]\n") + invalid));
    // An enum choice is stored as its option label so a later reorder keeps the
    // meaning. The storage layer accepts any well-formed label because the shader
    // may be missing; only the schema can say whether it names a real option.
    const auto labelled = parse("version=1\n[parameters]\nname='wrong'\n");
    test(labelled.parameters.size() == 1 && std::holds_alternative<std::string>(labelled.parameters.front().second));
    test(same(labelled, parse(serialize(labelled))));
    test(bad(std::string("version=1\n[parameters]\nname='") + std::string(120, 'x') + "'"));
    auto bytes = serialize(d);
    test(parse(bytes).shader.empty());
    // All fields are part of the same cheap equality used by the editor.
    test(same(d, parse(serialize(d))));
    auto different = [&](auto member, auto value) {auto changed=d;changed.*member=value;test(!same(d,changed)&&!same(changed,d)); };
    different(&Settings::shader, std::string("other.hlsl"));
    different(&Settings::monitor, std::string("\\\\?\\DISPLAY#OTHER"));
    different(&Settings::fps, 21.);
    different(&Settings::scale, .25);
    different(&Settings::hdr, false);
    different(&Settings::highPrecisionSDR, true);
    different(&Settings::packedHDR, false);
    test(parse("version=1\npacked_hdr=true\n").packedHDR);
    test(!parse("version=1\npacked_hdr=false\n").packedHDR);
    test(d.packedHDR && bad("version=1\npacked_hdr=1\n"));
    test(parse("version=1\nhigh_precision_sdr=true\n").highPrecisionSDR);
    test(!d.highPrecisionSDR && bad("version=1\nhigh_precision_sdr=1\n"));
    different(&Settings::pause, false);
    different(&Settings::recovery, false);
    different(&Settings::adaptiveResolution, true);
    different(&Settings::cursorInput, true);
    test(!d.cursorInput);
    auto cursor = parse("version=1\ncursor_input=true\n");
    test(cursor.cursorInput && same(cursor, parse(serialize(cursor))));
    test(!parse("version=1\ncursor_input=false\n").cursorInput);
    test(bad("version=1\ncursor_input=1\n"));
    different(&Settings::pauseFullscreen, true);
    different(&Settings::pauseGpu, false);
    different(&Settings::pauseApps, std::string("test.exe"));
    different(&Settings::gpuBudget, 25.);
    different(&Settings::fps, std::numeric_limits<double>::quiet_NaN());
    test(same(d, parse(serialize(d))));
    test(bad("version=1\ndevice='primary'\n"));
    auto rejects_cli = [&](auto f) {bool rejected=false;try{f();}catch(const std::runtime_error&){rejected=true;}test(rejected); };
    test(swcli::number(L"17.5") == 17.5);
    test(swcli::number(L".375") == .375);
    test(swcli::number(L"2e1") == 20);
    test(swcli::number(L"+20") == 20);
    test(swcli::integer(L"-1") == -1);
    test(swcli::integer(std::to_wstring(std::numeric_limits<int>::max())) == std::numeric_limits<int>::max());
    for (auto v : {L"", L" 20", L"20 ", L"20x", L"nan", L"inf", L"0x1p4", L"20,5", L"1e9999"}) rejects_cli([&] { (void)swcli::number(v); });
    for (auto v : {L"", L" 1", L"1 ", L"1x", L"1.5", L"1e1", L"9999999999999999999999"}) rejects_cli([&] { (void)swcli::integer(v); });
    auto with_args = [](std::vector<std::wstring> args, auto f) {
        std::vector<wchar_t*> argv;
        for (auto& arg : args) argv.push_back(arg.data());
        return f(static_cast<int>(argv.size()), argv.data());
    };
    auto multi = [&](std::vector<std::wstring> args) { return with_args(std::move(args), swcli::requests_multi); };
    test(!multi({L"ShaderWall", L"--shader", L"C:/a --multi.hlsl", L"--print-settings"}));
    test(multi({L"ShaderWall", L"--shader", L"C:/a.hlsl", L"--multi"}));
    test(!multi({L"ShaderWall", L"--pause-apps", L"", L"--print-settings"}));
    test(multi({L"ShaderWall", L"--fps", L"20", L"--quiet"}));
    rejects_cli([&] { (void)multi({L"ShaderWall", L"--shader", L"--multi"}); });
    rejects_cli([&] { (void)multi({L"ShaderWall", L"--monitor", L""}); });
    rejects_cli([&] { (void)multi({L"ShaderWall", L"--config"}); });
    test(with_args({L"ShaderWall", L"--pause-apps", L""}, [](int argc, wchar_t** argv) {int i=1;return swcli::value(argc,argv,i,true).empty()&&i==2; }));
    test(with_args({L"ShaderWall", L"--shader", L"./--file.hlsl"}, [](int argc, wchar_t** argv) {int i=1;return swcli::value(argc,argv,i)==L"./--file.hlsl"; }));
    for (unsigned mask = 0; mask < 8; ++mask) test(swcli::conflicting_commands((mask & 1) != 0, (mask & 2) != 0, (mask & 4) != 0) == (mask == 3 || mask >= 5));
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
