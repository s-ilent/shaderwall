// The playlist runtime resolves a selection into the appearance the renderer
// consumes. No device and no window: the resolver is a pure function of a schema,
// a preset store and an entry.
#include "playlist_runtime.h"
#include <cstdlib>
#include <iostream>
using namespace swplayruntime;

static unsigned checks = 0;
#define CHECK(x)                                                               \
    do {                                                                       \
        ++checks;                                                              \
        if (!(x)) {                                                            \
            std::cerr << "Failure at line " << __LINE__ << ": " << #x << '\n'; \
            std::exit(1);                                                      \
        }                                                                      \
    } while (false)

int main() {
    swparam::Schema schema;
    schema.parameters = {
        {swparam::Kind::Float, "gain", "Gain", .5f, 0.f, 2.f, {}},
        {swparam::Kind::Enum, "palette", "Palette", int32_t(0), int32_t(0), int32_t(1), {"Warm", "Cool"}}};
    // An authored preset that spells out a value equal to the default.
    schema.presets = {{"Flat", {{"gain", .5f}}}, {"Bright", {{"gain", 1.5f}, {"palette", int32_t(1)}}}};
    const std::string asset = "bundled:aurora";
    const auto payload = std::filesystem::path("shaders/aurora.swg");
    swpersonal::Store store;
    auto resolve_entry = [&](const swplaylist::Entry& e, const swpersonal::Store* s = nullptr) {
        return resolve(ResolveInput{e, schema, s}, asset, payload);
    };

    // A plain entry shows the authored defaults with no override set at all, which
    // is what the renderer already does with an empty override list.
    {
        swplaylist::Entry e{"one", {asset, {}}, {}, {}, {}};
        auto out = resolve_entry(e);
        auto* a = std::get_if<Appearance>(&out);
        CHECK(a != nullptr);
        CHECK(a->path == payload);
        CHECK(a->parameters.empty());
    }
    // An authored preset that lists an explicit default applies it, and the result
    // is still the default appearance; the listed key is what makes it the preset.
    {
        swplaylist::Entry e{"flat", {asset, {swselection::PresetKind::Authored, "Flat"}}, {}, {}, {}};
        auto out = resolve_entry(e);
        auto* a = std::get_if<Appearance>(&out);
        CHECK(a != nullptr);
        CHECK(a->parameters.size() == 1);
        CHECK(std::get<float>(a->parameters[0].second) == .5f);
    }
    // A different preset does not inherit the previous one's values.
    {
        swplaylist::Entry e{"bright", {asset, {swselection::PresetKind::Authored, "Bright"}}, {}, {}, {}};
        auto out = resolve_entry(e);
        auto* a = std::get_if<Appearance>(&out);
        CHECK(a != nullptr && a->parameters.size() == 2);
        CHECK(std::get<float>(a->parameters[0].second) == 1.5f);
    }
    // Local values sit above the preset, including one equal to the authored
    // default: that is the assignment-local intent the controls record.
    {
        swplaylist::Entry e{"local", {asset, {swselection::PresetKind::Authored, "Bright"}}, {}, {}, {{"gain", .5f}}};
        auto out = resolve_entry(e);
        auto* a = std::get_if<Appearance>(&out);
        CHECK(a != nullptr);
        for (const auto& [key, value] : a->parameters)
            if (key == "gain") CHECK(std::get<float>(value) == .5f);
    }
    // A missing authored preset reports itself rather than substituting another.
    {
        swplaylist::Entry e{"gone", {asset, {swselection::PresetKind::Authored, "Removed"}}, {}, {}, {}};
        auto out = resolve_entry(e);
        auto* p = std::get_if<Problem>(&out);
        CHECK(p != nullptr && *p == Problem::MissingPreset);
    }
    // A user preset resolves by stable id and is rejected for another wallpaper.
    {
        const std::string id = "{abcd0000-0000-0000-0000-000000000001}";
        store.presets.push_back({id, asset, {"Mine", {{"gain", 1.25f}}}});
        swplaylist::Entry e{"user", {asset, {swselection::PresetKind::User, id}}, {}, {}, {}};
        auto out = resolve_entry(e, &store);
        auto* a = std::get_if<Appearance>(&out);
        CHECK(a != nullptr && a->parameters.size() == 1);
        // Without a store the reference reports the store, not a different preset.
        auto missing = resolve_entry(e, nullptr);
        auto* p = std::get_if<Problem>(&missing);
        CHECK(p != nullptr && *p == Problem::PresetStoreUnavailable);
        // A store that does not contain the id is a missing preset.
        store.presets[0].id = "{abcd0000-0000-0000-0000-000000000002}";
        auto unknown = resolve_entry(e, &store);
        CHECK(std::get_if<Problem>(&unknown) && *std::get_if<Problem>(&unknown) == Problem::MissingPreset);
        store.presets[0].id = id;
    }
    // Selecting a wallpaper the entry does not name is a mismatch, not a silent
    // reuse of another wallpaper's parameters.
    {
        swplaylist::Entry e{"other", {"bundled:horizon", {}}, {}, {}, {}};
        auto out = resolve_entry(e);
        auto* p = std::get_if<Problem>(&out);
        CHECK(p != nullptr && *p == Problem::WrongWallpaper);
    }
    // Civil time is Monday-based and local; the weekday mapping is the one the
    // playlist conditions use.
    {
        SYSTEMTIME sunday{};
        sunday.wDayOfWeek = 0;
        sunday.wHour = 7;
        sunday.wMinute = 30;
        auto monday = civil_now(sunday);
        CHECK(monday.day == 6 && monday.minute == 450);
        SYSTEMTIME mondayTime{};
        mondayTime.wDayOfWeek = 1;
        mondayTime.wHour = 23;
        mondayTime.wMinute = 59;
        CHECK(civil_now(mondayTime).day == 0 && civil_now(mondayTime).minute == 1439);
    }
    std::cout << "Playlist runtime: " << checks << " assertions passed\n";
}
