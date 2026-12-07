// Schema-evolution rules for saved shader overrides.
//
// A linked wallpaper's parameter declarations change independently of the
// profiles that name it, so this covers added and removed parameters, changed
// ranges and defaults, changed types, reordered enums and removed presets. The
// invariant under test is that an obsolete override never makes a wallpaper
// unloadable.
#include "parameter_migration.h"
#include <cassert>
#include <cstdlib>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>

namespace {
unsigned passed = 0;
void test(bool ok, const char* what) {
    if (!ok) {
        std::cerr << "FAILED assertion " << (passed + 1) << ": " << what << '\n';
        std::abort();
    }
    ++passed;
}

// Declarations in the "// @shaderwall <name> <rest>" form used by authored shaders.
swparam::Schema authored(const std::string& text) {
    swparam::Schema s;
    const std::string prefix = "// @shaderwall ";
    size_t start = 0;
    while (start < text.size()) {
        auto end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        auto line = text.substr(start, end - start);
        if (line.rfind(prefix, 0) == 0) {
            auto rest = line.substr(prefix.size());
            auto space = rest.find(' ');
            swparam::declaration(s, rest.substr(0, space), space == std::string::npos ? std::string{} : rest.substr(space + 1));
        }
        start = end + 1;
    }
    return s;
}
}

