#pragma once
// Typography policy: which faces an interface asks for, and how it degrades when
// a face is unavailable. No platform discovery here; a host supplies the paths.
// The weights and their fallback order are product-independent.
#include <string>
#include <vector>
namespace swui {
// A face the interface would like to have. The order of a list is the fallback
// order, so the first available entry wins.
struct FaceRequest {
    // "body", "semibold", "mono", or "fallback". A fallback face is not selected
    // like the others: it is merged into every face that did load, so translated
    // text and Unicode names can draw glyphs the Latin faces lack.
    std::string role;
    std::vector<std::string> candidates; // absolute paths, most preferred first
};
inline FaceRequest request(const char* role, std::vector<std::string> candidates) { return {role, std::move(candidates)}; }
// Resolved handles the style layer needs. Null means the caller fell back to the
// default atlas font for that role.
struct Typography {
    // Body face, used by PushFont for ordinary text. Null uses ImGui's default.
    void* body = nullptr;
    // Heavier face for headings and section titles. Null uses the body face.
    void* semibold = nullptr;
    // Monospaced face for logs and diagnostics. Null uses the body face.
    void* mono = nullptr;
};
// The Semibold handle is also published here because the style application and
// several widgets push it directly. One ImGui context per process is assumed,
// which is already true of the font atlas.
inline void*& semibold_handle() {
    static void* handle = nullptr;
    return handle;
}
// Selection policy: a requested face wins when present, otherwise the previous
// non-null handle is kept so a missing optional face does not blank the heading.
inline void* choose(void* requested, void* previous) { return requested ? requested : previous; }
}
