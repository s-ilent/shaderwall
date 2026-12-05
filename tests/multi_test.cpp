#include "multi_settings.h"
#include <cassert>
#include <iostream>
int main() {
    using namespace swmulti;
    unsigned n = 0;
    auto test = [&](bool yes) {assert(yes);++n; };
    auto reject = [&](const std::string& s) {try{(void)parse(s);return false;}catch(const std::runtime_error&){return true;} };
    auto c = parse("version=2\nmode=all\n[defaults]\nfps=20\nscale=0.5\n[monitor:dell]\ndevice=\\\\?\\DELL\nhdr=true\nshader=hdr.hlsl\n[monitor:spectrum]\ndevice=\\\\?\\EVE\nfps=10\nscale=0.25\n");
    test(c.all && c.outputs.size() == 2);
    test(c.outputs[0].settings.hdr);
    auto precision = parse("version=2\nmode=all\n[defaults]\nhigh_precision_sdr=true\n[monitor:standard]\ndevice=\\\\?\\STANDARD\nhigh_precision_sdr=false\n");
    test(precision.defaults.highPrecisionSDR && !precision.outputs[0].settings.highPrecisionSDR);
    auto packed = parse("version=2\nmode=all\n[defaults]\npacked_hdr=true\n[monitor:fp16]\ndevice=\\\\?\\FP16\npacked_hdr=false\n");
    test(packed.defaults.packedHDR && !packed.outputs[0].settings.packedHDR);
    test(same(packed, parse(serialize(packed))));
    test(serialize(parse(serialize(precision))) == serialize(precision));
    test(c.outputs[1].settings.hdr);
    test(c.outputs[1].settings.fps == 10 && c.outputs[1].settings.scale == .25);
    test(c.outputs[0].settings.fps == 20);
    test(c.outputs[0].settings.shader == "hdr.hlsl");
    test(c.outputs[1].settings.shader.empty());
    test(serialize(parse(serialize(c))) == serialize(c));
    auto old = parse("version=1\nshader=old.glsl\nmonitor=primary\nfps=17\nhdr=true\n");
    test(!old.all && old.outputs.size() == 1);
    test(old.outputs[0].settings.monitor == "primary" && old.outputs[0].settings.fps == 17 && old.outputs[0].settings.hdr);
    test(old.defaults.monitor == "primary" && old.defaults.shader == "old.glsl");
    test(serialize(parse(serialize(old))) == serialize(old));
    auto uni = parse(u8"\uFEFFversion=2\r\nmode=independent\r\n[monitor:星]\r\ndevice=\\\\?\\DELL\r\nshader=星/壁.glsl\r\n");
    test(uni.outputs[0].name == u8"星");
    test(uni.outputs[0].settings.shader == u8"星/壁.glsl");
    test(swsettings::resolve_shader(uni.outputs[0].settings, "config/multi.ini", "app") == std::filesystem::u8path(u8"config/星/壁.glsl"));
    std::string base = "version=2\nmode=all\n";
    for (auto bad : {"[defaults]\nfps=nan", "[defaults]\nscale=1.1", "[defaults]\ndevice=primary", "[defaults]\nunknown=1", "[defaults]\nhdr=1", "[defaults]\nfps=20\nfps=21", "[defaults]\n[defaults]", "[monitor:x]\nhdr=true", "[monitor:x]\ndevice=primary", "[monitor:]\ndevice=\\\\?\\X", "[monitor:x]\ndevice=\\\\?\\X\n[monitor:X]\ndevice=\\\\?\\Y", "[monitor:x]\ndevice=\\\\?\\X\n[monitor:y]\ndevice=\\\\?\\x", "[monitor:x]\ndevice=DISPLAY1", "[bogus]", "[monitor:x]\ndevice=\\\\?\\X\nshader=\xc0\x80"}) test(reject(base + bad + "\n"));
    test(reject("version=2\nmode=independent\n"));
    test(reject("version=2\nmode=span\n"));
    test(reject("version=3\nmode=all\n"));
    test(reject(std::string(65537, 'x')));
    test(same(c, parse(serialize(c))));
    auto changed = c;
    changed.defaults.gpuBudget = 12;
    test(!same(c, changed));
    changed = c;
    changed.adapterBudget = 12;
    test(!same(c, changed));
    changed = c;
    changed.outputs[0].settings.adaptiveResolution = true;
    test(!same(c, changed));
    changed = c;
    changed.outputs[0].name = "different";
    test(!same(c, changed));
    changed = c;
    std::swap(changed.outputs[0], changed.outputs[1]);
    test(!same(c, changed));
    changed = c;
    changed.outputs.pop_back();
    test(!same(c, changed));
    changed = c;
    changed.all = false;
    test(!same(c, changed));
    test(reject(base + "[defaults]\nmonitor=primary\n"));
    test(reject(base + "[monitor:x]\ndevice=\\\\?\\X\nmonitor=primary\n"));
    test(serialize(Config{}) == "version=2\nmode=all\n[defaults]\nshader=\nfps=20\nscale=0.5\nhdr=true\nhigh_precision_sdr=false\npacked_hdr=false\nadaptive_resolution=false\npause=true\nrecovery=true\npause_fullscreen=false\npause_gpu=true\npause_apps=\ngpu_budget=0\n");
    std::string full = base;
    for (size_t i = 0; i < maxOutputs; ++i) {
        const auto name = std::to_string(i);
        full += "[monitor:" + name + "]\ndevice=\\\\?\\display-" + name + "\n";
    }
    test(parse(full).outputs.size() == maxOutputs);
    test(parse(serialize(parse(full))).outputs.size() == maxOutputs);
    test(reject(full + "[monitor:extra]\ndevice=\\\\?\\extra\n"));
    test(lookup({"a", "B"}, "b") == 1);
    test(lookup({"B", "b"}, "b") == -1);
    test(lookup({"A"}, "b") == -1);
    test(lookup({""}, "") == -1);
    test(startup_command(L"C:\\Program Files\\ShaderWall.exe") == L"\"C:\\Program Files\\ShaderWall.exe\"");
    for (auto exe : {std::wstring(), std::wstring(L"bad\"path"), std::wstring(261, L'x')}) {
        bool failed = false;
        try {
            (void)startup_command(exe);
        } catch (...) {
            failed = true;
        }
        test(failed);
    }
    std::cout << "PASS: " << n << " multi-profile and startup command assertions\n";
}
