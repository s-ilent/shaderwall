#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "native_text_win.h"
#include <cassert>
#include <iostream>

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
    std::cout << "native string table: " << checks << " ids resolve, English fallback verified\n";
}
