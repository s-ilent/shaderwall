#pragma once
// Candidate runtime: dp_intl 724e507cd5a120f7f8a3eb822266086cac746178.
// The rest of ShaderWall need not know which gettext runtime is used.
#include <dp_intl/file_stream.h>
#include <dp_intl/lang_match.h>
#include <dp_intl/lang_tag_utils.h>
#include <dp_intl/translator.h>
#include <dp_intl/translator_plural_spec.h>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <utility>
#include "locale_label.h"

namespace swlocale {
// English is the source language. The target catalogue's plural formula is
// evaluated by the gettext runtime, never by ShaderWall.
using Backend = dp::intl::Translator<dp::intl::GermanicPluralSpec>;

class Catalog {
    Backend backend;
    std::string language_ = "en";

  public:
    // An embedded, dependency-free English fallback in the source literals.
    Catalog() = default;
    Catalog(const Catalog&) = delete;
    Catalog& operator=(const Catalog&) = delete;
    Catalog(Catalog&&) = default;
    Catalog& operator=(Catalog&&) = default;

    // The caller chooses a path from the installed-language manifest, not
    // from arbitrary preference text. Keep untrusted file handling bounded.
    static Catalog load(const std::filesystem::path& file, std::string language) {
        constexpr std::uintmax_t maxBytes = 4u * 1024u * 1024u;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(file, ec) || ec)
            throw std::runtime_error("Translation catalogue is not a regular file");
        const auto n = std::filesystem::file_size(file, ec);
        if (ec || n == 0 || n > maxBytes) throw std::runtime_error("Invalid translation catalogue size");
        dp::intl::FileStream stream(file);
        Catalog next;
        next.backend = Backend(stream);
        next.language_ = std::move(language);
        return next;
    }
    const std::string& language() const noexcept { return language_; }

    // Return owned strings: these may be stored by notices or deferred UI
    // callbacks and must not dangle when a catalogue is replaced.
    std::string tr(std::string_view english) const {
        const auto result = backend.translate(english);
        return std::string(result.empty() ? english : result);
    }
    // A raw lookup: empty when the key is absent, so the caller supplies its own
    // English fallback. Used for ID-keyed messages.
    //
    // dp_intl returns the id unchanged for a message no catalogue carries, so an
    // echoed key is a miss rather than a translation. Reading the echo as a hit
    // rendered ID-keyed text as its own catalogue key.
    std::string lookup(std::string_view key) const {
        const auto result = backend.translate(key);
        if (result.empty() || result == key) return {};
        return std::string(result);
    }
    std::string trc(std::string_view context, std::string_view english) const {
        const auto result = backend.translateContext(context, english);
        return std::string(result.empty() ? english : result);
    }
    std::string trn(std::uint64_t count, std::string_view one, std::string_view many) const {
        const auto fallback = count == 1 ? one : many;
        // Plural expressions can fail for particular inputs, even after a
        // catalogue has loaded. Fall back for that message rather than crash.
        try {
            const auto result = backend.translateN(count, one, many);
            return std::string(result.empty() ? fallback : result);
        } catch (const dp::intl::Error&) {
            return std::string(fallback);
        }
    }
    std::string trcn(std::string_view context, std::uint64_t count, std::string_view one, std::string_view many) const {
        const auto fallback = count == 1 ? one : many;
        try {
            const auto result = backend.translateContextN(context, count, one, many);
            return std::string(result.empty() ? fallback : result);
        } catch (const dp::intl::Error&) {
            return std::string(fallback);
        }
    }
    std::string label(std::string_view id, std::string_view english) const {
        const auto translated = lookup(id);
        return stable_label(translated.empty() ? english : std::string_view(translated), english, id);
    }
    std::string labelc(std::string_view context, std::string_view english, std::string_view id) const {
        return stable_label(trc(context, english), english, id);
    }
};

// Use the runtime's language matching, including Chinese script/region
// aliases. The returned ID always comes from the trusted installed manifest.
// Explicit English is supported even when no English MO file is installed.
inline std::string choose_language(const std::vector<std::string>& preferred,
    const std::vector<std::string>& installed) {
    std::string selected = "en";
    const dp::intl::LangTagFormat format{dp::intl::LangTagFormat::Separator::Hyphen,
        dp::intl::LangTagFormat::LetterCase::Bcp47};
    dp::intl::matchLang(preferred, [&](const std::vector<std::string_view>& subtags) {
        const auto tag = dp::intl::buildLangTag(subtags, format);
        if (tag == "en") {
            selected = "en";
            return true;
        }
        const auto it = std::find(installed.begin(), installed.end(), tag);
        if (it == installed.end()) return false;
        selected = *it;
        return true;
    });
    return selected;
}
}
