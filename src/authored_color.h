#pragma once
#include <string>
#include <stdexcept>
#include <sstream>
#include <cctype>
#include "shader_parameters.h"
namespace swcolor {
enum class AuthoredColor { SDR_sRGB,
    SDR_linear,
    HDR_linear };
enum class Gamut { Rec709,
    Rec2020,
    DisplayP3 };
struct AuthoredDescription {
    AuthoredColor color;
    Gamut gamut;
};
struct AuthoredMetadata {
    AuthoredDescription description;
    swparam::Schema schema;
};
inline AuthoredMetadata authored_metadata(const std::string& source) {
    swparam::Schema schema;
    std::string s;
    for (size_t i = source.compare(0, 3, "\xef\xbb\xbf") == 0 ? 3 : 0; i < source.size(); ++i) {
        if (source[i] == '\\' && i + 1 < source.size()) {
            if (source[i + 1] == '\n') {
                ++i;
                continue;
            }
            if (source[i + 1] == '\r' && i + 2 < source.size() && source[i + 2] == '\n') {
                i += 2;
                continue;
            }
        }
        s += source[i];
    }
    bool code = false, lineContent = false, hdr = false, gamutSeen = false, linear = false;
    Gamut gamut = Gamut::Rec709;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '\n') {
            lineContent = false;
            ++i;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(s[i]))) {
            ++i;
            continue;
        }
        if (s.compare(i, 2, "/*") == 0) {
            auto end = s.find("*/", i + 2);
            if (end == std::string::npos) throw std::runtime_error("Unterminated shader comment");
            lineContent = true;
            i = end + 2;
            continue;
        }
        if (s.compare(i, 2, "//") == 0) {
            auto end = s.find('\n', i);
            if (end == std::string::npos) end = s.size();
            std::istringstream words(s.substr(i + 2, end - i - 2));
            std::string tag, name, extra;
            if (words >> tag && tag == "@shaderwall") {
                if (code || lineContent || !(words >> name)) throw std::runtime_error("ShaderWall declarations must precede Image code");
                if (name == "param" || name == "cursor" || name == "preset") {
                    std::string rest;
                    std::getline(words, rest);
                    swparam::declaration(schema, name, rest);
                } else if (name == "hdr" && !hdr && !(words >> extra))
                    hdr = true;
                else if (name == "encoding" && !linear && words >> extra && extra == "linear" && !(words >> extra))
                    linear = true;
                else if (name == "gamut" && !gamutSeen && words >> extra) {
                    if (extra == "rec709")
                        gamut = Gamut::Rec709;
                    else if (extra == "rec2020")
                        gamut = Gamut::Rec2020;
                    else if (extra == "display-p3")
                        gamut = Gamut::DisplayP3;
                    else
                        throw std::runtime_error("Unknown authored gamut");
                    if (words >> extra) throw std::runtime_error("Invalid gamut declaration");
                    gamutSeen = true;
                } else
                    throw std::runtime_error("Invalid or duplicate Image declaration");
            }
            i = end;
            continue;
        }
        code = lineContent = true;
        ++i;
    }
    if (!hdr && gamut != Gamut::Rec709) throw std::runtime_error("Wide gamut currently requires HDR output");
    return {{hdr ? AuthoredColor::HDR_linear : (linear ? AuthoredColor::SDR_linear : AuthoredColor::SDR_sRGB), gamut}, std::move(schema)};
}
// The legacy production wrapper cannot bind these inputs yet. Reject rather than
// compile a shader with silently ignored metadata or uninitialised constants.
inline AuthoredDescription authored_description(const std::string& source) {
    auto metadata = authored_metadata(source);
    if (!metadata.schema.empty()) throw std::runtime_error("Shader parameters and cursor are not supported by this renderer yet");
    return metadata.description;
}
inline AuthoredColor authored_color(const std::string& source) {
    return authored_description(source).color;
}
}
