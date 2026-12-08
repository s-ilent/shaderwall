#include "parameter_presets.h"
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
unsigned passed = 0;
void test(bool ok, const char* what) {
    if (!ok) {
        std::cerr << "FAILED assertion " << passed + 1 << ": " << what << '\n';
        std::abort();
    }
    ++passed;
}
template <class F>
void rejects(F f, const char* what) {
    bool failed = false;
    try {
        f();
    } catch (const std::runtime_error&) {
        failed = true;
    }
    test(failed, what);
}
swparam::Schema schema(bool updated = false) {
    using namespace swparam;
    Schema s;
    s.parameters = {
        {Kind::Float, "speed", "Speed", updated ? .8f : .5f, 0.f, 1.f, {}},
        {Kind::Color, "tint", "Tint", Color{1, 1, 1}, Color{}, Color{1, 1, 1}, {}},
        {Kind::Enum, "mode", "Mode", int32_t(0), int32_t(0), int32_t(1), updated ? std::vector<std::string>{"B", "A"} : std::vector<std::string>{"A", "B"}},
        {Kind::Bool, "stars", "Stars", true, false, true, {}}};
    if (updated) s.parameters.push_back({Kind::Float, "density", "Density", .2f, 0.f, 1.f, {}});
    return s;
}
}

int main() {
    using namespace swparam;
    const auto base = schema();
    const Overrides current{{"tint", Color{.2f, .4f, .7f}}, {"mode", int32_t(1)}};
    const auto saved = capture_preset(base, current, "My appearance", true);
    test(saved.label == "My appearance" && saved.values.size() == 4, "capture includes all declared parameters");
    test(current_value(base.parameters[0], saved.values) == Value(.5f), "explicit default retained");
    test(current_value(base.parameters[1], saved.values) == Value(Color{.2f, .4f, .7f}), "custom RGB retained");
    test(current_value(base.parameters[2], saved.values) == Value(std::string("B")), "enum captured by label");
    test(current_value(base.parameters[3], saved.values) == Value(true), "bool default retained");
    const auto updated = schema(true);
    const Overrides other{{"speed", .9f}, {"stars", false}, {"density", .9f}};
    const auto applied = apply_preset(updated, other, saved, true);
    test(applied.size() == 5, "old capture leaves newly added parameter intact");
    test(current_value(updated.parameters[0], applied) == Value(.5f), "changed authored default does not alter saved choice");
    test(current_value(updated.parameters[4], applied) == Value(.9f), "existing new parameter override remains");
    test(current_value(updated.parameters[4], apply_preset(updated, {}, saved, true)) == Value(.2f), "unset new parameter inherits default");
    test(current_value(updated.parameters[3], applied) == Value(true), "listed value replaces previous choice");
    int32_t index = -1;
    test(numeric(updated.parameters[2], current_value(updated.parameters[2], applied), index) && index == 0, "reordered enum keeps meaning");
    const Preset palette{"White", {{"tint", Color{1, 1, 1}}, {"mode", std::string("A")}}};
    const Overrides before{{"speed", .9f}, {"tint", Color{.2f, .4f, .7f}}, {"mode", int32_t(1)}, {"stars", false}};
    const auto merged = apply_preset(base, before, palette, true);
    test(current_value(base.parameters[0], merged) == Value(.9f), "color preset preserves motion");
    test(current_value(base.parameters[1], merged) == Value(Color{1, 1, 1}), "preset can overwrite color with explicit default");
    test(current_value(base.parameters[2], merged) == Value(std::string("A")), "preset replaces enum by label");
    test(current_value(base.parameters[3], merged) == Value(false), "preset preserves unrelated bool");
    test(current_value(base.parameters[1], before) == Value(Color{.2f, .4f, .7f}), "application leaves original untouched");
    test(same_overrides(apply_preset(base, before, {"Empty", {}}, true), before), "empty collection changes nothing");
    const auto legacy = expand_authored_preset(base, {"Legacy", {{"speed", .2f}}}, true);
    test(legacy.label == "Legacy" && legacy.values.size() == 4, "legacy authored preset expands to all fields");
    const auto legacyApplied = apply_preset(base, before, legacy, true);
    test(current_value(base.parameters[0], legacyApplied) == Value(.2f), "authored preset retains specified value");
    test(current_value(base.parameters[1], legacyApplied) == Value(Color{1, 1, 1}), "legacy authored omission restores default");
    test(current_value(base.parameters[2], legacyApplied) == Value(std::string("A")), "legacy authored enum default normalized");
    test(current_value(base.parameters[3], legacyApplied) == Value(true), "legacy authored omission restores bool default");
    const auto defaults = expand_authored_preset(base, {"Original", {}}, true);
    test(defaults.values.size() == 4 && same_overrides(apply_preset(base, before, defaults, true), defaults.values), "empty legacy preset still restores authored appearance");
    rejects([&] { (void)capture_preset({}, {}, "Empty", true); }, "empty schema cannot capture");
    rejects([&] { (void)capture_preset(base, current, "Unknown", false); }, "unavailable schema cannot capture");
    rejects([&] { (void)capture_preset(base, current, "", true); }, "empty label rejected");
    rejects([&] { (void)capture_preset(base, {{"speed", 2.f}}, "Bad", true); }, "out of range current value rejected");
    rejects([&] { (void)capture_preset(base, {{"speed", std::numeric_limits<float>::infinity()}}, "Bad", true); }, "nonfinite current value rejected");
    rejects([&] { (void)capture_preset(base, {{"unknown", false}}, "Bad", true); }, "unknown current value rejected");
    rejects([&] { (void)apply_preset({}, before, saved, false); }, "unknown schema cannot apply");
    rejects([&] { (void)expand_authored_preset(base, {"Legacy", {}}, false); }, "unknown authored schema cannot expand");
    rejects([&] { (void)apply_preset(base, before, {"Bad", {{"speed", 2.f}}}, true); }, "out of range preset rejected");
    rejects([&] { (void)apply_preset(base, before, {"Bad", {{"tint", Color{1, 0, 2}}}}, true); }, "invalid color rejected");
    rejects([&] { (void)apply_preset(base, before, {"Bad", {{"mode", std::string("C")}}}, true); }, "removed enum option rejected");
    rejects([&] { (void)apply_preset(base, before, {"Bad", {{"gone", true}}}, true); }, "removed parameter requires explicit migration");
    rejects([&] { (void)apply_preset(base, before, {"Bad", {{"speed", .2f}, {"speed", .4f}}}, true); }, "duplicate preset value rejected");
    rejects([&] { (void)apply_preset(base, before, {"", {}}, true); }, "invalid preset label rejected");
    test(same_overrides(apply_preset(base, merged, palette, true), merged), "application idempotent");
    std::cout << "PASS: " << passed << " preset assertions\n";
}
