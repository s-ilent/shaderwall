#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>
namespace swparam {
inline constexpr size_t maxParams = 16, maxMetadataBytes = 4096, maxLabelBytes = 96, maxEnumOptions = 16;
inline constexpr unsigned parameterSlot = 3, cursorSlot = 4;
enum class Kind { Float,
    Int,
    Bool,
    Enum,
    Color };
using Color = std::array<float, 3>;
// Enum overrides may be stored as an option label. `int32_t` remains valid and
// means "index into the declared options", which is what a profile written before
// labels were recorded contains.
using Value = std::variant<float, int32_t, bool, Color, std::string>;
struct Parameter {
    Kind kind;
    std::string key, label;
    Value initial, minimum, maximum;
    std::vector<std::string> options;
};
using Overrides = std::vector<std::pair<std::string, Value>>;
struct Preset {
    std::string label;
    Overrides values;
};
inline constexpr size_t maxPresets = 16;
struct Schema {
    std::vector<Parameter> parameters;
    bool cursor = false;
    size_t metadataBytes = 0;
    std::vector<Preset> presets;
    bool empty() const noexcept { return parameters.empty() && !cursor; }
};
inline bool ascii_alpha(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline bool identifier(const std::string& s) noexcept {
    if (s.empty() || s.size() > 48 || !ascii_alpha(s.front())) return false;
    for (char c : s)
        if (!ascii_alpha(c) && !(c >= '0' && c <= '9') && c != '_') return false;
    return true;
}
// Accept UTF-8 scalar values but not control characters, malformed encodings or surrogates.
inline bool label_valid(const std::string& s) noexcept {
    if (s.empty() || s.size() > maxLabelBytes) return false;
    for (size_t i = 0; i < s.size();) {
        const auto first = static_cast<unsigned char>(s[i++]);
        uint32_t cp = first;
        unsigned n = 0;
        if (first >= 0xc2 && first <= 0xdf) {
            cp = first & 31;
            n = 1;
        } else if (first >= 0xe0 && first <= 0xef) {
            cp = first & 15;
            n = 2;
        } else if (first >= 0xf0 && first <= 0xf4) {
            cp = first & 7;
            n = 3;
        } else if (first >= 0x80)
            return false;
        if (i + n > s.size()) return false;
        for (unsigned k = 0; k < n; ++k) {
            auto b = static_cast<unsigned char>(s[i++]);
            if ((b & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (b & 63);
        }
        if ((n == 1 && cp < 0x80) || (n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff) || cp < 0x20 || (cp >= 0x7f && cp <= 0x9f)) return false;
    }
    return true;
}
inline bool space(char c) noexcept { return c == ' ' || c == '\t' || c == '\r'; }
struct Token {
    std::string text;
    bool quoted = false;
};
inline std::vector<Token> tokenize(const std::string& line) {
    std::vector<Token> tokens;
    for (size_t i = 0; i < line.size();) {
        while (i < line.size() && space(line[i])) ++i;
        if (i == line.size()) break;
        Token t;
        if (line[i] == '"') {
            t.quoted = true;
            ++i;
            bool closed = false;
            while (i < line.size()) {
                char c = line[i++];
                if (c == '"') {
                    closed = true;
                    break;
                }
                if (c == '\\') {
                    if (i == line.size() || (line[i] != '\\' && line[i] != '"')) throw std::runtime_error("Invalid shader parameter label escape");
                    c = line[i++];
                }
                t.text += c;
            }
            if (!closed || (i < line.size() && !space(line[i])) || !label_valid(t.text)) throw std::runtime_error("Invalid shader parameter label");
        } else {
            size_t start = i;
            while (i < line.size() && !space(line[i])) {
                if (line[i] == '"' || line[i] == '\\') throw std::runtime_error("Invalid unquoted shader parameter token");
                ++i;
            }
            t.text = line.substr(start, i - start);
        }
        tokens.push_back(std::move(t));
    }
    return tokens;
}
inline std::string word(const Token& token) {
    if (token.quoted) throw std::runtime_error("Expected unquoted shader parameter token");
    return token.text;
}
inline std::string label(const Token& token) {
    if (!token.quoted) throw std::runtime_error("Expected quoted shader parameter label");
    return token.text;
}
// Plain decimal only. MSVC's stream extraction also accepts hexadecimal
// floating literals, so 0x1p0 would pass as a parameter value.
inline void require_decimal(const std::string& v) {
    size_t i = 0;
    const size_t n = v.size();
    if (i < n && (v[i] == '+' || v[i] == '-')) ++i;
    bool digits = false;
    while (i < n && v[i] >= '0' && v[i] <= '9') {
        ++i;
        digits = true;
    }
    if (i < n && v[i] == '.') {
        ++i;
        while (i < n && v[i] >= '0' && v[i] <= '9') {
            ++i;
            digits = true;
        }
    }
    if (!digits) throw std::runtime_error("Invalid shader parameter number");
    if (i < n && (v[i] == 'e' || v[i] == 'E')) {
        ++i;
        if (i < n && (v[i] == '+' || v[i] == '-')) ++i;
        bool exponent = false;
        while (i < n && v[i] >= '0' && v[i] <= '9') {
            ++i;
            exponent = true;
        }
        if (!exponent) throw std::runtime_error("Invalid shader parameter number");
    }
    if (i != n) throw std::runtime_error("Invalid shader parameter number");
}
template <typename T>
inline T number(const Token& token) {
    auto s = word(token);
    require_decimal(s);
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    T value{};
    if (!(in >> std::noskipws >> value) || in.peek() != std::char_traits<char>::eof()) throw std::runtime_error("Invalid shader parameter number");
    return value;
}
inline float real(const Token& token) {
    auto v = number<float>(token);
    if (!std::isfinite(v)) throw std::runtime_error("Nonfinite shader parameter number");
    return v;
}
// Index of an enum option by label, or -1. Used wherever an enum value has to
// become a number for the GPU or for the editor's combo box.
inline int32_t option_index(const Parameter& p, const std::string& label) noexcept {
    for (size_t i = 0; i < p.options.size(); ++i)
        if (p.options[i] == label) return static_cast<int32_t>(i);
    return -1;
}
// The numeric form of a value, resolving a stored label. Returns false when the
// value cannot be expressed for this parameter.
inline bool numeric(const Parameter& p, const Value& v, int32_t& out) noexcept {
    if (const auto* x = std::get_if<int32_t>(&v)) {
        out = *x;
        return true;
    }
    if (const auto* name = std::get_if<std::string>(&v)) {
        if (p.kind != Kind::Enum) return false;
        const auto index = option_index(p, *name);
        if (index < 0) return false;
        out = index;
        return true;
    }
    return false;
}
inline bool valid(const Parameter& p, const Value& v) {
    switch (p.kind) {
    case Kind::Float: {
        auto x = std::get_if<float>(&v);
        return x && std::isfinite(*x) && *x >= std::get<float>(p.minimum) && *x <= std::get<float>(p.maximum);
    }
    case Kind::Int: {
        auto x = std::get_if<int32_t>(&v);
        return x && *x >= std::get<int32_t>(p.minimum) && *x <= std::get<int32_t>(p.maximum);
    }
    case Kind::Enum: {
        int32_t index = 0;
        return numeric(p, v, index) && index >= std::get<int32_t>(p.minimum) && index <= std::get<int32_t>(p.maximum);
    }
    case Kind::Bool: return std::holds_alternative<bool>(v);
    case Kind::Color: {
        auto x = std::get_if<Color>(&v);
        if (!x) return false;
        for (float c : *x)
            if (!std::isfinite(c) || c < 0 || c > 1) return false;
        return true;
    }
    }
    return false;
}
// Presets are typed sparse values relative to the authored defaults, not patches
// to the current instance. A preset can never change the GPU ABI.
//
// Every value the author wrote is kept, including one that equals the declared
// default. Dropping those here would make the declaration mean "unspecified" to
// a reader that applies presets sparsely, and would silently rewrite an authored
// appearance whenever the default later moves.
inline Preset parse_preset(const Schema& schema, const std::vector<Token>& tokens) {
    if (schema.parameters.empty() || schema.presets.size() >= maxPresets || tokens.empty()) throw std::runtime_error("Invalid shader preset declaration");
    Preset preset{label(tokens[0]), {}};
    for (const auto& old : schema.presets)
        if (old.label == preset.label) throw std::runtime_error("Duplicate shader preset label");
    std::array<bool, maxParams> seen{};
    for (size_t i = 1; i < tokens.size();) {
        auto key = word(tokens[i++]);
        size_t index = 0;
        while (index < schema.parameters.size() && schema.parameters[index].key != key) ++index;
        if (index == schema.parameters.size() || seen[index]) throw std::runtime_error("Unknown or duplicate preset parameter: " + key);
        seen[index] = true;
        const auto& p = schema.parameters[index];
        const size_t n = p.kind == Kind::Color ? 3 : 1;
        if (tokens.size() - i < n) throw std::runtime_error("Missing preset value: " + key);
        Value value;
        switch (p.kind) {
        case Kind::Float: value = real(tokens[i]); break;
        case Kind::Int:
        case Kind::Enum: value = number<int32_t>(tokens[i]); break;
        case Kind::Bool: {
            const auto b = word(tokens[i]);
            if (b != "true" && b != "false") throw std::runtime_error("Invalid preset boolean: " + key);
            value = b == "true";
            break;
        }
        case Kind::Color: value = Color{real(tokens[i]), real(tokens[i + 1]), real(tokens[i + 2])}; break;
        }
        if (!valid(p, value)) throw std::runtime_error("Preset value outside range: " + key);
        preset.values.emplace_back(std::move(key), std::move(value));
        i += n;
    }
    return preset;
}

inline void declaration(Schema& s, const std::string& name, const std::string& rest) {
    if (s.metadataBytes > maxMetadataBytes || name.size() + rest.size() + 14 > maxMetadataBytes - s.metadataBytes) throw std::runtime_error("Shader parameter metadata too large");
    auto t = tokenize(rest);
    if (name == "cursor") {
        if (s.cursor || !t.empty()) throw std::runtime_error("Invalid or duplicate cursor declaration");
        s.cursor = true;
    } else if (name == "preset") {
        s.presets.push_back(parse_preset(s, t));
    } else if (name == "param") {
        if (!s.presets.empty()) throw std::runtime_error("Declare shader parameters before presets");
        if (s.parameters.size() >= maxParams || t.size() < 4) throw std::runtime_error("Invalid shader parameter count or declaration");
        auto type = word(t[0]);
        Parameter p{};
        p.key = word(t[1]);
        if (!identifier(p.key)) throw std::runtime_error("Invalid shader parameter identifier");
        for (const auto& old : s.parameters)
            if (old.key == p.key) throw std::runtime_error("Duplicate shader parameter identifier");
        if (type == "float" && t.size() == 6) {
            p.kind = Kind::Float;
            p.initial = real(t[2]);
            p.minimum = real(t[3]);
            p.maximum = real(t[4]);
            p.label = label(t[5]);
        } else if (type == "int" && t.size() == 6) {
            p.kind = Kind::Int;
            p.initial = number<int32_t>(t[2]);
            p.minimum = number<int32_t>(t[3]);
            p.maximum = number<int32_t>(t[4]);
            p.label = label(t[5]);
        } else if (type == "bool" && t.size() == 4) {
            p.kind = Kind::Bool;
            const auto b = word(t[2]);
            if (b != "true" && b != "false") throw std::runtime_error("Invalid boolean shader parameter");
            p.initial = b == "true";
            p.minimum = false;
            p.maximum = true;
            p.label = label(t[3]);
        } else if (type == "enum" && t.size() >= 5 && t.size() <= 4 + maxEnumOptions) {
            p.kind = Kind::Enum;
            p.initial = number<int32_t>(t[2]);
            p.label = label(t[3]);
            for (size_t i = 4; i < t.size(); ++i) {
                auto option = label(t[i]);
                for (const auto& old : p.options)
                    if (old == option) throw std::runtime_error("Duplicate shader enum option");
                p.options.push_back(std::move(option));
            }
            p.minimum = int32_t(0);
            p.maximum = static_cast<int32_t>(p.options.size() - 1);
        } else if (type == "color" && t.size() == 6) {
            p.kind = Kind::Color;
            p.initial = Color{real(t[2]), real(t[3]), real(t[4])};
            p.minimum = Color{};
            p.maximum = Color{1, 1, 1};
            p.label = label(t[5]);
        } else
            throw std::runtime_error("Invalid shader parameter type or field count");
        if (!valid(p, p.initial)) throw std::runtime_error("Shader parameter default outside range");
        s.parameters.push_back(std::move(p));
    } else
        throw std::runtime_error("Unknown shader parameter declaration");
    s.metadataBytes += name.size() + rest.size() + 14;
}
struct alignas(16) Slot {
    std::array<uint32_t, 4> words{};
};
static_assert(sizeof(Slot) == 16 && alignof(Slot) == 16 && sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
inline uint32_t bits(float x) noexcept {
    uint32_t out;
    std::memcpy(&out, &x, sizeof(out));
    return out;
}
inline float srgb_to_linear(float x) noexcept { return x <= .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f); }
inline Slot pack(const Parameter& p, const Value& v) {
    if (!valid(p, v)) throw std::runtime_error("Invalid shader parameter value: " + p.key);
    Slot slot;
    switch (p.kind) {
    case Kind::Float: slot.words[0] = bits(std::get<float>(v)); break;
    case Kind::Int: slot.words[0] = static_cast<uint32_t>(std::get<int32_t>(v)); break;
    case Kind::Enum: {
        // A label resolves to the index the shader reads; reordering the options
        // therefore keeps the author's choice rather than the old ordinal.
        int32_t index = 0;
        if (!numeric(p, v, index)) throw std::runtime_error("Invalid shader parameter value: " + p.key);
        slot.words[0] = static_cast<uint32_t>(index);
        break;
    }
    case Kind::Bool: slot.words[0] = std::get<bool>(v) ? 1u : 0u; break;
    case Kind::Color:
        for (size_t i = 0; i < 3; ++i) slot.words[i] = bits(srgb_to_linear(std::get<Color>(v)[i]));
        break;
    }
    return slot;
}
inline std::vector<Slot> defaults(const Schema& schema) {
    std::vector<Slot> result;
    result.reserve(schema.parameters.size());
    for (const auto& p : schema.parameters) result.push_back(pack(p, p.initial));
    return result;
}
// Build a complete replacement payload before committing any values to an instance.
inline std::vector<Slot> pack_overrides(const Schema& schema, const Overrides& overrides) {
    auto result = defaults(schema);
    std::array<bool, maxParams> seen{};
    for (const auto& [key, value] : overrides) {
        size_t index = 0;
        while (index < schema.parameters.size() && schema.parameters[index].key != key) ++index;
        if (index == schema.parameters.size() || seen[index]) throw std::runtime_error("Unknown or duplicate shader parameter override: " + key);
        result[index] = pack(schema.parameters[index], value);
        seen[index] = true;
    }
    return result;
}
// Declarations for shaders that live inside a graph pass.
// The graph ABI packs every parameter into uint4 slots (swSlotN) that reflection
// validates by name and offset, so a graph cannot use the typed packoffset form:
// the slot IS the wire format. Reads go through asfloat() for float and colour.
inline std::string hlsl_packed(const Schema& schema) {
    std::string result;
    if (!schema.parameters.empty()) {
        result = "cbuffer SWParameters : register(b3) {\n";
        for (size_t i = 0; i < schema.parameters.size(); ++i) {
            result += "    uint4 swSlot" + std::to_string(i) + " : packoffset(c" + std::to_string(i) + ");\n";
        }
        result += "};\n";
    }
    return result;
}
// A scalar view of slot N word 0, matching the host's packing for each kind.
inline std::string packed_read(const Schema& schema, size_t index) {
    const auto& p = schema.parameters[index];
    const std::string slot = "swSlot" + std::to_string(index) + ".x";
    if (p.kind == Kind::Float || p.kind == Kind::Color) return "asfloat(" + slot + ")";
    if (p.kind == Kind::Bool) return slot;
    return "int(" + slot + ")";
}
// Explicit packoffsets preserve the host's 16-byte slot layout independently of type.
// This helper is not injected into production wrappers until the renderer binds b3/b4.
inline std::string hlsl(const Schema& schema) {
    std::string result;
    if (!schema.parameters.empty()) {
        result = "cbuffer SWParameters : register(b3) {\n";
        for (size_t i = 0; i < schema.parameters.size(); ++i) {
            const auto& p = schema.parameters[i];
            const char* type = p.kind == Kind::Float ? "float" : p.kind == Kind::Color ? "float3"
                : p.kind == Kind::Bool                                                 ? "uint"
                                                                                       : "int";
            result += std::string("    ") + type + " swParam_" + p.key + " : packoffset(c" + std::to_string(i) + ".x);\n";
        }
        result += "};\n";
    }
    if (schema.cursor) result += "cbuffer SWCursor : register(b4) { float2 iCursor; uint iCursorValid; uint iCursorButtons; };\n";
    return result;
}
struct alignas(16) Cursor {
    float x = 0, y = 0;
    uint32_t valid = 0, buttons = 0;
};
static_assert(sizeof(Cursor) == 16 && alignof(Cursor) == 16);
// Inputs are physical virtual-desktop pixel coordinates, including negative origins.
// Mapping to pixel centers matches mainImage's bottom-left coordinate convention.
inline Cursor cursor_at(int32_t x, int32_t y, int32_t left, int32_t top, int32_t right, int32_t bottom, uint32_t renderW, uint32_t renderH, uint32_t buttons, bool permitted) noexcept {
    if (!permitted || right <= left || bottom <= top || !renderW || !renderH || x < left || x >= right || y < top || y >= bottom) return {};
    const double u = (double(x) - left + .5) / (double(right) - left), v = (double(bottom) - y - .5) / (double(bottom) - top);
    return {float(u * renderW), float(v * renderH), 1, buttons & 7u};
}
}
