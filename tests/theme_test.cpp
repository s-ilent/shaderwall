#include "theme_model.h"
#include "utf8_path.h"
#include <cassert>
#include <iostream>
int main() {
    using namespace swtheme;
    int n = 0;
    auto check = [&](bool b) {assert(b);++n; };
    auto reject = [&](const std::string& s) {bool failed=false;try{(void)parse(s);}catch(const std::exception&){failed=true;}check(failed); };
    for (const auto& item : presets) {
        Preferences p;
        p.theme = item.id;
        auto c = palette(p, false);
        check(contrast(c.text, c.background) >= 4.5);
        check(contrast(c.text, c.control) >= 4.5);
        check(contrast(c.muted, c.surface) >= 4.5);
        check(contrast(c.accent, c.surface) >= 3);
        check(contrast(c.accent, c.control) >= 3);
        check(contrast(c.accent, ink(c.accent)) >= 4.5);
        check(contrast(c.error, c.background) >= 4.5);
        check(contrast(c.warning, c.background) >= 4.5);
        check(serialize(parse(serialize(p))) == serialize(p));
        for (RGB v : {0u, 0xffffffu, item.palette.background, item.palette.control, 0x808080u, 0x00ff00u, 0xff0000u}) {
            p.customAccent = true;
            p.accent = v;
            auto a = palette(p, false);
            check(contrast(a.accent, a.control) >= 3);
            check(contrast(a.accent, a.surface) >= 3);
            check(contrast(a.accent, ink(a.accent)) >= 4.5);
            check(a.background == c.background);
            check(contrast(a.text, readable_tint(a.control, a.accent, a.text, .25)) >= 4.5);
            check(contrast(a.text, readable_tint(a.surface, a.accent, a.text, .18)) >= 4.5);
            check(contrast(a.text, readable_tint(a.control, a.text, a.text, .09)) >= 4.5);
            check(contrast(a.text, readable_tint(a.control, a.text, a.text, .16)) >= 4.5);
            check(contrast(a.text, readable_tint(a.surface, a.accent, a.text, .24)) >= 4.5);
            check(contrast(a.text, readable_tint(a.surface, a.text, a.text, .10)) >= 4.5);
            check(contrast(a.text, readable_tint(a.surface, a.accent, a.text, .30)) >= 4.5);
            check(contrast(a.muted, readable_tint(a.surface, a.accent, a.muted, .20)) >= 4.5);
            check(contrast(a.muted, readable_tint(a.surface, a.text, a.muted, .09)) >= 4.5);
        }
    }
    Preferences p;
    p.theme = "system";
    check(palette(p, false).background == preset("graphite").palette.background);
    check(palette(p, true).background == preset("light").palette.background);
    p.scale = 1.25;
    p.compact = true;
    p.accent = 0x123456;
    p.customAccent = true;
    check(serialize(parse(serialize(p))) == serialize(p));
    check(parse(swutf8::bytes(u8"\uFEFFversion=1\r\ntheme='light'\r\n")).theme == "light");
    check(unhex("aBcDeF") == 0xabcdef);
    for (auto s : {"", "version=2", "version=1\ntheme='unknown'", "version=1\nscale=nan", "version=1\nscale=0", "version=1\nscale=2", "version=1\naccent='gg0000'", "version=1\naccent='0'", "version=1\ndensity='large'", "version=1\ncustom_accent=1", "version=1\nversion=1", "version=1\nunknown=true", "version=1\nnoequals", "version=1\n#\x01"}) reject(s);
    reject(std::string(4097, 'a'));
    {
        Preferences a, b;
        check(same(a, b));
        b.theme = "system";
        check(!same(a, b));
        b = a;
        b.compact = true;
        check(!same(a, b));
        b = a;
        b.customAccent = true;
        check(!same(a, b));
        b = a;
        b.accent = 0;
        check(!same(a, b));
        b = a;
        b.scale = 1.25;
        check(!same(a, b));
        check(same(b, parse(serialize(b))));
    }
    std::cout << "PASS theme model: " << n << " assertions\n";
}
