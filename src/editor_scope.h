#pragma once
// Product adapter over the portable notices and footer. ShaderWall names five
// scopes; the generic layer only knows how many there are.
#include "ui/ui_notices.h"
namespace swscope {
enum class Scope { Desktop,
    Screensaver,
    Appearance,
    Library,
    Diagnostics };
inline bool editable(Scope s) noexcept {
    return s == Scope::Desktop || s == Scope::Screensaver || s == Scope::Appearance;
}
constexpr std::size_t slot(Scope s) noexcept { return static_cast<std::size_t>(s); }
using Notice = swui::Notice;
// The active object stays at a stable address for the editor's frame-local
// references. Temporarily routed operations cannot overwrite another scope.
class Notices : public swui::Notices<5> {
  public:
    void select(Scope s) noexcept { swui::Notices<5>::select(slot(s)); }
    // A scope-typed guard over the inherited portable one.
    class Guard {
        Notices& owner;
        Scope previous;

      public:
        Guard(Notices& n, Scope s) noexcept : owner(n), previous(static_cast<Scope>(n.current())) { n.select(s); }
        ~Guard() { owner.select(previous); }
        Guard(const Guard&) = delete;
        Guard& operator=(const Guard&) = delete;
    };
};
using Footer = swui::Footer;
inline swui::Footer footer(Scope scope, const swui::Notice& notice, bool modified, bool available, bool newProfile, bool repair, bool restart) {
    static const swui::FooterWords words{
        "Unsaved changes", u8"Unsaved changes · Restart required", "Apply to create the profile.",
        "The saved screensaver settings are invalid. Apply to replace them."};
    return swui::footer(editable(scope), notice, modified, available, newProfile, repair, restart, words);
}
inline const char* discard_message(Scope scope) noexcept {
    switch (scope) {
    case Scope::Screensaver: return "Discard unsaved screensaver settings?";
    case Scope::Appearance: return "Discard unsaved appearance settings?";
    default: return "Discard unsaved desktop wallpaper settings?";
    }
}
}
