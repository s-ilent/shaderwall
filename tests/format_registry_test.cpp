// Asserts that every gate which accepts a shader payload agrees with the registry.
//
// The bundled graph wallpapers were registered, seeded, and then refused at load,
// because five separate gates each kept their own list of extensions and .swg had
// reached only some of them. This test fails if any gate disagrees again, so a new
// format cannot be half-registered.
//
// Portable and read-only.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "utf8_path.h"
#include "defaults_config.h"
#include "editor_model.h"
#include "parameter_file.h"
#include "saver_policy.h"
#include "shader_formats.h"

namespace fs = std::filesystem;
namespace {
struct Entry {
    std::string id, file;
};

std::vector<Entry> read_catalogue(const fs::path& path) {
    std::vector<Entry> out;
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open catalogue: " + path.string());
    Entry cur;
    bool open = false;
    std::string line;
    auto flush = [&] {
        if (open && !cur.id.empty() && !cur.file.empty()) out.push_back(cur);
        cur = Entry{};
        open = false;
    };
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("[[bundled]]", 0) == 0) {
            flush();
            open = true;
            continue;
        }
        if (!open) continue;
        auto value = [&](const char* key) {
            const std::string prefix = std::string(key) + " = ";
            if (line.rfind(prefix, 0) != 0) return std::string();
            auto v = line.substr(prefix.size());
            if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
            return v;
        };
        if (auto v = value("id"); !v.empty()) cur.id = v;
        if (auto v = value("file"); !v.empty()) cur.file = v;
    }
    flush();
    return out;
}
} // namespace

int main(int argc, char** argv) {
    try {
        const fs::path dir = argc > 1 ? fs::path(argv[1]) : fs::path("shaders");
        unsigned checks = 0;
        std::vector<std::string> problems;
        auto expect = [&](bool ok, const std::string& what) {
            ++checks;
            if (!ok) problems.push_back(what);
        };

        // Every registered format must answer each gate consistently.
        for (const auto& f : swformat::formats) {
            const std::string ext(f.extension);
            const std::string payload = std::string("wallpaper") + ext;
            expect(swformat::find(ext) == &f, "find() disagrees for " + ext);
            expect(swformat::find(swformat::fold(ext)) == &f, "find() is case sensitive for " + ext);
            // The catalogue and the loader must agree about what may be bundled.
            expect(swdefaults::valid_file(payload) == swformat::has(ext, swformat::Catalogue),
                "catalogue gate disagrees for " + ext);
            // The editor's picker and the importer must agree.
            expect(sweditor::supported(fs::path(payload)) == swformat::has(ext, swformat::Import),
                "editor gate disagrees for " + ext);
            // Importing a translator input produces a package; nothing else is renamed.
            const auto produced = swformat::output_extension(ext);
            expect(swformat::find(produced) != nullptr, "output extension is unregistered for " + ext);
            if (f.caps & swformat::NeedsTool)
                expect(produced == ".swp", "tool input should import as a package: " + ext);
            else
                expect(produced == ext, "import should keep its extension: " + ext);
            // A screensaver payload must also be importable, or the saver could hold
            // a file the library can never refresh.
            if (swformat::has(ext, swformat::ScreenSaver))
                expect(swformat::has(ext, swformat::Import), "screensaver format is not importable: " + ext);
        }

        // The screensaver policy enforces the same rule the registry states.
        for (const auto& f : swformat::formats) {
            const std::string ext(f.extension);
            bool accepted = true;
            try {
                swsaver::Config c;
                c.shader = swutf8::path(fs::current_path() / (std::string("wallpaper") + ext));
                swsaver::validate(c);
            } catch (const std::exception&) {
                accepted = false;
            }
            expect(accepted == swformat::has(ext, swformat::ScreenSaver), "screensaver gate disagrees for " + ext);
        }

        // Every shipped catalogue entry must pass every gate it reaches.
        const auto entries = read_catalogue(dir / "defaults.toml");
        expect(!entries.empty(), "catalogue is empty");
        for (const auto& e : entries) {
            const auto ext = swutf8::path(fs::path(e.file).extension());
            expect(swformat::has(ext, swformat::Catalogue), "catalogue entry uses a non-catalogue format: " + e.id);
            expect(sweditor::supported(fs::path(e.file)), "catalogue entry is not selectable in the editor: " + e.id);
            expect(fs::is_regular_file(dir / e.file), "catalogue entry payload is missing: " + e.id);
            // The parameter reader must understand the format, or saved overrides
            // would validate against an empty schema and fail at load instead.
            if (swformat::has(ext, swformat::Metadata)) {
                try {
                    (void)swparam::file_schema(dir / e.file);
                } catch (const std::exception& ex) {
                    problems.push_back("parameter schema unavailable for " + e.id + ": " + ex.what());
                }
            }
        }

        std::printf("%u consistency checks over %zu catalogue entries\n", checks, entries.size());
        for (const auto& p : problems) std::cout << "  " << p << '\n';
        if (!problems.empty()) {
            std::printf("\n%zu disagreements\n", problems.size());
            return 1;
        }
        std::printf("every gate agrees with the format registry\n");
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
