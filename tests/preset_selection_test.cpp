// The assignment-authoring model behind the parameter controls. No ImGui, so the
// merge rule is tested without a window, a GPU or a rendered frame.
#include "parameter_selection.h"
#include <iostream>
#include <stdexcept>
using swui::ParameterSelection;
using namespace swparam;

static unsigned checks = 0;
static void expect(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string("Preset selection assertion: ") + what);
    ++checks;
}

int main() {
    Schema schema;
    declaration(schema, "param", "float gain .25 0 2 \"Gain\"");
    declaration(schema, "param", "float speed .5 0 1 \"Speed\"");
    declaration(schema, "param", "enum mode 0 \"Mode\" \"A\" \"B\"");
    // "Explicit" writes the authored defaults for gain and mode on purpose.
    declaration(schema, "preset", "\"Explicit\" gain .25 mode 0 speed .2");
    declaration(schema, "preset", "\"Loud\" gain 1.5 mode 1");
    declaration(schema, "preset", "\"Empty\"");

    const auto* explicitPreset = swui::base_preset(schema, ParameterSelection{{}, "Explicit"});
    expect(explicitPreset != nullptr && explicitPreset->values.size() == 3, "authored preset declared and retained");

    // Selecting nothing is the authored defaults.
    {
        auto values = swui::resolved(schema, {});
        expect(swui::read_value(schema, values, "gain") == Value(.25f), "default gain");
        expect(swui::read_value(schema, values, "speed") == Value(.5f), "default speed");
        expect(swui::read_value(schema, values, "mode") == Value(int32_t(0)), "default mode");
    }
    // A preset's explicit defaults are applied, not treated as absent.
    {
        auto selection = ParameterSelection{{}, "Explicit"};
        auto values = swui::resolved(schema, selection);
        expect(swui::read_value(schema, values, "gain") == Value(.25f), "explicit default gain");
        expect(swui::read_value(schema, values, "speed") == Value(.2f), "explicit speed");
        expect(swui::read_value(schema, values, "mode") == Value(std::string("A")), "explicit default mode");
        expect(!swui::has_local(selection), "declaring defaults is not a local edit");
    }
    // Switching presets does not silently keep the previous appearance.
    {
        ParameterSelection selection{{}, "Loud"};
        auto loud = swui::resolved(schema, selection);
        expect(swui::read_value(schema, loud, "gain") == Value(1.5f), "loud gain");
        expect(swui::read_value(schema, loud, "speed") == Value(.5f), "loud leaves speed at the default");
        swui::choose_preset(schema, selection, "Explicit");
        auto quiet = swui::resolved(schema, selection);
        expect(swui::read_value(schema, quiet, "gain") == Value(.25f), "switch back to explicit default");
        expect(swui::read_value(schema, quiet, "speed") == Value(.2f), "switch back to explicit speed");
    }
    // Applying a preset writes the keys it declares; other local values survive.
    {
        ParameterSelection selection{{}, "Loud"};
        swui::edit_local(schema.parameters[1], selection, Value(.9f));
        expect(swui::has_local(selection), "local edit recorded");
        swui::choose_preset(schema, selection, "Explicit");
        auto values = swui::resolved(schema, selection);
        expect(swui::read_value(schema, values, "gain") == Value(.25f), "preset still drives unedited gain");
        expect(swui::read_value(schema, values, "speed") == Value(.2f), "explicit speed supersedes local value");
        expect(!swui::is_local(selection, "speed") && !swui::is_local(selection, "gain"), "supplied keys follow preset");
        swui::edit_local(schema.parameters[1], selection, Value(.9f));
        swui::choose_preset(schema, selection, "Loud");
        values = swui::resolved(schema, selection);
        expect(swui::read_value(schema, values, "speed") == Value(.9f) && swui::is_local(selection, "speed"), "unsupplied local survives");
    }
    // The case the old model could not express: a local value equal to the
    // authored default. It must stay local rather than collapse into "unset".
    {
        ParameterSelection selection{{}, "Loud"};
        swui::edit_local(schema.parameters[0], selection, Value(.25f));
        expect(swui::is_local(selection, "gain"), "explicit default is a local edit");
        expect(selection.local.size() == 1, "explicit default stored");
        auto values = swui::resolved(schema, selection);
        expect(swui::read_value(schema, values, "gain") == Value(.25f), "explicit default applied over the preset");
        // Resetting returns to the preset, which is what makes the local edit real.
        swui::reset_local(selection, "gain");
        expect(!swui::is_local(selection, "gain"), "reset drops the local edit");
        expect(swui::read_value(schema, swui::resolved(schema, selection), "gain") == Value(1.5f), "preset value returns");
    }
    // Reset-all clears locals but keeps the chosen preset.
    {
        ParameterSelection selection{{}, "Explicit"};
        swui::edit_local(schema.parameters[1], selection, Value(.7f));
        swui::edit_local(schema.parameters[0], selection, Value(1.f));
        swui::reset_local(selection);
        expect(!swui::has_local(selection), "reset clears every local edit");
        auto values = swui::resolved(schema, selection);
        expect(swui::read_value(schema, values, "gain") == Value(.25f), "preset restored after reset all");
        expect(swui::read_value(schema, values, "speed") == Value(.2f), "preset speed restored after reset all");
    }
    // A stale label resolves to the defaults without discarding stored values, so
    // an assignment whose catalogue changed still draws and still saves.
    {
        ParameterSelection selection{{}, "Gone"};
        expect(swui::base_preset(schema, selection) == nullptr, "stale label has no base");
        auto values = swui::resolved(schema, selection);
        expect(swui::read_value(schema, values, "gain") == Value(.25f), "stale label falls back to defaults");
        selection.local = {{"gain", 1.f}};
        expect(swui::read_value(schema, swui::resolved(schema, selection), "gain") == Value(1.f), "stored local still applies");
    }
    // Flatten is the single appearance a profile or the renderer consumes.
    {
        ParameterSelection selection{{}, "Loud"};
        swui::edit_local(schema.parameters[1], selection, Value(.4f));
        auto flat = swui::flatten(schema, selection);
        // flatten returns the whole appearance, not a sparse delta, because its
        // consumers (profiles, the saver, the renderer) take complete value sets.
        expect(flat.size() == schema.parameters.size(), "flatten returns the complete appearance");
        validate_overrides(flat);
        auto packed = pack_overrides(schema, flat);
        expect(packed[0].words[0] == bits(1.5f), "flattened gain packs");
        expect(packed[1].words[0] == bits(.4f), "flattened speed packs");
    }
    // A preset with no values behaves like the authored defaults.
    {
        ParameterSelection selection{{}, "Empty"};
        auto values = swui::resolved(schema, selection);
        expect(swui::read_value(schema, values, "gain") == Value(.25f), "empty preset is the defaults");
        expect(swui::read_value(schema, values, "speed") == Value(.5f), "empty preset leaves speed");
    }
    // Import keeps stored sparsity as local edits without inventing keys.
    {
        auto selection = swui::import_selection(schema, {{"speed", .8f}});
        expect(selection.local.size() == 1 && selection.preset.empty(), "import preserves sparsity");
        expect(swui::read_value(schema, swui::flatten(schema, selection), "speed") == Value(.8f), "imported speed applies");
    }
    std::cout << "Preset selection: " << checks << " assertions passed\n";
}
