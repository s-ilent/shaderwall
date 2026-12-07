#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "language_model.h"
#include "native_text_win.h"
#include <cassert>
#include <clocale>
#include <fstream>
#include <iostream>
namespace fs = std::filesystem;

static void write(const fs::path& path, std::string bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const fs::path work = fs::path(argv[1]) / "language-model";
    const fs::path fixtures(argv[2]);
    std::error_code ec;
    fs::remove_all(work, ec);
    const fs::path install = work / "install";

    // A tag is a catalogue name, never a path. Separators, traversal, dots and
    // upper-case language letters are all rejected, so a hand-edited preference
    // cannot name a file outside the installed folder.
    assert(swlang::valid_tag("en") && swlang::valid_tag("de") && swlang::valid_tag("zh-Hans") && swlang::valid_tag("pt-BR") && swlang::valid_tag("es-419"));
    for (const char* bad : {"", "e", "english", "DE", "de_DE", "../de", "..", "de/../en", "de.", ".de", "de-DE-extra", "de-", "-de", "d3", "de-D"})
        assert(!swlang::valid_tag(bad));

    // Preference document: bounded, versioned, and strict about unknown keys.
    swlang::Preferences p;
    assert(p.language == swlang::system_tag);
    assert(swlang::same(swlang::parse(swlang::serialize(p)), p));
    p.language = "pt-BR";
    assert(swlang::parse(swlang::serialize(p)).language == "pt-BR");
    bool rejected = false;
    try {
        (void)swlang::parse("version = 1\nlanguage = \"../escape\"\n");
    } catch (const std::exception&) {
        rejected = true;
    }
    assert(rejected);
    rejected = false;
    try {
        (void)swlang::parse("version = 2\nlanguage = \"de\"\n");
    } catch (const std::exception&) {
        rejected = true;
    }
    assert(rejected);
    rejected = false;
    try {
        (void)swlang::parse("version = 1\nlanguage = \"de\"\nessay = 1\n");
    } catch (const std::exception&) {
        rejected = true;
    }
    assert(rejected);

    // No catalogue folder at all: English is the only offered language and the
    // translator still answers, because the source strings are compiled in.
    swlang::Localisation loc;
    assert(loc.english() && loc.tr("Apply") == "Apply");
    auto available = swlang::installed(install);
    assert(available.size() == 1 && available[0] == "en");
    assert(loc.apply(install, swlang::system_tag) && loc.english());

    // The manifest is the folder listing, and only a valid, non-symlinked
    // regular file counts. A stray text file, a directory named like a
    // catalogue and a file with an unusable stem are all ignored.
    fs::create_directories(install / "locales");
    for (const char* lang : {"de", "ja", "ru"})
        fs::copy_file(fixtures / (std::string(lang) + ".mo"), install / "locales" / (std::string(lang) + ".mo"), fs::copy_options::overwrite_existing);
    write(install / "locales" / "notes.txt", "not a catalogue");
    write(install / "locales" / "bad name.mo", "not a catalogue");
    fs::create_directories(install / "locales" / "fr.mo");
    available = swlang::installed(install);
    assert(available == (std::vector<std::string>{"en", "de", "ja", "ru"}));

    // Explicit tags are honoured only while installed; anything else falls
    // through to the operating system preference and then to English.
    assert(swlang::resolve("de", available, {}) == "de");
    assert(swlang::resolve("en", available, {}) == "en");
    assert(swlang::resolve("fr", available, {}) == "en");
    assert(swlang::resolve(swlang::system_tag, available, {"fr-CA", "de-DE"}) == "de");
    assert(swlang::resolve(swlang::system_tag, available, {"en-AU", "de-DE"}) == "en");
    assert(swlang::resolve(swlang::system_tag, available, {"pt-br"}) == "en");
    assert(swlang::resolve("../../de", available, {"ja-JP"}) == "ja");

    // A live change replaces the catalogue and leaves no numeric-locale side
    // effect behind, which is the reason this runtime was chosen over libintl.
    const std::string numeric = std::setlocale(LC_NUMERIC, nullptr);
    assert(loc.apply(install, "de") && loc.language == "de" && loc.error.empty());
    assert(loc.tr("Apply") == "Anwenden");
    assert(loc.label("Apply", "apply") == "Anwenden###apply");
    assert(loc.apply(install, "ru") && loc.language == "ru");
    // The catalogue's own gettext formula decides the plural form: Russian needs
    // three, source English only two.
    assert(loc.catalog.trn(1, "wallpaper", "wallpapers") == "обои-одни");
    assert(loc.catalog.trn(2, "wallpaper", "wallpapers") == "обои-несколько");
    assert(loc.catalog.trn(5, "wallpaper", "wallpapers") == "обои-много");
    assert(numeric == std::setlocale(LC_NUMERIC, nullptr));

    // An installed language requested explicitly but absent from the manifest
    // resolves to English rather than failing the change.
    assert(loc.apply(install, "fr") && loc.language == "en" && loc.tr("Apply") == "Apply");
    assert(loc.apply(install, "ja") && loc.language == "ja" && loc.tr("Apply") == "\u9069\u7528");

    // A corrupt catalogue must not replace a working one: the change fails, the
    // previous translator keeps serving, and the caller is told why in English.
    write(install / "locales" / "de.mo", "not an MO catalogue");
    assert(!loc.apply(install, "de"));
    assert(loc.language == "ja" && loc.tr("Apply") == "\u9069\u7528");
    assert(!loc.error.empty());
    // English needs no file, so it always recovers from a broken catalogue.
    assert(loc.apply(install, "en") && loc.english() && loc.tr("Apply") == "Apply");

    // The two layers must agree on the selected language. dp_intl resolves a
    // preference to an installed tag, and the native table maps that same tag to the
    // LANGID the resource compiler wrote. Chinese scripts and regional variants are
    // where they can drift, so those are the cases that matter.
    struct Selection {
        const char* preference;
        std::vector<std::string> installed, preferred;
        const char* expected;
    };
    const std::vector<Selection> selections{
        {"system", {"en", "de", "zh-Hans"}, {"zh-CN"}, "zh-Hans"},
        {"system", {"en", "zh-Hant"}, {"zh-TW"}, "zh-Hant"},
        {"system", {"en", "zh-Hant"}, {"zh-HK"}, "zh-Hant"},
        {"system", {"en", "pt-BR"}, {"pt-br"}, "pt-BR"},
        {"system", {"en", "de"}, {"de-AT"}, "de"},
        {"system", {"en", "de"}, {"fr-CA", "de-CH"}, "de"},
        {"system", {"en"}, {"xx-YY"}, "en"},
        {"de", {"en", "de"}, {}, "de"},
        {"zh-Hant", {"en", "zh-Hant"}, {}, "zh-Hant"},
        {"fr", {"en", "de"}, {}, "en"},
        {"en", {"en", "de"}, {}, "en"},
    };
    for (const auto& row : selections) {
        const auto tag = swlang::resolve(row.preference, row.installed, row.preferred);
        assert(tag == row.expected);
        // Everything the picker can offer must be reachable from the resources.
        if (tag != "en") assert(swnative::lang_id(tag) != 0);
    }
    // The aliases that Windows itself maps, which is why one catalogue answers under
    // several LANGIDs.
    // The values Windows actually returns, recorded so a drift in the resource
    // generator is visible rather than silently dropping Traditional Chinese.
    assert(swnative::lang_id("zh-CN") == 0x0804 && swnative::lang_id("zh-Hans") == 0x0804);
    assert(swnative::lang_id("zh-Hant") == 0x0C04 && swnative::lang_id("zh-HK") == 0x0C04);
    assert(swnative::lang_id("zh-TW") == 0x0404);
    assert(swnative::lang_id("de") != 0 && swnative::lang_id("de-AT") != 0 && swnative::lang_id("de-AT") != swnative::lang_id("de"));
    assert(swnative::lang_id("system") == 0 && swnative::lang_id("") == 0 && swnative::lang_id("zz") == 0);

    fs::remove_all(work, ec);
    std::cout << "Language preference, catalogue selection and native LANGID agreement passed\n";
}
