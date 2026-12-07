#include "locale_label.h"
#include <cassert>

int main() {
    using swlocale::stable_label;
    assert(stable_label("Apply", "Apply", "apply") == "Apply###apply");
    assert(stable_label("適用", "Apply", "apply") == "適用###apply");
    assert(stable_label("Anwenden", "Apply", "apply") == "Anwenden###apply");
    assert(stable_label("Bad###wrong", "Apply", "apply") == "Apply###apply");
    assert(stable_label("Bad##wrong", "Apply", "apply") == "Apply###apply");
    assert(stable_label("Bad#", "Apply", "apply") == "Apply###apply");
    assert(stable_label(std::string_view("x\0y", 3), "Apply", "apply") == "Apply###apply");
    assert(stable_label("", "Apply", "apply") == "Apply###apply");
    bool rejected = false;
    try {
        (void)stable_label("OK", "OK", "bad#id");
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);
}
