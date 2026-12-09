#pragma once
// Product adapter over the portable notices and footer. ShaderWall names five
// scopes; the generic layer only knows how many there are.
#include "ui/ui_notices.h"
#include "message_marker.h"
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
    case Scope::Screensaver: return N_("The saved screensaver settings are invalid. Apply to replace them.");
    case Scope::Appearance: return N_("The saved appearance settings are invalid. Apply to replace them.");
    default: return N_("The saved wallpaper settings are invalid. Apply to replace them.");
    }
}
// One source for the restart sentence, so the default wording and the layout
// test cannot drift apart. This is a plain narrow literal, which is already the
// right UTF-8 bytes because the source file is. The C++23 migration built the
// sentence in a temporary std::string and handed its c_str() to FooterWords,
// which left the footer reading a destroyed pointer; a literal has static
// storage, so the question cannot arise.
inline const char* restart_text() noexcept { return "Unsaved changes · Restart required"; }
// The wording is the caller's, because only the catalogue owner knows the
// language. The default keeps every existing call site and the layout test as
// they were.
inline swui::Footer footer(Scope scope, const swui::Notice& notice, bool modified, bool available, bool newProfile, bool repair, bool restart, const swui::FooterWords* words = nullptr) {
    const swui::FooterWords defaults{
        "Unsaved changes", restart_text(), "Apply to create the profile.", repair_text(scope)};
    return swui::footer(editable(scope), notice, modified, available, newProfile, repair, restart, words ? *words : defaults);
}
// Which discard prompt applies is a scope rule; the wording belongs to the
// catalogue owner, so the scope reports a kind rather than a sentence.
enum class Discard { Desktop,
    Screensaver,
    Appearance };
inline Discard discard_kind(Scope scope) noexcept {
    switch (scope) {
    case Scope::Screensaver: return Discard::Screensaver;
    case Scope::Appearance: return Discard::Appearance;
    default: return Discard::Desktop;
    }
}
}
