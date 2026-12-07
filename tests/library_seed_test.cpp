// Checks that every bundled catalogue payload is one the library layer accepts.
//
// The library seeds and validates each catalogue entry before it can appear, and a
// format it does not understand is skipped silently. That is how the eleven graph
// wallpapers failed to appear after being registered: the catalogue named them but
// the library rejected the payload and never offered it.
//
// Portable and read-only: no device, no rendering, no window.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include "utf8_path.h"
#include <vector>
#include "library_model.h"

namespace fs = std::filesystem;

namespace {
struct Entry {
    std::string id, file, title;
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
        if (auto v = value("title"); !v.empty()) cur.title = v;
    }
    flush();
    return out;
}
} // namespace

int main(int argc, char** argv) {
    try {
        const fs::path dir = argc > 1 ? fs::path(argv[1]) : fs::path("shaders");
        const auto entries = read_catalogue(dir / "defaults.toml");
        if (entries.empty()) throw std::runtime_error("catalogue is empty");

        unsigned accepted = 0;
        std::map<std::string, unsigned> byKind;
        std::vector<std::string> rejected;
        for (const auto& e : entries) {
            const auto payload = dir / fs::path(swutf8::widen(e.file));
            try {
                if (!fs::is_regular_file(payload)) throw std::runtime_error("payload missing");
                // The mode the library records is the authored one, and the seed
                // path derives it before it can validate.
                const auto ext = swlibrary::extension(payload);
                const auto data = swlibrary::read(payload, ext == ".swp" ? swp::MaxPackage : swlibrary::maxSource);
                const auto color = swlibrary::authored_color_of(data, ext);
                const bool hdr = color == swcolor::AuthoredColor::HDR_linear;
                // Both checks the seeding path applies before an entry is offered.
                swlibrary::validate_payload(payload, hdr);
                (void)swlibrary::schema_of(data, ext);
                ++accepted;
                ++byKind[swlibrary::inspector_source(payload)];
            } catch (const std::exception& ex) {
                rejected.push_back(e.id + ": " + ex.what());
            }
        }
        for (const auto& kv : byKind) std::printf("%-14s %u\n", kv.first.c_str(), kv.second);
        std::printf("\n%u/%zu bundled payloads accepted by the library\n", accepted, entries.size());
        for (const auto& r : rejected) std::cout << "  REJECTED " << r << '\n';
        if (!rejected.empty()) return 1;

        // Seed a throwaway library the way the editor does. A linked entry stores
        // only title, mode and catalogue id, so what matters is that each one is
        // written and reads back with its id intact; the catalogue then resolves
        // the payload at load time.
        const auto scratch = fs::temp_directory_path() / "ShaderWall-seed-probe";
        std::error_code ec;
        fs::remove_all(scratch, ec);
        fs::create_directories(scratch);
        struct Clean {
            fs::path p;
            ~Clean() {
                std::error_code ec;
                fs::remove_all(p, ec);
            }
        } clean{scratch};
        unsigned seeded = 0;
        std::vector<std::string> broken;
        for (size_t i = 0; i < entries.size(); ++i) {
            const auto& e = entries[i];
            const auto payload = dir / fs::path(swutf8::widen(e.file));
            const auto ext = swlibrary::extension(payload);
            const auto data = swlibrary::read(payload, ext == ".swp" ? swp::MaxPackage : swlibrary::maxSource);
            const bool hdr = swlibrary::authored_color_of(data, ext) == swcolor::AuthoredColor::HDR_linear;
            // The folder name is a braced GUID; derive a stable one from the index.
            char guid[40]{};
            std::snprintf(guid, sizeof guid, "{00000000-0000-4000-8000-%012u}", unsigned(i));
            const std::string id = guid;
            swlibrary::Stage stage(scratch, id);
            const auto written = stage.commit_linked(e.title, hdr, e.id, swlibrary::Entry{stage.final, payload, e.title, hdr, e.id});
            std::string readBack;
            if (!swlibrary::linked_id(written.folder, readBack) || readBack != e.id)
                broken.push_back(e.id);
            else if (written.hdr != hdr || written.title != e.title)
                broken.push_back(e.id);
            else
                ++seeded;
        }
        std::printf("%u seeded and read back with their catalogue ids\n", seeded);
        for (const auto& b : broken) std::cout << "  BROKEN " << b << '\n';
        if (!broken.empty() || seeded != entries.size()) return 1;
        std::printf("\nall %zu bundled wallpapers seed as linked entries\n", entries.size());
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
