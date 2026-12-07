// Load every catalogue in a directory through the runtime that will read it.
//
// The release gate must not require GNU gettext, so validity is established by
// the actual parser rather than by an authoring tool that may not be installed.
// Each .mo must also keep its .po source beside it: a compiled-only catalogue
// cannot be reviewed, reproduced or merged in a pull request, and ShaderWall is
// the distributor of its own translations.
#include "language_model.h"
#include <cstdio>
#include <filesystem>
#include <iostream>

int main(int argc, char** argv) {
    // A translation folder may legitimately hold only .po sources while a
    // language is being prepared, so an empty catalogue set is only an error when
    // the caller expects catalogues to exist.
    if (argc != 2 && argc != 3) return 2;
    const bool allowEmpty = argc == 3 && std::string(argv[2]) == "--allow-empty";
    const std::filesystem::path dir(argv[1]);
    std::error_code ec;
    int catalogues = 0, failed = 0;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file()) continue;
        const auto& path = it->path();
        if (path.extension() != L".mo") continue;
        ++catalogues;
        auto source = path;
        source.replace_extension(L".po");
        if (!std::filesystem::is_regular_file(source)) {
            std::cout << "FAIL: " << swutf8::bytes(path.filename().u8string()) << " has no .po source\n";
            ++failed;
            continue;
        }
        try {
            (void)swlocale::Catalog::load(path, swutf8::bytes(path.stem().u8string()));
        } catch (const std::exception& e) {
            std::cout << "FAIL: " << swutf8::bytes(path.filename().u8string()) << ": " << e.what() << "\n";
            ++failed;
        }
    }
    if (ec) {
        std::cout << "FAIL: cannot read " << swutf8::bytes(dir.u8string()) << "\n";
        return 1;
    }
    if (!catalogues) {
        std::cout << (allowEmpty ? "SKIP: no compiled catalogues yet in " : "FAIL: no catalogues in ")
                  << swutf8::bytes(dir.u8string()) << "\n";
        return allowEmpty ? 0 : 1;
    }
    if (failed) return 1;
    std::cout << "PASS: " << catalogues << " catalogues load through the runtime\n";
    return 0;
}
