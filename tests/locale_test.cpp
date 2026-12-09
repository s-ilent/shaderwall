#include "swlocale.h"
#ifdef _WIN32
#include "locale_win.h"
#endif
#include <cassert>
#include <clocale>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::filesystem::path dir(argv[1]); // runner uses an ASCII temporary name
    const std::string numeric = std::setlocale(LC_NUMERIC, nullptr);
    swlocale::Catalog english;
    assert(english.tr("Apply") == "Apply");
    assert(english.trn(0, "wallpaper", "wallpapers") == "wallpapers");
    assert(english.trn(1, "wallpaper", "wallpapers") == "wallpaper");
    assert(english.trn(2, "wallpaper", "wallpapers") == "wallpapers");
    auto de = swlocale::Catalog::load(dir / "de.mo", "de");
    auto ja = swlocale::Catalog::load(dir / "ja.mo", "ja");
    auto ru = swlocale::Catalog::load(dir / "ru.mo", "ru");
    assert(de.tr("Apply") == "Anwenden");
    assert(ja.tr("Apply") == "適用");
    const auto unicodePath = dir / u8"日本語.mo";
    std::filesystem::copy_file(dir / "ja.mo", unicodePath, std::filesystem::copy_options::overwrite_existing);
    assert(swlocale::Catalog::load(unicodePath, "ja").tr("Apply") == "適用");
    std::filesystem::remove(unicodePath);
    assert(de.trc("verb", "Open") == "Öffnen");
    assert(de.trc("state", "Open") == "Offen");
    assert(de.trc("missing", "Open") == "Open");
    assert(de.tr("Missing message") == "Missing message");
    assert(ja.trn(1, "wallpaper", "wallpapers") == "壁紙");
    assert(ja.trn(7, "wallpaper", "wallpapers") == "壁紙");
    assert(ru.trn(1, "wallpaper", "wallpapers") == "обои-одни");
    assert(ru.trn(2, "wallpaper", "wallpapers") == "обои-несколько");
    assert(ru.trn(5, "wallpaper", "wallpapers") == "обои-много");
    assert(ru.trn(11, "wallpaper", "wallpapers") == "обои-много");
    assert(ru.trn(21, "wallpaper", "wallpapers") == "обои-одни");
    assert(ru.trcn("gallery", 2, "item", "items") == "элемента");
    assert(ja.label("apply", "Apply") == "適用###apply");
    // A message no catalogue carries must fall back to the English source. The
    // runtime echoes the id in that case, and the echo must not reach the UI:
    // ID-keyed text would then render as its own catalogue key.
    assert(english.lookup("footer.apply").empty());
    assert(ja.lookup("footer.apply").empty());
    assert(ja.label("footer.apply", "Apply") == "Apply###footer.apply");
    const auto owned = ja.tr("Apply");
    ja = swlocale::Catalog{};
    assert(owned == "適用" && ja.tr("Apply") == "Apply");
    assert(de.tr("Apply") == "Anwenden");
    bool rejected = false;
    try {
        auto bad = swlocale::Catalog::load(dir / "bad.mo", "bad");
        (void)bad;
    } catch (const std::exception&) {
        rejected = true;
    }
    assert(rejected);
    rejected = false;
    try {
        auto missing = swlocale::Catalog::load(dir / "missing.mo", "missing");
        (void)missing;
    } catch (const std::exception&) {
        rejected = true;
    }
    assert(rejected);
    // An unsuccessful replacement must not discard an existing translator.
    try {
        de = swlocale::Catalog::load(dir / "bad.mo", "bad");
    } catch (const std::exception&) {
    }
    assert(de.tr("Apply") == "Anwenden");
    const std::vector<std::string> available{"de", "ja", "ru", "zh-Hans", "zh-Hant", "pt-BR"};
    assert(swlocale::choose_language({"fr-CA", "de-DE"}, available) == "de");
    assert(swlocale::choose_language({"en-AU", "de-DE"}, available) == "en");
    assert(swlocale::choose_language({"zh-CN"}, available) == "zh-Hans");
    assert(swlocale::choose_language({"zh-TW"}, available) == "zh-Hant");
    assert(swlocale::choose_language({"pt-br"}, available) == "pt-BR");
    assert(swlocale::choose_language({"xx-YY"}, available) == "en");
    assert(numeric == std::setlocale(LC_NUMERIC, nullptr));
#ifdef _WIN32
    assert(swlocale::native_text("適用") == L"適用");
    assert(!swlocale::system_languages().empty());
    rejected = false;
    try {
        (void)swlocale::native_text("\xff");
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
#endif
    std::cout << "Localisation candidate integration checks passed\n";
}
