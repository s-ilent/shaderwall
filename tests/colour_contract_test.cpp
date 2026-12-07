// Audits the authored colour contract of every bundled wallpaper.
//
// The declaration a shader makes about its output is a contract the renderer acts
// on, so it has to be right: an HDR-authored shader presented as SDR loses its
// highlights, and an SDR shader presented as HDR is blown out. This reports what
// each entry actually declares, resolved through the same loader the runtime uses,
// and cross-checks the graph package flag against it.
//
// Off-screen and read-only: nothing is drawn and no file is written.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>
#include "shader_source.h"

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

const char* authored_name(swcolor::AuthoredColor c) {
    switch (c) {
    case swcolor::AuthoredColor::SDR_sRGB: return "SDR-sRGB";
    case swcolor::AuthoredColor::SDR_linear: return "SDR-linear";
    case swcolor::AuthoredColor::HDR_linear: return "HDR-linear";
    }
    return "?";
}
} // namespace

int main(int argc, char** argv) {
    try {
        const fs::path exe = argc > 1 ? fs::path(argv[1]) : fs::path("build/bin");
        const auto entries = read_catalogue(exe / "defaults.toml");
        std::printf("catalogue entries: %zu\n\n", entries.size());

        unsigned hdr = 0, sdr = 0, problems = 0;
        std::map<std::string, unsigned> kinds;
        for (const auto& e : entries) {
            const auto payload = exe / "shaders" / fs::path(swutf8::widen(e.file));
            std::string kind, detail;
            bool mismatch = false;
            try {
                if (!fs::is_regular_file(payload)) throw std::runtime_error("payload missing");
                auto prepared = shader_source::prepare(payload, nullptr, true);
                if (prepared.type == shader_source::Kind::Graph) {
                    // A graph's metadata is parsed by the graph reader, not the
                    // single-pass one: the declarations live above the passes and
                    // the bodies are HLSL the colour reader would treat as code.
                    const auto graph = swg::parse_source(prepared.source);
                    const bool declaresHdr = graph.hdr;
                    kind = declaresHdr ? "HDR-linear" : "SDR-linear";
                    mismatch = declaresHdr != prepared.graphPackage.hdr;
                    detail = mismatch ? "graph hdr flag disagrees with its own declaration" : "";
                } else if (prepared.type == shader_source::Kind::Hlsl) {
                    const auto described = swcolor::authored_metadata(prepared.source);
                    kind = authored_name(described.description.color);
                } else {
                    const auto pkg = swp::parse(prepared.source);
                    kind = pkg.hdr ? "HDR-linear" : "SDR-linear";
                }
                if (kind == "HDR-linear")
                    ++hdr;
                else
                    ++sdr;
                ++kinds[kind];
            } catch (const std::exception& ex) {
                kind = "ERROR";
                detail = ex.what();
                mismatch = true;
            }
            if (mismatch) {
                ++problems;
                std::printf("%-22s %-12s %s\n", e.id.c_str(), kind.c_str(), detail.c_str());
            } else {
                std::printf("%-22s %s\n", e.id.c_str(), kind.c_str());
            }
        }
        std::printf("\n%u entries: %u HDR-authored, %u SDR-authored\n", unsigned(entries.size()), hdr, sdr);
        for (const auto& kv : kinds) std::printf("  %s: %u\n", kv.first.c_str(), kv.second);
        if (problems) {
            std::printf("\n%u declaration problem(s)\n", problems);
            return 1;
        }
        std::printf("\nall %zu entries declare a consistent colour contract\n", entries.size());
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
