#include "../src/resolution_policy.h"
#include "../src/immutable_cache.h"
#include "../src/editor_model.h"
#include <cassert>
#include <iostream>
int main() {
    int n = 0;
    auto check = [&](bool ok) {assert(ok);++n; };
    using namespace std::chrono;
    using swresolution::Policy;
    check(swresolution::pixels(3840, .5) == 1920);
    check(swresolution::pixels(3, .1) == 1);
    check(swresolution::pixels(7, .5) == 4);
    Policy p;
    auto now = Policy::Clock::time_point{};
    p.reset(.5, now);
    check(p.minimum() == .25);
    for (unsigned i = 0; i < 3; ++i) check(!p.observe(i, 4, 50, 20, now));
    auto lower = p.observe(3, 4, 50, 20, now);
    check(lower && std::abs(*lower - .4) < 1e-9);
    p.changed(*lower, now);
    for (unsigned i = 4; i < 30; ++i) check(!p.observe(i, 4, 50, 20, now + seconds(4)));
    now += seconds(5);
    for (unsigned i = 30; i < 33; ++i) check(!p.observe(i, 4, 50, 20, now));
    lower = p.observe(33, 4, 50, 20, now);
    check(lower && std::abs(*lower - .32) < 1e-9);
    p.changed(*lower, now);
    now += seconds(5);
    for (unsigned i = 34; i < 37; ++i) check(!p.observe(i, 9, 50, 20, now));
    lower = p.observe(37, 9, 50, 20, now);
    check(lower && std::abs(*lower - .256) < 1e-9);
    p.changed(*lower, now);
    now += seconds(5);
    for (unsigned i = 38; i < 41; ++i) check(!p.observe(i, 9, 50, 20, now));
    lower = p.observe(41, 9, 50, 20, now);
    check(lower && *lower == .25);
    p.changed(*lower, now);
    now += seconds(5);
    for (unsigned i = 42; i < 100; ++i) check(!p.observe(i, 9, 50, 20, now));
    for (unsigned i = 100; i < 159; ++i) check(!p.observe(i, .1, 50, 20, now));
    auto upper = p.observe(159, .1, 50, 20, now);
    check(upper && *upper == .3125);
    p.changed(*upper, now);
    now += seconds(5);
    check(!p.observe(159, 5, 50, 20, now));
    check(!p.observe(158, 5, 50, 20, now));
    check(!p.observe(160, NAN, 50, 20, now));
    check(!p.observe(160, 5, 0, 20, now));
    p.failed();
    for (unsigned i = 160; i < 200; ++i) check(!p.observe(i, 9, 50, 20, now));
    p.reset(.1, now);
    check(p.minimum() == .1 && !p.blocked);
    for (unsigned i = 0; i < 10; ++i) check(!p.observe(i, 9, 50, 20, now));
    for (unsigned i = 1; i <= 100; ++i) {
        double scale = .1 + .9 * i / 100.;
        p.reset(scale, now);
        check(p.minimum() >= .1 && p.minimum() <= scale);
        for (unsigned j = 0; j < 4; ++j) {
            auto r = p.observe(j, 10, 1, 20, now);
            if (r) check(*r >= p.minimum() && *r < scale);
        }
    }
    swimmutable::Cache<int> c(4, 2);
    unsigned loads = 0;
    auto load = [&] { return int(++loads); };
    auto a = c.get("a", load), a2 = c.get("a", load);
    check(a == a2 && loads == 1 && c.hit_count() == 1);
    auto b = c.get("b", load);
    check(*b == 2 && c.count() == 2);
    auto extra = c.get("c", load);
    check(*extra == 3 && c.count() == 2);
    a.reset();
    a2.reset();
    c.prune();
    check(c.count() == 1 && c.key_bytes() == 1);
    auto newA = c.get("a", load);
    check(*newA == 4);
    b.reset();
    newA.reset();
    c.prune();
    check(c.count() == 0 && c.key_bytes() == 0);
    auto big = c.get("12345", load);
    check(*big == 5 && c.count() == 0);
    bool threw = false;
    try {
        c.get("x", [] {throw 1;return 0; });
    } catch (int) {
        threw = true;
    }
    check(threw && c.count() == 0);
    auto binary = c.get(std::string("a\0", 2), load);
    auto plain = c.get("a", load);
    check(binary != plain && c.key_bytes() == 3);
    auto cfg = swmulti::parse("version=2\nmode='all'\n[defaults]\nadaptive_resolution=true\n[[monitors]]\nname='x'\ndevice='\\\\?\\X'\nadaptive_resolution=false\n");
    check(cfg.defaults.adaptiveResolution && !cfg.outputs[0].settings.adaptiveResolution);
    check(swmulti::serialize(swmulti::parse(swmulti::serialize(cfg))) == swmulti::serialize(cfg));
    check(!swsettings::parse("version=1\n").adaptiveResolution);
    check(swsettings::parse(swsettings::serialize(cfg.defaults)).adaptiveResolution);
    bool bad = false;
    try {
        swsettings::parse("version=1\nadaptive_resolution=yes\n");
    } catch (const std::exception&) {
        bad = true;
    }
    check(bad);
    auto next = cfg;
    next.outputs[0].settings.hdr = true;
    next.outputs[0].settings.scale = .8;
    next.outputs[0].settings.adaptiveResolution = true;
    check(sweditor::live_compatible(cfg, next));
    std::cout << "PASS resolution and immutable cache: " << n << " assertions\n";
}
