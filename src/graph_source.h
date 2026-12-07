#pragma once
// Native ShaderWall graph source: a portable, header-only parser for .swg files.
//
// A graph is ShaderWall's own multi-pass format. This parser reads the textual
// source that ships beside the executable and produces exactly the structures the
// existing render graph executor consumes (swp::Package), so the runtime never
// needs Python, glslangValidator, SPIRV-Cross or FXC to load a bundled wallpaper.
//
// The format is deliberately declarative and line-oriented:
//
//     swg 1
//     hdr                        # authored linear HDR output (optional)
//     param float speed .2 0 1 "Animation speed"
//     preset "Default"
//     buffer A rgba16f           # "scale .5" for a relative extent, "size W H" fixed
//     buffer B rgba16f scale .5
//     pass A
//     // @shaderwall channel 0 buffer B mipmap clamp
//     <HLSL body>
//     image          (the image pass takes no buffer name and no 'pass' keyword)
//     // @shaderwall channel 0 buffer A linear clamp
//     <HLSL body>
//
// Channel declarations name the buffer they sample; the parser resolves that to
// the numeric index the executor expects, so a graph source never repeats the
// container's private output ids.
//
// Portable: no Windows headers, so the schema, resource plan and channel
// validation are exercised by plain test executables.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include "package.h"
#include "shader_parameters.h"

namespace swg {
using swp::Channel;
using swp::Format;
using swp::Package;
using swp::Pass;

inline constexpr size_t maxSource = 8u * 1024u * 1024u;
inline constexpr size_t maxBuffers = 4;

// Wire names are part of the shipped format; keep them stable so an update to a
// bundled .swg never forces a rename in the catalogue.
inline bool parse_format(std::string_view name, Format& out) {
    static constexpr struct {
        const char* name;
        Format value;
    } table[] = {
        {"rgba32f", Format::RGBA32F},
        {"r8", Format::R8},
        {"r16f", Format::R16F},
        {"rg8", Format::RG8},
        {"r32f", Format::R32F},
        {"rg16f", Format::RG16F},
        {"rgba8", Format::RGBA8},
        {"rgb10a2", Format::RGB10A2},
        {"r11g11b10f", Format::R11G11B10F},
        {"rg32f", Format::RG32F},
        {"rgba16f", Format::RGBA16F},
    };
    for (const auto& e : table)
        if (name == e.name) {
            out = e.value;
            return true;
        }
    return false;
}

inline bool parse_filter(std::string_view name, uint32_t& out) {
    if (name == "nearest")
        out = 0;
    else if (name == "linear")
        out = 1;
    else if (name == "mipmap")
        out = 2;
    else
        return false;
    return true;
}

inline bool parse_wrap(std::string_view name, uint32_t& out) {
    if (name == "clamp")
        out = 0;
    else if (name == "repeat")
        out = 1;
    else
        return false;
    return true;
}

struct BufferDecl {
    char name = 0;
    Format format = Format::RGBA32F;
    uint32_t scale = 1000, width = 0, height = 0;
};

// An unresolved channel names its source by buffer letter. Resolution to the
// numeric index happens once every buffer is known.
struct ChannelRef {
    uint32_t present = 0, kind = 0;
    char source = 0;
    uint32_t filter = 1, wrap = 0;
};

struct PassDecl {
    uint32_t id = 0; // 0..3 buffer, 4 image
    std::array<ChannelRef, 4> channels{};
    std::string body;
};

struct GraphSource {
    bool hdr = false;
    swparam::Schema schema;
    std::vector<BufferDecl> buffers;
    std::vector<PassDecl> passes;
};

namespace detail {
// Split on whitespace, honouring double quotes so a label or preset title can
// contain spaces. Quotes are stripped; an unterminated quote is malformed.
inline std::vector<std::string> words(std::string_view line) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        if (i >= line.size()) break;
        std::string token;
        if (line[i] == '"') {
            ++i;
            while (i < line.size() && line[i] != '"') token.push_back(line[i++]);
            if (i >= line.size()) throw std::runtime_error("Unterminated quoted field in graph source");
            ++i;
        } else {
            while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i]))) token.push_back(line[i++]);
        }
        out.push_back(std::move(token));
    }
    return out;
}

