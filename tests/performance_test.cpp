#include "performance_policy.h"
#include "workload_policy.h"
#include "multi_settings.h"
#include "pacing.h"
#include "utf8_path.h"
#include <cassert>
#include <iostream>
#include <limits>
int main() {
    using namespace swperf;
    unsigned n = 0;
    auto test = [&](bool b) {assert(b);++n; };
    auto reject = [&](const std::string& x) {try{(void)names(x);return false;}catch(const std::runtime_error&){return true;} };
    test(names("").empty());
    test(names("Game.EXE;Game Two.exe;ShaderWall.scr").size() == 3);
    test(names(swutf8::bytes(u8"星.exe"))[0] == swutf8::bytes(u8"星.exe"));
    for (auto x : {"x", ".exe", "a.exe;", ";a.exe", "a.exe;;b.exe", "C:\\game.exe", "a/b.exe", "*.exe", "a.exe ", " a.exe", "a\t.exe", "a.dll"}) test(reject(x));
    test(reject(std::string(4097, 'x')));
    Budget b;
    b.reset(120, 0);
    test(b.recap(60) && b.rate == 60);
    test(b.recap(120) && b.rate == 120);
    b.reset(120, 50);
    test(b.observe(1, 1) && b.rate == 50);
    test(!b.recap(60) && b.rate == 50 && b.estimate == 1);
    test(!b.recap(120) && b.rate == 50);
    test(b.recap(30) && b.rate == 30 && b.lastSample == 1);
    test(!b.recap(120) && b.rate == 30);
    test(swrefresh::effective(120, 60) == 60);
    test(swrefresh::effective(120, 144) == 120);
    test(swrefresh::effective(120, 0) == 60);
    b.reset(20, 50);
    test(b.enabled() && b.rate == 20);
    test(b.observe(0, 10) && b.rate == 5);
    test(!b.observe(0, 100) && b.rate == 5);
    test(!b.observe(1, std::numeric_limits<double>::quiet_NaN()));
    test(b.observe(1, 20) && b.rate == 2.5);
    test(!b.observe(0, 100));
    test(b.estimate == 20);
    for (uint64_t i = 2; i < 65; ++i) b.observe(i, .1);
    test(b.rate > 2.5 && b.rate <= 20);
    test(b.estimate < 1);
    test(b.observe(65, 500) && b.rate == .25 && b.floor_limited());
    b.reset(60, 50, 100);
    test(!b.observe(99, 100));
    test(b.observe(100, 5) && b.rate == 10);
    b.reset(20, 0);
    test(!b.enabled() && !b.observe(0, 100) && b.rate == 20);
    b.reset(1, 1000);
    test(!b.observe(1, 0) && b.rate == 1);
    PauseLatch p;
    auto t = Clock::time_point{};
    using namespace std::chrono;
    test(p.update(0, t) == 0);
    test(p.update(1, t) == 1);
    test(p.update(3, t + milliseconds(100)) == 3);
    test(p.update(2, t + milliseconds(200)) == 2);
    test(p.update(0, t + milliseconds(699)) == 2);
    test(p.update(0, t + milliseconds(700)) == 0);
    test(p.update(1, t + seconds(1)) == 1);
    test(p.update(0, t + seconds(2)) == 0);
    auto s = swsettings::parse("version=1\npause_fullscreen=false\npause_apps=['Game.exe','Other.exe']\ngpu_budget=50\n");
    test(!s.pauseFullscreen && s.gpuBudget == 50 && names(s.pauseApps).size() == 2);
    test(swsettings::serialize(swsettings::parse(swsettings::serialize(s))) == swsettings::serialize(s));
    auto old = swsettings::parse("version=1\n");
    test(!old.pauseFullscreen && old.pauseGpu && old.pauseApps.empty() && old.gpuBudget == 0);
    auto c = swmulti::parse("version=2\nmode='all'\n[defaults]\ngpu_budget=30\npause_apps=['game.exe']\n[[monitors]]\nname='a'\ndevice='\\\\?\\ID'\ngpu_budget=10\n");
    test(c.defaults.gpuBudget == 30 && c.outputs[0].settings.gpuBudget == 10 && c.outputs[0].settings.pauseApps == "game.exe");
    test(swmulti::serialize(swmulti::parse(swmulti::serialize(c))) == swmulti::serialize(c));
    test(swmulti::migrate(s).outputs[0].settings.pauseApps == s.pauseApps);
    for (auto x : {"gpu_budget=-1", "gpu_budget=1001", "gpu_budget=nan", "pause_fullscreen=1", "pause_gpu=1", "pause_apps=['*.exe']"}) {
        bool bad = false;
        try {
            (void)swsettings::parse(std::string("version=1\n") + x);
        } catch (...) {
            bad = true;
        }
        test(bad);
    }
    test(rendering_pid(L"pid_4321_luid_0x00000000_0x00012345_phys_0_eng_0_engtype_3D") == 4321);
    test(rendering_pid(L"pid_7_luid_0x0_0x1_phys_0_eng_2_engtype_Compute_0") == 7);
    test(rendering_pid(L"pid_8_luid_0x0_0x1_phys_0_eng_2_engtype_CUDA") == 8);
    test(rendering_pid(L"pid_9_luid_0x0_0x1_phys_0_eng_2_engtype_3D#1") == 9);
    for (auto x : {L"pid_0_luid_0x0_engtype_3D", L"pid_4294967296_luid_0x0_engtype_3D", L"pid__luid_0x0_engtype_3D", L"pid_7_luid_0x0_engtype_VideoDecode", L"pid_7_luid_0x0_engtype_Copy", L"pid_7_luid_0x0_engtype_3Dfake", L"pid_7_bad_engtype_3D", L"pid_7_luid_0x0", L"_Total"}) test(rendering_pid(x) == 0);
    test(!competing_engine(2.99, foreground_threshold));
    test(competing_engine(3, foreground_threshold));
    test(!competing_engine(background_threshold - .01, background_threshold));
    test(competing_engine(background_threshold, background_threshold));
    test(!competing_engine(1000, foreground_threshold));
    test(!competing_engine(std::numeric_limits<double>::quiet_NaN(), foreground_threshold));
    WorkloadLatch wl;
    test(!wl.update(false, false, t));
    test(wl.update(true, true, t));
    test(wl.update(true, false, t + seconds(7)));
    test(!wl.update(true, false, t + seconds(8)));
    test(wl.update(true, true, t + seconds(9)));
    test(wl.update(false, false, t + seconds(18)));
    test(!wl.update(false, false, t + seconds(19)));
    test(wl.update(true, true, t + seconds(20)));
    test(!wl.update(true, false, t + seconds(28)));
    auto disabled = swsettings::parse("version=1\npause_gpu=false\n");
    test(!disabled.pauseGpu);
    test(!swsettings::parse(swsettings::serialize(disabled)).pauseGpu);
    test(!swmulti::migrate(disabled).outputs[0].settings.pauseGpu);
    auto gc = swmulti::parse("version=2\nmode='independent'\n[defaults]\npause_gpu=false\n[[monitors]]\nname='a'\ndevice='primary'\npause_gpu=true\n");
    test(!gc.defaults.pauseGpu && gc.outputs[0].settings.pauseGpu);
    test(swmulti::serialize(swmulti::parse(swmulti::serialize(gc))) == swmulti::serialize(gc));
    test(share_budget(50, {}).empty());
    test(share_budget(50, {0}) == std::vector<double>{50});
    test(share_budget(50, {0, 0}) == std::vector<double>({25, 25}));
    test(share_budget(50, {10, 0}) == std::vector<double>({10, 40}));
    test(share_budget(50, {10, 12}) == std::vector<double>({10, 12}));
    test(share_budget(50, {0, 10, 0}) == std::vector<double>({20, 10, 20}));
    test(share_budget(50, {100, 100}) == std::vector<double>({25, 25}));
    test(share_budget(0, {10, 0}) == std::vector<double>({10, 0}));
    // Sweep local caps and output counts; no oversubscription and no local cap violations.
    for (unsigned count = 1; count <= 16; ++count) {
        std::vector<double> local(count);
        for (unsigned i = 0; i < count; ++i) local[i] = (i % 3) ? double(i + 1) * 3 : 0;
        auto shares = share_budget(73, local);
        double total = 0;
        for (unsigned i = 0; i < count; ++i) {
            test(shares[i] > 0 && (!local[i] || shares[i] <= local[i]));
            total += shares[i];
        }
        test(total <= 73.000000001);
    }
    b.reset(20, 50);
    test(b.observe(1, 10) && b.rate == 5);
    test(b.retarget(25) && b.rate == 2.5 && b.estimate == 10 && b.lastSample == 1);
    test(!b.retarget(50) && b.rate == 2.5);
    test(!b.retarget(50) && b.rate == 2.5);
    test(!b.observe(1, 50));
    for (uint64_t i = 2; i < 100; ++i) b.observe(i, 10);
    test(b.rate > 2.5 && b.rate <= 5);
    b.reset(20, 50);
    test(!b.retarget(25) && b.rate == 20);
    test(b.observe(0, 1000) && b.floor_limited());
    auto shared = swmulti::parse("version=2\nmode='all'\nadapter_budget=50\n");
    test(shared.adapterBudget == 50);
    test(swmulti::parse(swmulti::serialize(shared)).adapterBudget == 50);
    test(swmulti::parse("version=2\nmode='all'\n").adapterBudget == 0);
    // A newer profile is read for what this build knows, not rejected.
    {
        const auto newer = swmulti::parse("version=3\nmode='independent'\n[defaults]\nfps=24\nfuture_field=1\n"
                                          "[[monitors]]\nname='a'\ndevice='primary'\nscale=0.25\nfuture_field='x'\n");
        test(newer.defaults.fps == 24);
        test(newer.outputs.size() == 1);
        test(newer.outputs[0].settings.scale == 0.25);
    }
    for (auto v : {"nan", "-1", "1001", "0.01"}) {
        bool bad = false;
        try {
            (void)swmulti::parse(std::string("version=2\nmode='all'\nadapter_budget=") + v);
        } catch (...) {
            bad = true;
        }
        test(bad);
    }
    std::cout << "PASS: " << n << " performance policy assertions\n";
}
