#pragma once
// Portable per-scope status notices and the measured footer contract. No ImGui,
// Windows or product dependency: a scope is any small unsigned index the host
// chooses, so a host with a different page model can reuse this unchanged.
#include <array>
#include <cstddef>
#include <string>
#include <utility>
namespace swui {
struct Notice {
    std::string text, detail;
    bool error = false;
};
// The active object stays at a stable address for the host's frame-local
// references. Temporarily routed operations cannot overwrite another scope.
template <std::size_t Count>
class Notices {
    std::array<Notice, Count> saved{};
    std::size_t scope = 0;

  public:
    Notice active;
    std::size_t current() const noexcept { return scope; }
    void select(std::size_t s) noexcept {
        if (s >= Count || s == scope) return;
        std::swap(active, saved[scope]);
        scope = s;
        std::swap(active, saved[scope]);
    }
    class Guard {
        Notices& owner;
        std::size_t previous;

      public:
        Guard(Notices& n, std::size_t s) noexcept : owner(n), previous(n.current()) { n.select(s); }
        ~Guard() { owner.select(previous); }
        Guard(const Guard&) = delete;
        Guard& operator=(const Guard&) = delete;
    };
};
struct Footer {
    bool controls = false, apply = false, revert = false;
    std::string text;
};
// Wording differs per product, so the host supplies the sentences it wants and
// this decides only when each one applies.
struct FooterWords {
    const char* unsaved = "Unsaved changes";
    const char* restart = "Unsaved changes · Restart required";
    const char* create = "Apply to create the profile.";
    const char* repair = "";
};
inline Footer footer(bool editable, const Notice& notice, bool modified, bool available, bool fresh, bool repair, bool restart, const FooterWords& words) {
    Footer f{editable, editable && available && (modified || fresh || repair), editable && modified, notice.text};
    if (notice.error) return f;
    if (editable && repair && words.repair && words.repair[0])
        f.text = words.repair;
    else if (editable && modified)
        f.text = restart ? words.restart : words.unsaved;
    else if (editable && fresh && words.create)
        f.text = words.create;
    return f;
}
}
