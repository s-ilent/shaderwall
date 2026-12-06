#pragma once
#include <array>
#include <cstddef>
#include <string>
#include <utility>
namespace swscope {
enum class Scope { Desktop,
    Screensaver,
    Appearance,
    Library,
    Diagnostics };
inline Scope page(int selection, int displays, bool appearance = true) noexcept {
    if (selection == displays + 1) return Scope::Library;
    if (selection == displays + 2) return Scope::Screensaver;
    if (appearance && selection == displays + 3) return Scope::Appearance;
    if (selection == displays + (appearance ? 4 : 3)) return Scope::Diagnostics;
    return Scope::Desktop;
}
inline bool editable(Scope s) noexcept {
    return s == Scope::Desktop || s == Scope::Screensaver || s == Scope::Appearance;
}
struct Notice {
    std::string text, detail;
    bool error = false;
};
// The active object stays at a stable address for the editor's frame-local
// references. Temporarily routed operations cannot overwrite another scope.
class Notices {
    std::array<Notice, 5> saved{};
    Scope scope = Scope::Desktop;

  public:
    Notice active;
    Scope current() const noexcept { return scope; }
    void select(Scope s) noexcept {
        if (s == scope) return;
        std::swap(active, saved[static_cast<std::size_t>(scope)]);
        scope = s;
        std::swap(active, saved[static_cast<std::size_t>(scope)]);
    }
    class Guard {
        Notices& owner;
        Scope previous;

      public:
        Guard(Notices& n, Scope s) noexcept : owner(n), previous(n.current()) { n.select(s); }
        ~Guard() { owner.select(previous); }
        Guard(const Guard&) = delete;
        Guard& operator=(const Guard&) = delete;
    };
};
struct Footer {
    bool controls = false, apply = false, revert = false;
    std::string text;
};
inline Footer footer(Scope scope, const Notice& notice, bool modified, bool available, bool newProfile, bool repair, bool restart) {
    const bool controls = editable(scope);
    Footer f{controls, controls && available && (modified || newProfile || repair), controls && modified, notice.text};
    if (notice.error) return f;
    if (controls && repair)
        f.text = "The saved screensaver settings are invalid. Apply to replace them.";
    else if (controls && modified)
        f.text = restart ? u8"Unsaved changes · Restart required" : "Unsaved changes";
    else if (controls && newProfile)
        f.text = "Apply to create the profile.";
    return f;
}
inline const char* discard_message(Scope scope) noexcept {
    switch (scope) {
    case Scope::Screensaver: return "Discard unsaved screensaver settings?";
    case Scope::Appearance: return "Discard unsaved appearance settings?";
    default: return "Discard unsaved desktop wallpaper settings?";
    }
}
}
