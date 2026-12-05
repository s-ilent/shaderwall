#pragma once
#include <string>
#include <stdexcept>
#include <sstream>
#include <cctype>
namespace swcolor {
enum class AuthoredColor { SDR_sRGB,
    HDR_linear };
inline AuthoredColor authored_color(const std::string& source) {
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
    bool code = false, lineContent = false, hdr = false;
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
                if (code || lineContent || hdr || !(words >> name) || name != "hdr" || words >> extra)
                    throw std::runtime_error("Expected a single standalone // @shaderwall hdr before Image code");
                hdr = true;
            }
            i = end;
            continue;
        }
        code = lineContent = true;
        ++i;
    }
    return hdr ? AuthoredColor::HDR_linear : AuthoredColor::SDR_sRGB;
}
}
