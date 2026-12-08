#include "playlist_resolution.h"
#include <cstdlib>
#include <iostream>
using namespace swplaylist;
using swparam::Kind;
static unsigned checks;
#define CHECK(x)                                                               \
    do {                                                                       \
        ++checks;                                                              \
        if (!(x)) {                                                            \
            std::cerr << "Failure at line " << __LINE__ << ": " << #x << '\n'; \
            std::exit(1);                                                      \
        }                                                                      \
    } while (false)
int main() {
    const std::string id = "{abcd0000-0000-0000-0000-000000000001}", asset = "bundled:aurora", alias = "library:{abcd0000-0000-0000-0000-000000000002}";
    swparam::Schema schema;
    schema.parameters = {{Kind::Float, "gain", "Gain", .5f, 0.f, 1.f, {}}, {Kind::Float, "speed", "Speed", .3f, 0.f, 1.f, {}}, {Kind::Enum, "layout", "Layout", int32_t(0), int32_t(0), int32_t(1), {"A", "B"}}};
    schema.presets = {{"Night", {{"gain", .1f}, {"layout", int32_t(1)}}}, {"Day", {{"gain", .5f}}}};
    auto canonical = [&](std::string_view a) { return a == alias ? asset : std::string(a); };
    auto same_asset = [&](std::string_view a, std::string_view b) { return swselection::same_wallpaper(canonical(a), canonical(b)); };
    swpersonal::Store store{{{id, alias, {"Violet", {{"gain", .5f}, {"speed", .9f}, {"layout", std::string("B")}}}}}};
    Entry item{"first", {asset, {swselection::PresetKind::Authored, "Night"}}, {}, {}, {}};
    auto resolve = [&] { return resolve_parameters(item, asset, &schema, &store, same_asset); };
    auto a = resolve();
    CHECK(a.values.size() == 2);
    CHECK(a.values[0].second == swparam::Value(.1f));
    CHECK(a.values[1].second == swparam::Value(std::string("B")));
    item.selection.preset = {swselection::PresetKind::Authored, "Day"};
    auto b = resolve();
    CHECK(b.values.size() == 1 && b.values[0].second == swparam::Value(.5f)); // explicit default retained, no Night leakage
    item.selection.preset = {swselection::PresetKind::User, id};
    auto c = resolve();
    CHECK(c.values.size() == 3);
    CHECK(!c.presetMigration.changed());
    store.presets[0].preset.label = "Renamed";
    CHECK(swparam::same_overrides(c.values, resolve().values));
    item.parameters = {{"gain", .5f}};
    store.presets[0].preset.values[0].second = .7f;
    CHECK(resolve().values[0].second == swparam::Value(.5f));
    item.parameters.clear();
    CHECK(resolve().values[0].second == swparam::Value(.7f));
    std::swap(schema.parameters[2].options[0], schema.parameters[2].options[1]);
    CHECK(resolve().values[2].second == swparam::Value(std::string("B")));
    store.presets[0].preset.values.push_back({"obsolete", true});
    auto migrated = resolve();
    CHECK(migrated.presetMigration.dropped.size() == 1);
    CHECK(store.presets[0].preset.values.size() == 4);
    CHECK(migrated.values.size() == 3);
    auto rejects = [&](ResolutionProblem problem, auto fn) {try{fn();return false;}catch(const ResolutionError& e){return e.problem==problem;} };
    CHECK(rejects(ResolutionProblem::SchemaUnavailable, [&] { resolve_parameters(item, asset, nullptr, &store, same_asset); }));
    CHECK(rejects(ResolutionProblem::PresetStoreUnavailable, [&] { resolve_parameters(item, asset, &schema, nullptr, same_asset); }));
    store.presets[0].wallpaper = "bundled:paper";
    CHECK(rejects(ResolutionProblem::WrongWallpaper, resolve));
    store.presets[0].wallpaper = alias;
    store.presets[0].preset.values = {{"obsolete", true}};
    CHECK(rejects(ResolutionProblem::IncompatiblePreset, resolve));
    store.presets.clear();
    CHECK(rejects(ResolutionProblem::MissingPreset, resolve));
    item.selection.preset = {swselection::PresetKind::Authored, "Missing"};
    CHECK(rejects(ResolutionProblem::MissingPreset, resolve));
    item.selection.preset = {};
    CHECK(resolve().values.empty());
    item.selection.wallpaper = "default";
    CHECK(resolve().values.empty());
    item.selection.wallpaper = "bundled:horizon";
    CHECK(rejects(ResolutionProblem::WrongWallpaper, resolve));
    std::cout << "Playlist resolution: " << checks << " assertions passed\n";
}