inline uint32_t number(const std::string& token, const char* what, uint32_t maxValue) {
    if (token.empty() || token.find_first_not_of("0123456789") != std::string::npos)
        throw std::runtime_error(std::string("Graph ") + what + " must be a non-negative integer");
    const auto value = std::stoul(token);
    if (value > maxValue) throw std::runtime_error(std::string("Graph ") + what + " is out of range");
    return static_cast<uint32_t>(value);
}
} // namespace detail

// Remove the channel directives from a pass body and collect them. Any other
// "@shaderwall" directive inside a pass is a mistake: parameters belong at the
// top of the file so the host can build one schema for the whole graph.
inline std::array<ChannelRef, 4> take_channels(std::string& body) {
    std::array<ChannelRef, 4> channels{};
    std::string kept;
    size_t pos = 0;
    while (pos <= body.size()) {
        const auto end = body.find('\n', pos);
        std::string line = body.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        const auto next = end == std::string::npos ? body.size() : end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto tokens = detail::words(line);
        // Accept "@shaderwall channel ..." either bare or behind a // comment.
        size_t start = 0;
        if (tokens.size() >= 2 && tokens[0] == "//") start = 1;
        if (tokens.size() > start && tokens[start] == "@shaderwall") {
            if (tokens.size() <= start + 1 || tokens[start + 1] != "channel")
                throw std::runtime_error("Only channel directives are allowed inside a graph pass");
            const auto n = tokens.size() - start;
            if (n != 6 && n != 7) throw std::runtime_error("Graph channel needs: index buffer NAME filter [wrap]");
            const auto index = detail::number(tokens[start + 2], "channel index", 3);
            if (channels[index].present) throw std::runtime_error("Duplicate graph channel index");
            ChannelRef c;
            c.present = 1;
            if (tokens[start + 3] == "buffer")
                c.kind = 1;
            else if (tokens[start + 3] == "texture")
                c.kind = 2;
            else if (tokens[start + 3] == "cubemap")
                c.kind = 3;
            else
                throw std::runtime_error("Graph channel kind must be buffer, texture or cubemap");
            if (tokens[start + 4].size() != 1 || tokens[start + 4][0] < 'A' || tokens[start + 4][0] > 'D')
                throw std::runtime_error("Graph channel source must name a buffer A..D");
            c.source = tokens[start + 4][0];
            if (!parse_filter(tokens[start + 5], c.filter)) throw std::runtime_error("Unknown graph channel filter");
            if (n == 7 && !parse_wrap(tokens[start + 6], c.wrap)) throw std::runtime_error("Unknown graph channel wrap");
            channels[index] = c;
        } else {
            kept += body.substr(pos, next - pos);
        }
        if (end == std::string::npos) break;
        pos = next;
    }
    body = std::move(kept);
    return channels;
}

