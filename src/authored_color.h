#pragma once
#include <string>
#include <stdexcept>
#include <sstream>
#include <cctype>
#include "shader_parameters.h"
#include "animation_clock.h"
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
    swanim::OptIn animation;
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
    swanim::OptIn animation{};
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
                } else if (name == "animate") {
                    // Opt-in host timing. Each clause names one mechanism, so a
                    // shader asks only for what it uses and the baseline
                    // behaviour is what remains when it asks for nothing.
                    std::string clause;
                    bool any = false;
                    while (words >> clause) {
                        any = true;
                        if (clause == "integrated-time")
                            animation.integratedTime = true;
                        else if (clause == "independent-time")
                            animation.independentTime = true;
                        else if (clause == "smoothed-cursor")
                            animation.smoothedCursor = true;
                        else if (clause == "reference-size")
                            animation.referenceSize = true;
                        else
                            throw std::runtime_error("Unknown animation declaration");
                    }
                    if (!any) throw std::runtime_error("Empty animation declaration");
                    // Both time uniforms are the same block, so a shader that
                    // asks for either one receives the declaration once.
                    if (animation.integratedTime && animation.independentTime) animation.independentTime = true;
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
    // An opt-in needs the uniforms it reads to actually exist, so reject a
    // declaration whose parameters are missing rather than binding a constant
    // the shader never declared. `rateKey` names which parameter scales the
    // integrated clock, so the declaration is only meaningful with one.
    const auto declared = [&schema](const char* key) {
        for (const auto& p : schema.parameters)
            if (p.key == key) return true;
        return false;
    };
    if (animation.integratedTime && !declared(swanim::rateKey)) throw std::runtime_error("Integrated time requires a drift rate parameter");
    if (animation.referenceSize && !declared(swanim::referenceKey)) throw std::runtime_error("Reference size requires a reference size parameter");
    if (animation.smoothedCursor && !schema.cursor) throw std::runtime_error("Smoothed cursor requires cursor input");
    return {{hdr ? AuthoredColor::HDR_linear : (linear ? AuthoredColor::SDR_linear : AuthoredColor::SDR_sRGB), gamut}, std::move(schema), animation};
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
