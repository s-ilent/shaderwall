#pragma once
#include <stdexcept>
#include <string>
#include <string_view>

namespace swlocale {
// ImGui interprets ## and ### as label syntax. Never let translation text
// change a widget's identity; reject a translated label containing ##.
inline std::string stable_label(std::string_view translated, std::string_view english, std::string_view id) {
    if (id.empty() || id.find('#') != std::string_view::npos || id.find('\0') != std::string_view::npos)
        throw std::invalid_argument("Invalid localisation widget ID");
    if (english.find("##") != std::string_view::npos || english.find('\0') != std::string_view::npos)
        throw std::invalid_argument("Invalid English localisation widget label");
    if (translated.empty() || translated.find("##") != std::string_view::npos || translated.find('\0') != std::string_view::npos)
        translated = english;
    // A trailing # in the display text would merge with the ### delimiter.
    if (!translated.empty() && translated.back() == '#') translated = english;
    if (!translated.empty() && translated.back() == '#') throw std::invalid_argument("Invalid trailing # in English label");
    return std::string(translated) + "###" + std::string(id);
}
}
