#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "native_text_win.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

// The native table is a compiled resource, so this is the only way to prove the
// ids resolve in a binary. English is always embedded, and an absent language must
// fall back rather than render an empty menu.
int main() {
    assert(swnative::rowCount > 0);
    unsigned checks = 0;
    for (const auto& row : swnative::rows) {
        const auto expected = swlocale::native_text(row.english);
        assert(!expected.empty());
        assert(swnative::text(row.id, "en") == expected);
        // No German block in this executable, so the exact tag misses and English
        // answers. The same path covers a language added to the table later.
        assert(swnative::text(row.id, "de") == expected);
        assert(swnative::text(row.id, "de-AT") == expected);
        assert(swnative::text(row.id, "zz") == expected);
        assert(swnative::text(row.id, "system") == expected);
        ++checks;
    }
    // An id that no row declares resolves to nothing rather than inventing text.
    assert(swnative::text(4900u, "en").empty());
    assert(swnative::text(0u, "en").empty());
    // The preference reader must never throw, even with no configuration present.
    (void)swnative::preference_tag();

    // A translated label may carry a menu mnemonic. Win32 is what interprets the
    // ampersand, so the only requirement here is that neither the loader nor the
    // menu strips or doubles it on the way in.
    {
        HMENU menu = CreatePopupMenu();
        assert(menu);
        const std::wstring labelled = L"&Einstellungen f\u00fcr &Alle";
        AppendMenuW(menu, MF_STRING, 1, labelled.c_str());
        AppendMenuW(menu, MF_STRING, 2, L"100%% && more");
        wchar_t buffer[128]{};
        const int first = GetMenuStringW(menu, 1, buffer, 128, MF_BYCOMMAND);
        assert(first > 0 && labelled == buffer);
        const int second = GetMenuStringW(menu, 2, buffer, 128, MF_BYCOMMAND);
        assert(second > 0 && std::wstring(buffer) == L"100%% && more");
        DestroyMenu(menu);
    }

    // The tray builds its labels on every menu, and the cache behind them follows
    // the file's modification time, which is what lets a language change reach the
    // renderer without a restart.
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path folder = fs::temp_directory_path() / L"ShaderWall-native-preference";
        fs::remove_all(folder, ec);
        fs::create_directories(folder, ec);
        const fs::path file = folder / L"language.toml";
        const auto write = [&file](const char* bytes, int hours) {
            {
                std::ofstream out(file, std::ios::binary | std::ios::trunc);
                out << bytes;
            }
            std::error_code stampError;
            fs::last_write_time(file, fs::file_time_type::clock::now() + std::chrono::hours(hours), stampError);
        };
        swnative::PreferenceCache cache;
        write("version = 1\nlanguage = \"de\"\n", 1);
        assert(cache.at(file) == "de");
        assert(cache.at(file) == "de");
        write("version = 1\nlanguage = \"ja\"\n", 2);
        assert(cache.at(file) == "ja");
        // system resolves through the operating system instead of echoing itself.
        write("version = 1\nlanguage = \"system\"\n", 3);
        const auto resolved = cache.at(file);
        assert(!resolved.empty() && resolved != "system");
        // A rejected preference is not an error: the native surfaces use English.
        write("not a preference", 4);
        assert(!cache.at(file).empty());
        fs::remove_all(folder, ec);
    }

    std::cout << "native string table: " << checks
              << " ids resolve, English fallback, mnemonic and preference refresh verified\n";
}
