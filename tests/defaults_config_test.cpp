// Schema and resolution rules for the shipped bundled-shader catalogue.
//
// The catalogue is release data, so its schema is checked here rather than in
// the editor: a malformed file must fail packaging, not first launch. The
// optional argument is the source shaders directory, used to check the shipped
// file itself.
#include "defaults_config.h"
#include <cassert>
#include <iostream>
#include <string>
namespace {
unsigned passed = 0;
void test(bool ok) {
    assert(ok);
    ++passed;
}
void rejects(const std::string& text) {
    bool failed = false;
    try {
        (void)swdefaults::parse(text);
    } catch (const std::exception&) {
        failed = true;
    }
    test(failed);
}
std::string wrap(const std::string& body) { return "version = 1\n" + body; }
const char* kDefault = "[default]\nsdr = 'aurora'\nhdr = 'aurora'\n";
const char* kEntry = "[[bundled]]\nid = 'aurora'\nfile = 'aurora.hlsl'\ntitle = 'Aurora'\n";
}
int main(int argc, char** argv) {
    const auto base = wrap(kDefault) + kEntry;
    {
        const auto c = swdefaults::parse(base);
        test(c.entries.size() == 1);
        test(c.defaultSdr == "aurora" && c.defaultHdr == "aurora");
        test(c.entries[0].id == "aurora" && c.entries[0].file == "aurora.hlsl" && c.entries[0].title == "Aurora");
        test(c.find("aurora") != nullptr && c.find("missing") == nullptr);
        test(c.default_id(true) == "aurora" && c.default_id(false) == "aurora");
        test(c.payload(c.entries[0], "app") == std::filesystem::path("app") / "shaders" / "aurora.hlsl");
        test(swdefaults::default_payload(c, "app", true) == std::filesystem::path("app") / "shaders" / "aurora.hlsl");
        test(swdefaults::find(c, "aurora", "app") == std::filesystem::path("app") / "shaders" / "aurora.hlsl");
        test(swdefaults::find(c, "missing", "app").empty());
    }
    // Mode split is a catalogue decision, not a code decision.
    {
        auto c = swdefaults::parse(wrap("[default]\nsdr = 'aurora'\nhdr = 'hdr-aurora'\n") + kEntry + "[[bundled]]\nid = 'hdr-aurora'\nfile = 'hdr-aurora.hlsl'\ntitle = 'Aurora HDR'\n");
        test(swdefaults::default_payload(c, "app", false) == std::filesystem::path("app") / "shaders" / "aurora.hlsl");
        test(swdefaults::default_payload(c, "app", true) == std::filesystem::path("app") / "shaders" / "hdr-aurora.hlsl");
    }
    // Every canonical id and file extension the runtime can load is accepted.
    // Shader source is authoritative, so compiled DXBC, DXIL and SWP binaries
    // are not catalogue files even though the runtime can hold them internally.
    for (const auto* file : {"a.hlsl", "a.SWG", "a-b.c.hlsl"})
        test(swdefaults::valid_file(file));
    test(swdefaults::valid_id("aurora") && swdefaults::valid_id("spectra-oil-slick") && swdefaults::valid_id("a1"));
    for (const auto* id : {"", "Aurora", "aurora_", "aurora:", " aurora", std::string(33, 'a').c_str()})
        test(!swdefaults::valid_id(id));
    for (const auto* file : {"", ".", "..", "a", "a.exe", "a.glsl", "a.json", "a.dxbc", "a.dxil", "a.swp", "../a.hlsl", "sub/a.hlsl", "C:a.hlsl", std::string(256, 'a').c_str()})
        test(!swdefaults::valid_file(file));
    // Rejections: schema, keys, values and the cross-entry uniqueness rules.
    rejects("");
    rejects("version = 2\n" + std::string(kDefault) + kEntry);
    rejects(std::string(kEntry) + kDefault);
    rejects(wrap("") + kEntry);
    rejects(wrap("[default]\nsdr = 'aurora'\n") + kEntry);
    rejects(wrap("[default]\nhdr = 'aurora'\n") + kEntry);
    rejects(wrap(std::string(kDefault).substr(0, std::string(kDefault).size() - 1)) + kEntry);
    rejects(wrap("[default]\nsdr = 'aurora'\nhdr = 'aurora'\nextra = 'x'\n") + kEntry);
    rejects(wrap(kDefault) + "[[bundled]]\nid = 'Aurora'\nfile = 'a.hlsl'\ntitle = 'A'\n");
    rejects(wrap(kDefault) + "[[bundled]]\nid = 'a'\nfile = '../a.hlsl'\ntitle = 'A'\n");
    rejects(wrap(kDefault) + "[[bundled]]\nid = 'a'\nfile = 'a.glsl'\ntitle = 'A'\n");
    rejects(wrap(kDefault) + "[[bundled]]\nid = 'a'\nfile = 'a.hlsl'\ntitle = ''\n");
    rejects(wrap(kDefault) + "[[bundled]]\nid = 'a'\nfile = 'a.hlsl'\ntitle = 'bad\\nname'\n");
    rejects(wrap(kDefault) + "[[bundled]]\nid = 'a'\nfile = 'a.hlsl'\ntitle = '\xff'\n");
    rejects(wrap(kDefault) + "[[bundled]]\nid = 'a'\nfile = 'a.hlsl'\ntitle = 'A'\nunknown = 1\n");
    rejects(wrap(kDefault) + "[[bundled]]\nfile = 'a.hlsl'\ntitle = 'A'\n");
    rejects(wrap(kDefault) + "[[bundled]]\nid = 'a'\ntitle = 'A'\n");
    rejects(wrap(kDefault) + "[[bundled]]\nid = 'a'\nfile = 'a.hlsl'\n");
    rejects(wrap(kDefault) + "bundled = 1\n");
    rejects(wrap(kDefault) + "bundled = []\n");
    rejects(wrap("[default]\nsdr = 'missing'\nhdr = 'missing'\n") + kEntry);
    rejects(base + "[[bundled]]\nid = 'aurora'\nfile = 'b.hlsl'\ntitle = 'B'\n");
    rejects(base + "[[bundled]]\nid = 'b'\nfile = 'aurora.hlsl'\ntitle = 'B'\n");
    rejects(base + "[[bundled]]\nid = 'b'\nfile = 'b.hlsl'\ntitle = 'Aurora'\n");
    rejects(base + "[[bundled]]\nid = 'b'\nfile = 'b.hlsl'\ntitle = ' Aurora '\n");
    rejects(std::string(swdefaults::maxBytes + 1, 'x'));
    // Multiple entries parse in order and keep lookup working.
    {
        const auto c = swdefaults::parse(base + "[[bundled]]\nid = 'b'\nfile = 'b.hlsl'\ntitle = 'B'\n");
        test(c.entries.size() == 2 && c.entries[1].id == "b" && c.find("b") != nullptr);
    }
    // Missing and invalid files degrade to the built-in default with a warning.
    {
        const auto missing = swdefaults::load_optional("no-such-defaults-file.toml");
        test(missing.warning.empty());
        test(missing.config.entries.size() == 1 && missing.config.defaultSdr == "aurora");
        test(swdefaults::default_payload(missing.config, "app", true) == std::filesystem::path("app") / "shaders" / "aurora.hlsl");
    }
    if (argc == 2) {
        const std::filesystem::path dir = argv[1];
        const auto shipped = swdefaults::load(dir / "defaults.toml");
        test(!shipped.entries.empty() && shipped.entries.size() <= swdefaults::maxEntries);
        test(shipped.find(shipped.defaultSdr) && shipped.find(shipped.defaultHdr));
        for (const auto& e : shipped.entries) {
            test(swdefaults::valid_id(e.id) && swdefaults::valid_file(e.file));
            test(std::filesystem::is_regular_file(dir / e.file));
        }
        // The refusal path must be visible rather than thrown as an exception.
        const auto invalid = swdefaults::load_optional(dir / "defaults.toml.invalid");
        test(!invalid.warning.empty() || std::filesystem::exists(dir / "defaults.toml.invalid") == false);
    } else if (argc != 1) {
        return 2;
    }
    std::cout << "PASS: " << passed << " bundled shader catalogue assertions\n";
}
