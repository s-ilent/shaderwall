#pragma once
// Product adapter over the portable notices and footer. ShaderWall names five
// scopes; the generic layer only knows how many there are.
#include "ui/ui_notices.h"
#include "utf8_path.h"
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
// A document that failed to parse keeps usable defaults, so the footer has to
// say which file is wrong and that applying replaces it. One sentence per
// scope: the screensaver wording must not stand in for a rejected profile or
// appearance file.
inline const char* repair_text(Scope scope) noexcept {
    switch (scope) {
    case Scope::Screensaver: return "The saved screensaver settings are invalid. Apply to replace them.";
    case Scope::Appearance: return "The saved appearance settings are invalid. Apply to replace them.";
    default: return "The saved wallpaper settings are invalid. Apply to replace them.";
    }
}
// The wording is the caller's, because only the catalogue owner knows the
// language. The default keeps every existing call site and the layout test as
// they were. The restart sentence is held in a local: c_str() on the temporary
// from swutf8::bytes() would dangle before the call that reads it.
inline swui::Footer footer(Scope scope, const swui::Notice& notice, bool modified, bool available, bool newProfile, bool repair, bool restart, const swui::FooterWords* words = nullptr) {
    const std::string restartSentence = swutf8::bytes(u8"Unsaved changes · Restart required");
    const swui::FooterWords defaults{
        "Unsaved changes", restartSentence.c_str(), "Apply to create the profile.", repair_text(scope)};
    return swui::footer(editable(scope), notice, modified, available, newProfile, repair, restart, words ? *words : defaults);
}
inline const char* discard_message(Scope scope) noexcept {
    switch (scope) {
    case Scope::Screensaver: return "Discard unsaved screensaver settings?";
    case Scope::Appearance: return "Discard unsaved appearance settings?";
    default: return "Discard unsaved desktop wallpaper settings?";
    }
}
}
