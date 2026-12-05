#include "parameter_profile.h"
#include <iostream>
#include <limits>
using namespace swparam;
int main() {
    unsigned count = 0;
    auto test = [&](bool good) {
        if (!good) throw std::runtime_error("Parameter profile assertion " + std::to_string(count + 1));
        ++count;
    };
    auto reject = [&](auto f) { bool bad = false; try { f(); } catch (const std::runtime_error&) { bad = true; } test(bad); };
    Schema s;
    declaration(s, "param", "float gain .5 0 1 \"Gain\"");
    declaration(s, "param", "int count 2 -4 8 \"Count\"");
    declaration(s, "param", "bool enabled false \"Enabled\"");
    declaration(s, "param", "enum mode 1 \"Mode\" \"A\" \"B\"");
    declaration(s, "param", "color tint .2 .4 .6 \"Tint\"");
    Overrides a, b;
    for (const auto& p : s.parameters) test(current_value(p, a) == p.initial);
    edit_override(a, s.parameters[0], .8f);
    edit_override(a, s.parameters[1], int32_t(-1));
    edit_override(a, s.parameters[2], true);
    edit_override(a, s.parameters[3], int32_t(0));
    edit_override(a, s.parameters[4], Color{1, .25f, 0});
    validate_overrides(a);
    test(a.size() == 5);
    test(b.empty());
    test(current_value(s.parameters[0], a) == Value(.8f));
    test(current_value(s.parameters[0], b) == Value(.5f));
    test(!same_overrides(a, b));
    b = a;
    std::reverse(b.begin(), b.end());
    test(same_overrides(a, b) && same_overrides(b, a));
    auto packedA = pack_overrides(s, a), packedB = pack_overrides(s, b);
    for (size_t i = 0; i < packedA.size(); ++i) test(packedA[i].words == packedB[i].words);
    edit_override(b, s.parameters[0], .9f);
    test(!same_overrides(a, b));
    auto old = b;
    reject([&] { edit_override(b, s.parameters[0], 1.1f); });
    reject([&] { edit_override(b, s.parameters[0], int32_t(1)); });
    reject([&] { edit_override(b, s.parameters[4], Color{0, 2, 0}); });
    test(same_overrides(b, old));
    for (const auto& p : s.parameters) edit_override(b, p, p.initial);
    test(b.empty());
    test(pack_overrides(s, b).at(0).words == defaults(s).at(0).words);
    reject([] { validate_overrides({{"bad-key", 1.f}}); });
    reject([] { validate_overrides({{"ok", 1.f}, {"ok", true}}); });
    reject([] { validate_overrides({{"ok", std::numeric_limits<float>::infinity()}}); });
    reject([] { validate_overrides({{"ok", Color{0, 0, -.1f}}}); });
    reject([] { validate_overrides({{"ok", Color{0, std::numeric_limits<float>::quiet_NaN(), 0}}}); });
    reject([] {Overrides many;for(size_t i=0;i<17;++i)many.emplace_back("key"+std::to_string(i),true);validate_overrides(many); });
    test(!same_overrides({{"a", true}, {"a", true}}, {{"a", true}, {"b", true}}));
    reject([&] { (void)pack_overrides(s, {{"gone", true}}); });
    reject([&] { (void)pack_overrides(s, {{"mode", int32_t(2)}}); });
    test(same_overrides(a, a));
    std::cout << "PASS " << count << " parameter profile policy assertions\n";
}