inline GraphSource parse_source(const std::string& text) {
    if (text.size() > maxSource) throw std::runtime_error("Graph source exceeds 8 MiB");
    GraphSource g;
    bool sawVersion = false;
    std::map<char, bool> declared;
    std::array<bool, 5> seen{};
    // Index of the pass being filled, or npos. An index rather than a pointer:
    // pushing to g.passes while a pointer into the vector is live would dangle
    // as soon as the vector grows.
    size_t open = std::string::npos;

    auto close = [&] {
        if (open == std::string::npos) return;
        auto& p = g.passes[open];
        p.channels = take_channels(p.body);
        if (p.body.find_first_not_of(" \t\r\n") == std::string::npos)
            throw std::runtime_error("Graph pass has an empty body");
        open = std::string::npos;
    };

    size_t pos = 0;
    while (pos <= text.size()) {
        const auto end = text.find('\n', pos);
        std::string line = text.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        const auto next = end == std::string::npos ? text.size() : end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto tokens = detail::words(line);
        // A metadata line is a // comment whose body starts with @shaderwall.
        // Accepting the comment form means a parameter block can be written the
        // same way it is in an HLSL source. `tag` is the index of the keyword
        // itself: 1 for a bare directive, 2 behind "// @shaderwall".
        size_t tag = 0;
        if (tokens.size() >= 2 && tokens[0] == "//" && tokens[1] == "@shaderwall")
            tag = 2;
        else if (tokens.size() >= 1 && tokens[0] == "@shaderwall")
            tag = 1;
        const std::string head = tokens.size() > tag ? tokens[tag] : std::string();
        const bool directive = head == "swg" || head == "buffer" || head == "pass" || head == "image" ||
            head == "hdr" || head == "param" || head == "preset" || head == "cursor" ||
            head == "encoding" || head == "gamut";

        if (!directive) {
            // A comment or blank line between sections is fine; anything else is
            // pass content and must belong to one.
            if (open != std::string::npos)
                g.passes[open].body += line + "\n";
            else if (!tokens.empty() && tokens[0] != "//")
                throw std::runtime_error("Graph content outside a pass: " + line);
        } else if (head == "swg") {
            if (sawVersion || tokens.size() != tag + 2 || tokens[tag + 1] != "1")
                throw std::runtime_error("Graph source must start with 'swg 1'");
            sawVersion = true;
        } else if (head == "hdr") {
            if (tokens.size() != tag + 1) throw std::runtime_error("Invalid hdr declaration");
            g.hdr = true;
        } else if (head == "param" || head == "preset" || head == "cursor") {
            close();
            if (!g.passes.empty()) throw std::runtime_error("Shader input declarations must precede every pass");
            // Everything after the keyword is what swparam::declaration expects.
            const auto at = line.find(head, 0);
            std::string rest = line.substr(at + head.size());
            swparam::declaration(g.schema, head, rest);
        } else if (head == "encoding" || head == "gamut") {
            // Graph output is linear scene radiance by construction: the executor
            // applies presentation, so an encoding/gamut directive is accepted but
            // only "linear" is meaningful. Anything else is a mistake worth saying.
            if (tokens.size() != tag + 2) throw std::runtime_error("Invalid graph encoding declaration");
            if (tokens[tag + 1] != "linear")
                throw std::runtime_error("Graph source is authored linear; remove the encoding declaration");
        } else if (head == "buffer") {
            close();
            if (!g.passes.empty()) throw std::runtime_error("Buffer declarations must precede every pass");
            if (tokens.size() < tag + 3) throw std::runtime_error("Buffer needs a name and format");
            BufferDecl b;
            const std::string& nameToken = tokens[tag + 1];
            if (nameToken.size() != 1 || nameToken[0] < 'A' || nameToken[0] > 'D')
                throw std::runtime_error("Buffer name must be A, B, C or D");
            b.name = nameToken[0];
            if (!parse_format(tokens[tag + 2], b.format)) throw std::runtime_error("Unknown buffer format: " + tokens[tag + 2]);
            if (declared.count(b.name)) throw std::runtime_error("Duplicate graph buffer");
            for (size_t i = tag + 3; i < tokens.size(); ++i) {
                if (tokens[i] == "scale") {
                    if (i + 1 >= tokens.size()) throw std::runtime_error("Buffer scale needs a value");
                    if (b.width) throw std::runtime_error("Fixed size and relative scale are mutually exclusive");
                    const double s = std::stod(tokens[++i]);
                    if (!(s >= .1 && s <= 1)) throw std::runtime_error("Buffer scale must be .1..1");
                    b.scale = static_cast<uint32_t>(std::lround(s * 1000));
                } else if (tokens[i] == "size") {
                    if (i + 2 >= tokens.size()) throw std::runtime_error("Buffer size needs WIDTH HEIGHT");
                    if (b.scale != 1000) throw std::runtime_error("Fixed size and relative scale are mutually exclusive");
                    b.width = detail::number(tokens[++i], "buffer width", 16384);
                    b.height = detail::number(tokens[++i], "buffer height", 16384);
                    if (!b.width || !b.height) throw std::runtime_error("Fixed buffer size must be 1..16384");
                } else
                    throw std::runtime_error("Unknown buffer option: " + tokens[i]);
            }
            g.buffers.push_back(b);
            declared[b.name] = true;
        } else if (head == "pass" || head == "image") {
            if (!sawVersion) throw std::runtime_error("Graph source must start with 'swg 1'");
            close();
            const bool image = head == "image";
            if (image && tokens.size() != tag + 1) throw std::runtime_error("image takes no arguments");
            uint32_t id = 4;
            if (!image) {
                const std::string& nameToken = tokens.size() > tag + 1 ? tokens[tag + 1] : std::string();
                if (nameToken.size() != 1 || nameToken[0] < 'A' || nameToken[0] > 'D')
                    throw std::runtime_error("pass needs a buffer name A..D");
                id = static_cast<uint32_t>(nameToken[0] - 'A');
            }
            if (seen[id]) throw std::runtime_error("Duplicate graph pass");
            seen[id] = true;
            PassDecl p;
            p.id = id;
            g.passes.push_back(std::move(p));
            open = g.passes.size() - 1;
        } else {
            throw std::runtime_error("Unknown graph directive: " + head);
        }
        if (end == std::string::npos) break;
        pos = next;
    }
    close();

    if (!sawVersion) throw std::runtime_error("Graph source must start with 'swg 1'");
    if (!seen[4]) throw std::runtime_error("Graph requires an image pass");
    for (uint32_t id = 0; id < 4; ++id)
        if (seen[id] && !declared.count(static_cast<char>('A' + id)))
            throw std::runtime_error("Graph pass has no matching buffer declaration");
    // Stable order: buffers ascending, Image last. The executor requires this.
    std::sort(g.passes.begin(), g.passes.end(), [](const PassDecl& a, const PassDecl& b) { return a.id < b.id; });

    // Resolve channel sources and reject a binding with no declared buffer.
    for (auto& p : g.passes)
        for (auto& c : p.channels) {
            if (!c.present) continue;
            if (!declared.count(c.source))
                throw std::runtime_error(std::string("Graph channel names an undeclared buffer: ") + c.source);
            const uint32_t index = static_cast<uint32_t>(c.source - 'A');
            if (c.kind == 1 && !seen[index]) throw std::runtime_error("Graph channel samples a buffer with no pass");
            c.source = static_cast<char>(index);
        }
    return g;
}

