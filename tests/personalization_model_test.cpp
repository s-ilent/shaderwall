#include "personalization_model.h"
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
const std::string presetId = "{ABCD0000-0000-0000-0000-000000000001}";
const std::string asset = "library:{ABCD0000-0000-0000-0000-000000000003}", sameAsset = "library:{abcd0000-0000-0000-0000-000000000003}";
}

int main() {
    using namespace swpersonal;
    using namespace swparam;
    Schema schema;
    schema.parameters = {{Kind::Float, "speed", "Speed", .5f, 0.f, 1.f, {}},
        {Kind::Color, "tint", "Tint", Color{1, 1, 1}, Color{}, Color{1, 1, 1}, {}},
        {Kind::Enum, "mode", "Mode", int32_t(0), int32_t(0), int32_t(1), {"A", "B"}}};
    test(valid_wallpaper("bundled:aurora"), "bundled identity");
    test(valid_wallpaper(asset), "library identity");
    test(wallpaper_key(asset) == wallpaper_key(sameAsset), "GUID equality independent of case");
    test(valid_wallpaper(R"(file:C:\Shaders\a.hlsl)"), "absolute Windows file");
    test(valid_wallpaper(R"(file:\\server\share\a.hlsl)"), "UNC file");
    test(valid_wallpaper("file:/home/user/a.hlsl"), "absolute POSIX file");
    test(wallpaper_key("file:/A.hlsl") != wallpaper_key("file:/a.hlsl"), "file identity preserves case");
    test(!valid_wallpaper("bundled:../aurora"), "reject invalid catalogue identity");
    test(!valid_wallpaper("bundled:Aurora"), "reject uppercase catalogue identity");
    test(!valid_wallpaper("library:../a.hlsl"), "reject invalid library identity");
    test(!valid_wallpaper("file:relative.hlsl"), "reject relative path");
    test(!valid_wallpaper("file:C:relative.hlsl"), "reject drive-relative path");
    test(!valid_wallpaper("file:/"), "reject root-only locator");
    test(!valid_wallpaper("file:/a\n.hlsl"), "reject control character in path");
    test(!valid_wallpaper("file:/\xff"), "reject invalid UTF8 in path");
    test(!valid_wallpaper("preset:" + presetId), "a preset is not a wallpaper reference");
    const auto preset = capture_user_preset(presetId, asset, schema, {{"mode", int32_t(1)}}, "My preset", true);
    test(preset.preset.values.size() == 3, "capture defaults too");
    test(current_value(schema.parameters[2], preset.preset.values) == Value(std::string("B")), "stable enum label");
    test(same_overrides(apply_user_preset(preset, sameAsset, schema, {{"speed", .9f}}, true), preset.preset.values), "matching asset can apply preset");
    rejects([&] { (void)apply_user_preset(preset, "bundled:aurora", schema, {}, true); }, "reject other shader's preset");
    rejects([&] { (void)apply_user_preset(preset, asset, schema, {}, false); }, "reject unknown schema without mutation");
    test(preset.preset.values.size() == 3, "stored preset unchanged");
    Store s{{preset}};
    validate(s);
    test(find(s.presets, guid_key(presetId)) != nullptr, "find stable preset ID");
    test(find(s.presets, "{abcd0000-0000-0000-0000-000000000002}") == nullptr, "missing preset ID remains missing");
    s.presets[0].preset.label = "Evening";
    test(find(s.presets, presetId)->preset.label == "Evening", "rename preserves identity");
    auto duplicate = preset;
    duplicate.id = guid_key(presetId);
    rejects([&] { validate(Store{{preset, duplicate}}); }, "case-variant duplicate rejected");
    duplicate.id = "{abcd0000-0000-0000-0000-000000000004}";
    validate(Store{{preset, duplicate}});
    test(duplicate.preset.label == preset.preset.label, "names need not be identities");
    auto bad = preset;
    bad.id = "../bad";
    rejects([&] { validate(bad); }, "invalid preset ID");
    bad = preset;
    bad.preset.label.clear();
    rejects([&] { validate(bad); }, "invalid name");
    bad = preset;
    bad.preset.values = {{"speed", .2f}, {"speed", .3f}};
    rejects([&] { validate(bad); }, "duplicate parameters");
    // A missing wallpaper is not a malformed preset.
    duplicate.wallpaper = "bundled:removed";
    duplicate.preset.values.emplace_back("oldParameter", true);
    validate(duplicate);
    test(duplicate.preset.values.size() == 4, "missing asset retains stale parameters");
    test(find(s.presets, presetId)->wallpaper == asset, "renaming does not change wallpaper ownership");
    rejects([&] { validate(Store{std::vector<UserPreset>(maxRecords + 1, preset)}); }, "bounded records");
    std::cout << "PASS: " << passed << " personalization model assertions\n";
}
