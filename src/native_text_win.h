#pragma once
// Loads a native string from this module's own resource table.
//
// The table is compiled in per language by tools/native_strings.py, so no
// catalogue, no locale object and no gettext runtime is involved at run time.
// Selection follows the application-wide preference in language.toml, which the
// settings editor owns, and falls back to English, which is always embedded.
#include <windows.h>
#include <filesystem>
#include <string>
#include <string_view>
#include "native_strings.h"
#include "locale_win.h"
#include "settings_win.h"

namespace swnative {
inline constexpr unsigned stringTable = 6; // RT_STRING
inline constexpr unsigned englishLangId = 0x0409;

// The low 16 bits of a locale are the LANGID the resource compiler stores with
// LANGUAGE, so a BCP 47 tag is the only identity either side needs.
inline LANGID lang_id(std::string_view tag) {
    if (tag.empty() || tag == "system") return 0;
    // Tags are ASCII by construction. Widening here touches no locale.
    const std::wstring wide(tag.begin(), tag.end());
    // LocaleNameToLCID does not fail on a name it cannot resolve: it answers with
    // LOCALE_CUSTOM_DEFAULT (or the UI variant). Accepting that would silently adopt
    // the user's language for a preference that asked for something else, so the
    // pseudo locales are rejected here. IsValidLocaleName is no help, it only checks
    // the shape of the name.
    const LCID lcid = LocaleNameToLCID(wide.c_str(), 0);
    if (!lcid) return 0;
    const auto langid = static_cast<LANGID>(lcid & 0xFFFF);
    if (langid == 0x1000 || langid == 0x2000) return 0;
    return langid;
}

// One RT_STRING block holds sixteen entries, each a length followed by its
// characters, so loading one id means walking to that slot.
inline std::wstring raw(unsigned id, LANGID lang) {
    if (!lang) return {};
    const auto block = MAKEINTRESOURCEW((id >> 4) + 1);
    const HRSRC found = FindResourceExW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(stringTable), block, lang);
    if (!found) return {};
    const HGLOBAL handle = LoadResource(nullptr, found);
    if (!handle) return {};
    const auto* data = static_cast<const WORD*>(LockResource(handle));
    if (!data) return {};
    const WORD* at = data;
    for (unsigned i = 0; i < (id & 0xF); ++i) at += 1 + *at;
    return std::wstring(reinterpret_cast<const wchar_t*>(at + 1), *at);
}

// Tries the exact tag, then its base language, then English. Untranslated
// messages are already filled with English by the generator, so a language that
// translated only part of the interface still yields complete text.
inline std::wstring text(unsigned id, std::string_view tag) {
    const auto exact = lang_id(tag);
    if (const auto value = raw(id, exact); !value.empty()) return value;
    const auto dash = tag.find('-');
    if (exact && dash != std::string_view::npos)
        if (const auto base = lang_id(tag.substr(0, dash)); base && base != exact)
            if (const auto value = raw(id, base); !value.empty()) return value;
    return raw(id, englishLangId);
}

// The stored preference, resolved against the operating system when it says
// system. Pure, so a caller can drive it from any path.
inline std::string read_preference(const std::filesystem::path& path) {
    std::string tag;
    std::error_code ec;
    if (std::filesystem::is_regular_file(path, ec) && !ec) {
        try {
            const auto table = swconfig::parse(swfile::read(path, 4096, "language file"), 4096);
            if (const auto* node = table.get("language")) tag = swconfig::exact<std::string>(*node, "language");
        } catch (const std::exception&) {
            // A rejected preference is not an error here. The native surfaces fall
            // back to English and the settings editor owns reporting the file.
        }
    }
    if (tag.empty() || tag == "system") {
        const auto preferred = swlocale::system_languages();
        tag = preferred.empty() ? std::string{"en"} : preferred.front();
    }
    return tag;
}

// Caches on the file's modification time, so a language chosen in the settings
// editor reaches the tray and the dialog without restarting anything. An instance
// is owned by the caller, which is what lets the behaviour be tested directly.
class PreferenceCache {
    std::string tag;
    std::filesystem::file_time_type stamp{};
    bool haveStamp = false, loaded = false;

  public:
    const std::string& at(const std::filesystem::path& path) {
        std::error_code ec;
        const auto modified = std::filesystem::last_write_time(path, ec);
        if (loaded && ((ec && !haveStamp) || (!ec && haveStamp && modified == stamp))) return tag;
        loaded = true;
        haveStamp = !ec;
        stamp = modified;
        tag = read_preference(path);
        return tag;
    }
};

inline std::filesystem::path preference_path() {
    try {
        return swsettings::default_path().parent_path() / L"language.toml";
    } catch (const std::exception&) {
        return {};
    }
}

inline std::string preference_tag() {
    static PreferenceCache cache;
    return cache.at(preference_path());
}

inline std::wstring text(unsigned id) { return text(id, preference_tag()); }
}