int main() {
    const auto base = authored("// @shaderwall param float speed .5 0 1 \"Speed\"\n"
                               "// @shaderwall param int steps 4 0 8 \"Steps\"\n"
                               "// @shaderwall param enum mode 1 \"Mode\" \"A\" \"B\" \"C\"\n"
                               "// @shaderwall param color tint 1 1 1 \"Tint\"\n"
                               "// @shaderwall param bool enabled true \"Enabled\"\n");
    test(base.parameters.size() == 5, "base.parameters.size() == 5");

    // Identical schema: every override survives unchanged and is not rewritten.
    {
        const swparam::Overrides saved{{"speed", .25f}, {"steps", int32_t(2)}, {"mode", int32_t(2)}};
        const auto r = swparam::reconcile(base, saved);
        test(!r.changed(), "!r.changed()");
        test(swparam::same_overrides(r.values, saved), "swparam::same_overrides(r.values, saved)");
    }
    // A parameter the shader no longer declares is dropped, not fatal.
    {
        const swparam::Overrides saved{{"speed", .25f}, {"removed", .5f}, {"tint", swparam::Color{0, .5f, 1}}};
        const auto r = swparam::reconcile(base, saved);
        test(r.changed() && r.dropped.size() == 1 && r.dropped[0] == "removed", "r.changed() && r.dropped.size() == 1 && r.dropped[0] == \"removed\"");
        test(!swparam::pack_overrides(base, r.values).empty(), "!swparam::pack_overrides(base, r.values).empty()");
        test(!swparam::same_overrides(r.values, saved), "!swparam::same_overrides(r.values, saved)");
    }
    // A changed range clamps in place instead of rejecting the wallpaper.
    {
        const auto narrower = authored("// @shaderwall param float speed .5 0 .5 \"Speed\"\n");
        const auto r = swparam::reconcile(narrower, {{"speed", .9f}});
        test(r.changed() && r.clamped.size() == 1 && r.dropped.empty(), "r.changed() && r.clamped.size() == 1 && r.dropped.empty()");
        // Clamped onto the authored default but kept as an explicit override: the
        // default may move in a later release and the choice must not follow it.
        test(r.values.size() == 1 && std::get<float>(r.values.front().second) == .5f, "clamped value kept explicitly");
        const auto packed = swparam::pack_overrides(narrower, r.values);
        test(packed.size() == 1 && packed.front().words[0] == swparam::bits(.5f), "packed.size() == 1 && packed.front().words[0] == swparam::bits(.5f)");
    }
    // A value below the new minimum is clamped up, and the default is not stored.
    {
        const auto shifted = authored("// @shaderwall param float speed .5 .25 1 \"Speed\"\n");
        const auto clamped = swparam::reconcile(shifted, {{"speed", .1f}});
        test(clamped.changed() && clamped.values.size() == 1 && std::get<float>(clamped.values.front().second) == .25f, "clamped.changed() && clamped.values.size() == 1 && std::get<float>(clamped.values.front().second) == .25f");
        const auto atDefault = swparam::reconcile(shifted, {{"speed", .5f}});
        test(atDefault.values.size() == 1 && !atDefault.changed(), "explicit default preserved without a change report");
    }
    // A changed type converts where unambiguous and drops where it is not.
    {
        const auto retyped = authored("// @shaderwall param int speed 0 0 100 \"Speed\"\n");
        // float 0.5 truncates to int 0, which equals the authored default. The
        // converted value is kept and the conversion is reported.
        const auto r = swparam::reconcile(retyped, {{"speed", .5f}});
        test(r.retyped.size() == 1 && r.dropped.empty(), "r.retyped.size() == 1 && r.dropped.empty()");
        test(r.values.size() == 1 && std::get<int32_t>(r.values.front().second) == 0, "converted default kept and reported");
        // A conversion that lands off the default is kept as the converted value.
        const auto offDefault = swparam::reconcile(retyped, {{"speed", 2.75f}});
        test(offDefault.values.size() == 1 && std::get<int32_t>(offDefault.values.front().second) == 2, "converted value off the default is kept");
        // A colour needs three components and a label; the float cannot convert.
        const auto toColour = authored("// @shaderwall param color speed 1 1 1 \"Speed\"\n");
        const auto dropped = swparam::reconcile(toColour, {{"speed", .5f}});
        test(dropped.dropped.size() == 1 && dropped.values.empty(), "dropped.dropped.size() == 1 && dropped.values.empty()");
    }
    // A shader that cannot be resolved or read supplies no schema at all. That is
    // not a shader declaring no parameters, so a saved profile keeps its overrides
    // instead of having them silently reported as dropped.
    {
        const swparam::Overrides saved{{"speed", .25f}, {"steps", int32_t(2)}};
        const auto unknown = swparam::reconcile(swparam::Schema{}, saved, false);
        test(!unknown.changed(), "an unknown schema reports no change");
        test(swparam::same_overrides(unknown.values, saved), "an unknown schema preserves every saved override");
        const auto knownEmpty = swparam::reconcile(swparam::Schema{}, saved);
        test(knownEmpty.dropped.size() == 2 && knownEmpty.values.empty(), "a parsed schema with no parameters still drops overrides");
    }
    // A float override whose declared kind became int has no int32_t form when it
    // is NaN, an infinity or outside the int32_t range. Casting one is undefined, so
    // those are dropped through the same path as any other unconvertible value
    // rather than clamped onto a bound the user never chose. The declared range is
    // wide, so the conversion is the only step that can reject them.
    {
        const auto wide = authored("// @shaderwall param int steps 0 -1000000000 1000000000 \"Steps\"\n");
        const float inf = std::numeric_limits<float>::infinity();
        const struct {
            float value;
            const char* what;
        } hostile[] = {
            {std::numeric_limits<float>::quiet_NaN(), "NaN float override of an int parameter is dropped, not clamped"},
            {inf, "+inf float override of an int parameter is dropped, not clamped"},
            {-inf, "-inf float override of an int parameter is dropped, not clamped"},
            {1e30f, "float above INT32_MAX is dropped, not clamped"},
            {-1e30f, "float below INT32_MIN is dropped, not clamped"},
        };
        for (const auto& c : hostile) {
            const auto r = swparam::reconcile(wide, {{"steps", c.value}});
            test(r.dropped.size() == 1 && r.dropped[0] == "steps", c.what);
            test(r.values.empty() && r.retyped.empty() && r.clamped.empty(), "an unrepresentable float keeps no value and reports no retype or clamp");
        }
        // The guard rejects only what cannot be represented: these still convert
        // and are reported as a retype, never as a drop.
        const float convertible[] = {2.0f, -3.0f};
        for (float v : convertible) {
            const auto r = swparam::reconcile(wide, {{"steps", v}});
            test(r.dropped.empty() && r.retyped.size() == 1 && r.clamped.empty() && r.values.size() == 1, "a representable float override of an int parameter is kept as a retype");
            test(std::get<int32_t>(r.values.front().second) == static_cast<int32_t>(v), "a representable float override converts to its truncated value");
        }
        // INT32_MIN itself is representable, so the guard must stop just below it.
        const auto atMin = swparam::reconcile(wide, {{"steps", -2147483648.0f}});
        test(atMin.dropped.empty() && atMin.values.size() == 1 && std::get<int32_t>(atMin.values.front().second) == -1000000000, "a float at INT32_MIN converts and is clamped into range");
    }
    // A label records which option the author chose, so reordering the declarations
    // keeps that choice. An index is only an ordinal and cannot express meaning;
    // that is the documented limitation of profiles written before labels existed.
    {
        const auto original = authored("// @shaderwall param enum mode 1 \"Mode\" \"C\" \"B\" \"A\"\n");
        test(swparam::option_index(original.parameters.front(), "A") == 2, "original declaration puts A at 2");
        // Saved as the label "A", which the original declaration puts at index 2.
        const auto labelled = swparam::reconcile(original, {{"mode", std::string("A")}});
        test(!labelled.changed() && labelled.values.size() == 1, "label kept on an unchanged schema");
        test(std::get<std::string>(labelled.values.front().second) == "A", "label round-trips");

        // The same option reordered: "A" is now index 0, and the label follows the
        // option rather than the old ordinal.
        const auto reordered = authored("// @shaderwall param enum mode 0 \"Mode\" \"A\" \"B\" \"C\"\n");
        const auto kept = swparam::reconcile(reordered, {{"mode", std::string("A")}});
        test(kept.dropped.empty() && kept.values.size() == 1, "label survives reordering");
        const auto packed = swparam::pack_overrides(reordered, kept.values);
        test(packed.size() == 1 && packed.front().words[0] == 0u, "label packs to the new index");

        // A label the shader no longer declares is dropped rather than guessed at.
        const auto removed = authored("// @shaderwall param enum mode 0 \"Mode\" \"B\" \"C\"\n");
        const auto gone = swparam::reconcile(removed, {{"mode", std::string("A")}});
        test(gone.dropped.size() == 1 && gone.values.empty(), "unknown label dropped");

        // Legacy index data keeps index semantics, so reordering changes what it
        // means. New saves record labels precisely to avoid that.
        const auto legacy = swparam::reconcile(reordered, {{"mode", int32_t(2)}});
        test(legacy.values.size() == 1 && std::get<int32_t>(legacy.values.front().second) == 2, "legacy index kept as an index");
        const auto shrunk = authored("// @shaderwall param enum mode 0 \"Mode\" \"C\" \"B\"\n");
        const auto clamped = swparam::reconcile(shrunk, {{"mode", int32_t(2)}});
        test(clamped.changed() && clamped.values.size() == 1 && std::get<int32_t>(clamped.values.front().second) == 1, "out-of-range legacy index clamped");
    }
    // An explicit override survives a default change instead of following it.
    {
        const auto before = authored("// @shaderwall param float speed .5 0 1 \"Speed\"\n");
        const auto after = authored("// @shaderwall param float speed .7 0 1 \"Speed\"\n");
        const auto saved = swparam::reconcile(before, {{"speed", .5f}});
        test(saved.values.size() == 1, "override saved at the old default");
        const auto moved = swparam::reconcile(after, saved.values);
        test(!moved.changed() && moved.values.size() == 1, "override preserved across a default change");
        const auto packed = swparam::pack_overrides(after, moved.values);
        test(packed.size() == 1 && packed.front().words[0] == swparam::bits(.5f), "packed value is the explicit one");
    }
    // Removed presets are irrelevant to stored values; a saved override that
    // matched an old preset is just a value now.
    {
        const auto withPreset = authored("// @shaderwall param float speed .5 0 1 \"Speed\"\n"
                                         "// @shaderwall preset \"Old\" speed .9\n");
        const auto without = authored("// @shaderwall param float speed .5 0 1 \"Speed\"\n");
        test(withPreset.presets.size() == 1 && without.presets.empty(), "withPreset.presets.size() == 1 && without.presets.empty()");
        const auto r = swparam::reconcile(without, {{"speed", .9f}});
        test(!r.changed() && r.values.size() == 1 && std::get<float>(r.values.front().second) == .9f, "!r.changed() && r.values.size() == 1 && std::get<float>(r.values.front().second) == .9f");
    }
    // A saved override set that exceeds the bound is trimmed rather than
    // producing a payload the wire format cannot carry.
    {
        std::string many;
        for (size_t i = 0; i < swparam::maxParams; ++i) many += "// @shaderwall param float p" + std::to_string(i) + " 0 0 1 \"P" + std::to_string(i) + "\"\n";
        const auto wide = authored(many);
        swparam::Overrides saved;
        for (size_t i = 0; i < swparam::maxParams + 4; ++i) saved.emplace_back("p" + std::to_string(i), .5f);
        const auto r = swparam::reconcile(wide, saved);
        test(r.values.size() <= swparam::maxParams, "r.values.size() <= swparam::maxParams");
        (void)swparam::pack_overrides(wide, r.values);
    }
    // Duplicate or malformed keys can never reach the packer.
    {
        const auto r = swparam::reconcile(base, {{"speed", .25f}, {"speed", .75f}, {"bad key", .5f}});
        test(r.values.size() == 1 && std::get<float>(r.values.front().second) == .25f, "r.values.size() == 1 && std::get<float>(r.values.front().second) == .25f");
    }
    std::cout << "PASS: " << passed << " shader parameter migration assertions\n";
    return 0;
}
