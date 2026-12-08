#include "authored_color.h"
#include "utf8_path.h"
#include "parameter_presets.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
namespace sp = swparam;
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    unsigned checks = 0;
    auto expect = [&](bool ok) { if (!ok) throw std::runtime_error("Preset assertion " + std::to_string(checks + 1)); ++checks; };
    const std::string header = R"(// @shaderwall hdr
// @shaderwall param float gain 0.25 0 2 "Gain"
// @shaderwall param int count 1 0 8 "Count"
// @shaderwall param bool enabled true "Enabled"
// @shaderwall param enum mode 0 "Mode" "A" "B"
// @shaderwall param color tint 1 1 1 "Tint"
)";
    const std::string code = "void mainImage(out float4 c,float2 p){c=0;}\n";
    auto parse = [&](const std::string& text) { return swcolor::authored_metadata(header + text + code).schema; };
    auto rejects = [&](const std::string& text) { bool bad = false; try { (void)parse(text); } catch (const std::runtime_error&) { bad = true; } expect(bad); };
    auto schema = parse("// @shaderwall preset \"Original\"\n// @shaderwall preset \"All types ## test\" gain 1.5 count 4 enabled false mode 1 tint .5 .2 1\n// @shaderwall preset \"Partial\" gain .5\n// @shaderwall preset \"Default explicitly\" gain .25 count 1 enabled true mode 0 tint 1 1 1\n");
    expect(schema.presets.size() == 4 && schema.parameters.size() == 5);
    // A written value is retained even when it equals the authored default. The
    // declaration text is the author's intent, and the sparse application rule
    // reads a listed key as an assignment.
    expect(schema.presets[0].values.empty() && schema.presets[3].values.size() == 5);
    for (const auto& p : schema.parameters) {
        const auto stored = sp::current_value(p, schema.presets[3].values);
        expect(stored == p.initial);
    }
    // Retaining a default-valued key cannot change the authored appearance,
    // because activation starts from the authored defaults. Slot equality here is
    // the guarantee that the parser change is appearance-neutral.
    const auto explicitDefaults = sp::pack_overrides(schema, schema.presets[3].values);
    const auto authoredDefaults = sp::pack_overrides(schema, sp::Overrides{});
    expect(explicitDefaults.size() == authoredDefaults.size());
    for (size_t i = 0; i < explicitDefaults.size(); ++i) expect(explicitDefaults[i].words == authoredDefaults[i].words);
    // Listing a key is not the same as omitting it once a draft is involved.
    expect(sp::apply_preset(schema, {{"gain", .9f}}, schema.presets[3], true)[0].second == sp::Value(.25f));
    expect(sp::apply_preset(schema, {{"gain", .9f}}, schema.presets[0], true)[0].second == sp::Value(.9f));
    auto all = schema.presets[1].values;
    expect(all.size() == 5);
    expect(std::get<float>(all[0].second) == 1.5f);
    expect(std::get<int32_t>(all[1].second) == 4);
    expect(!std::get<bool>(all[2].second));
    expect(std::get<int32_t>(all[3].second) == 1);
    expect(std::get<sp::Color>(all[4].second) == sp::Color{.5f, .2f, 1.f});
    const auto packed = sp::pack_overrides(schema, all);
    expect(packed[0].words[0] == sp::bits(1.5f) && packed[1].words[0] == 4 && packed[2].words[0] == 0 && packed[3].words[0] == 1);
    expect(packed[4].words[0] == sp::bits(sp::srgb_to_linear(.5f)));
    auto partial = sp::pack_overrides(schema, schema.presets[2].values);
    auto defaults = sp::defaults(schema);
    expect(partial[0].words[0] == sp::bits(.5f));
    for (size_t i = 1; i < defaults.size(); ++i) expect(partial[i].words == defaults[i].words);
    expect(sp::hlsl(schema) == sp::hlsl(parse("")));
    auto instance = all;
    instance = schema.presets[2].values;
    expect(sp::same_overrides(instance, {{"gain", .5f}}) && all.size() == 5);
    for (const auto* invalid : {"", "unquoted gain 1", "\"Bad\" missing 1", "\"Bad\" gain", "\"Bad\" gain 3", "\"Bad\" gain nan", "\"Bad\" gain 0x1p0", "\"Bad\" count 1.5", "\"Bad\" mode 2", "\"Bad\" enabled 1", "\"Bad\" enabled False", "\"Bad\" tint 1 0", "\"Bad\" tint 1 0 2", "\"Bad\" gain .5 gain 1", "\"Bad\" gain \"1\"", "\"Bad\" gain 1 \"count\" 2"})
        rejects(std::string("// @shaderwall preset ") + invalid + "\n");
    rejects("// @shaderwall preset \"Same\"\n// @shaderwall preset \"Same\"\n");
    rejects("// @shaderwall preset \"P\"\n// @shaderwall param bool late true \"Late\"\n");
    rejects(code + "// @shaderwall preset \"Late\"\n");
    rejects("// @shaderwall preset \"" + std::string(97, 'x') + "\"\n");
    std::string many;
    for (size_t i = 0; i < sp::maxPresets; ++i) many += "// @shaderwall preset \"P" + std::to_string(i) + "\"\n";
    expect(parse(many).presets.size() == sp::maxPresets);
    rejects(many + "// @shaderwall preset \"Overflow\"\n");
    expect(parse("/* // @shaderwall preset \"Ignored\" */\n").presets.empty());
    bool rejected = false;
    try {
        (void)swcolor::authored_metadata("// @shaderwall preset \"Too early\"\n" + header + code);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    expect(rejected);
    // The optical sources gained two optional interaction switches (ambient rain
    // and cursor lighting) with the optical-rain revision. Their bodies consume
    // both, so the contract is presence rather than the older slot count.
    for (auto name : {"silk", "contour", "mercury", "phosphor", "spectra-oil-slick", "spectra-newton", "spectra-fire", "spectra-plasma", "spectra-biolume", "spectra-ferro"}) {
        auto path = std::filesystem::path(swutf8::widen(argv[1])) / (std::string(name) + ".hlsl");
        std::ifstream in(path, std::ios::binary);
        expect(bool(in));
        auto metadata = swcolor::authored_metadata(std::string(std::istreambuf_iterator<char>(in), {}));
        auto& s = metadata.schema;
        bool optical = std::string(name).rfind("spectra-", 0) == 0;
        expect(s.presets.size() == 4 && s.parameters.size() == (optical ? 10u : 4u) && s.cursor == optical);
        if (optical) {
            const auto has = [&s](const char* key) {
                for (const auto& p : s.parameters)
                    if (p.key == key) return true;
                return false;
            };
            expect(has("rain") && has("light_follow"));
        }
        expect(s.presets.front().values.empty());
        for (const auto& p : s.presets) expect(sp::pack_overrides(s, p.values).size() == s.parameters.size());
        if (optical) expect(s.presets[1].label == "Quartz" && s.presets[2].label == "Prism" && s.presets[3].label == "Abyss");
    }
    {
        auto path = std::filesystem::path(swutf8::widen(argv[1])) / "aurora-space.hlsl";
        std::ifstream in(path, std::ios::binary);
        expect(bool(in));
        const auto meta = swcolor::authored_metadata(std::string(std::istreambuf_iterator<char>(in), {}));
        const auto& s = meta.schema;
        expect(meta.description.color == swcolor::AuthoredColor::HDR_linear && s.cursor);
        expect(s.parameters.size() == 15 && s.presets.size() == 4);
        expect(s.parameters[0].key == "model" && s.parameters[0].options.size() == 6);
        expect(s.parameters[1].key == "palette" && s.parameters[1].options.size() == 9);
        expect(s.parameters[2].key == "stars" && s.parameters[2].options.size() == 4);
        expect(s.presets[0].label == "OS X 10.5" && s.presets[0].values.empty());
        expect(s.presets[1].label == "Vivid" && s.presets[2].label == "Midnight" && s.presets[3].label == "Dream");
        for (const auto& p : s.presets) expect(sp::pack_overrides(s, p.values).size() == s.parameters.size());
    }
    std::cout << checks << " shader preset assertions passed\n";
}
