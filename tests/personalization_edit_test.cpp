#include "personalization_edit.h"
#include <cstdlib>
#include <iostream>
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
const std::string id = "{abcd0000-0000-0000-0000-000000000001}", copyId = "{abcd0000-0000-0000-0000-000000000002}";
const std::string asset = "bundled:aurora";
}
int main() {
    using namespace swpersonal;
    using namespace swparam;
    Schema schema;
    schema.parameters = {{Kind::Float, "speed", "Speed", .5f, 0.f, 1.f, {}},
        {Kind::Color, "tint", "Tint", Color{1, 1, 1}, Color{}, Color{1, 1, 1}, {}},
        {Kind::Enum, "mode", "Mode", int32_t(0), int32_t(0), int32_t(1), {"A", "B"}}};
    const Overrides current{{"tint", Color{.2f, .4f, .6f}}, {"mode", int32_t(1)}};
    const Store base{};
    const auto saved = capture_user_preset(id, asset, schema, current, "My ## colours", true);
    const auto added = add_preset(base, saved);
    test(base.presets.empty(), "add does not mutate original store");
    test(added.presets.size() == 1, "add publishes one preset");
    test(added.presets.front().preset.label == "My ## colours", "literal user name");
    test(added.presets.front().preset.values.size() == 3, "capture all parameters");
    test(current_value(schema.parameters[0], saved.preset.values) == Value(.5f), "default value retained");
    test(current_value(schema.parameters[2], saved.preset.values) == Value(std::string("B")), "enum label retained");
    const auto renamed = rename_preset(added, id, asset, "New name");
    test(renamed.presets[0].id == id && renamed.presets[0].preset.label == "New name", "rename preserves ID");
    test(added.presets[0].preset.label == "My ## colours", "rename candidate leaves original");
    test(same_overrides(renamed.presets[0].preset.values, saved.preset.values), "rename preserves values");
    rejects([&] { (void)rename_preset(added, id, "bundled:other", "Bad"); }, "wrong asset rejected");
    rejects([&] { (void)rename_preset(added, id, asset, ""); }, "empty name rejected");
    const auto duplicated = duplicate_preset(renamed, id, asset, copyId, "Copy");
    test(duplicated.presets.size() == 2 && duplicated.presets[1].id == copyId, "duplicate has independent identity");
    test(same_overrides(duplicated.presets[1].preset.values, saved.preset.values), "duplicate retains original appearance");
    rejects([&] { (void)duplicate_preset(renamed, id, asset, id, "Bad"); }, "duplicate ID rejected");
    const auto replaced = replace_preset(duplicated, id, asset, schema, {{"speed", .8f}}, true);
    test(replaced.presets[0].id == id && replaced.presets[0].preset.label == "New name", "replace preserves ID and label");
    test(current_value(schema.parameters[0], replaced.presets[0].preset.values) == Value(.8f), "replace captures new values");
    test(same_overrides(replaced.presets[1].preset.values, saved.preset.values), "replace does not change duplicate");
    rejects([&] { (void)replace_preset(duplicated, id, asset, schema, {}, false); }, "replace refuses unknown schema");
    const auto deleted = delete_preset(replaced, id, asset);
    test(deleted.presets.size() == 1 && deleted.presets[0].id == copyId, "delete selects by ID");
    test(find(deleted.presets, id) == nullptr && current.size() == 2, "delete leaves existing draft values independent");
    rejects([&] { (void)delete_preset(deleted, id, asset); }, "stale deletion rejected");
    auto newer = schema;
    newer.parameters[0].initial = .2f;
    newer.parameters[0].maximum = .4f;
    newer.parameters[2].options = {"B", "A"};
    newer.parameters.push_back({Kind::Float, "density", "Density", .5f, 0.f, 1.f, {}});
    const Overrides draft{{"density", .9f}};
    const auto applied = preview_preset(saved, asset, newer, draft, true);
    test(applied.migration.clamped == std::vector<std::string>{"speed"}, "report range migration");
    test(current_value(newer.parameters[0], applied.values) == Value(.4f), "clamp candidate only");
    test(current_value(newer.parameters[2], applied.values) == Value(std::string("B")), "enum meaning after reorder");
    test(current_value(newer.parameters[3], applied.values) == Value(.9f), "new unrelated parameter preserved");
    test(current_value(schema.parameters[0], saved.preset.values) == Value(.5f), "saved original not migrated in place");
    test(draft.size() == 1, "applying does not mutate original draft");
    newer.parameters.erase(newer.parameters.begin() + 1);
    const auto removed = preview_preset(saved, asset, newer, draft, true);
    test(removed.migration.dropped == std::vector<std::string>{"tint"}, "report removed parameter");
    test(saved.preset.values.size() == 3, "removed value retained in saved preset");
    rejects([&] { (void)preview_preset(saved, asset, newer, draft, false); }, "missing schema rejected");
    rejects([&] { (void)preview_preset(saved, "bundled:other", newer, draft, true); }, "wrong wallpaper rejected");
    rejects([&] { (void)preview_preset(saved, asset, {}, {}, true); }, "fully incompatible preset rejected");
    std::cout << "PASS: " << passed << " personalization edit assertions\n";
}