// Build the package the executor consumes. The bodies are left as source; a
// caller that owns a compiler fills in each pass's DXBC afterwards. One pass per
// declared pass — the buffer declarations only describe storage, so they must
// not emit passes of their own or the executor would draw each buffer twice.
inline Package build(const GraphSource& g) {
    Package p;
    p.hdr = g.hdr;
    p.schema = g.schema;
    std::map<uint32_t, const BufferDecl*> storage;
    for (const auto& b : g.buffers) storage[static_cast<uint32_t>(b.name - 'A')] = &b;
    for (const auto& d : g.passes) {
        Pass q;
        q.id = d.id;
        if (d.id < 4) {
            auto it = storage.find(d.id);
            if (it == storage.end()) throw std::runtime_error("Graph pass has no buffer declaration");
            q.scale = it->second->scale;
            q.format = it->second->format;
            q.width = it->second->width;
            q.height = it->second->height;
        }
        for (unsigned i = 0; i < 4; ++i) {
            const auto& c = d.channels[i];
            if (!c.present) continue;
            q.channels[i].kind = c.kind;
            q.channels[i].index = static_cast<uint32_t>(c.source);
            q.channels[i].filter = c.filter;
            q.channels[i].wrap = c.wrap;
        }
        q.code = d.body; // replaced with DXBC by the compiler stage
        p.passes.push_back(std::move(q));
    }
    std::sort(p.passes.begin(), p.passes.end(), [](const Pass& a, const Pass& b) { return a.id < b.id; });
    return p;
}

} // namespace swg
