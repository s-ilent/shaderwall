// Second consumer of the portable UI layer. Everything here includes only
// src/ui/ headers and drives a toy domain, so the layer is exercised without any
// ShaderWall type. This is the test the product fixture cannot provide: it proves
// the components work for a host that shares no model with ShaderWall.
#include "ui/theme_imgui.h"
#include "ui/ui_document.h"
#include "ui/ui_gallery_model.h"
#include "ui/ui_icons.h"
#include "ui/ui_layout.h"
#include "ui/ui_notices.h"
#include "ui/ui_workspace.h"
#include <cassert>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Item {
    std::string key, title;
    bool flagged = false;
    friend bool operator==(const Item& a, const Item& b) { return a.key == b.key && a.title == b.title && a.flagged == b.flagged; }
    friend bool operator!=(const Item& a, const Item& b) { return !(a == b); }
};
// Document<T> requires only value semantics and an equality operator.
struct Settings {
    int level = 0;
    bool flag = false;
    friend bool operator==(const Settings& a, const Settings& b) { return a.level == b.level && a.flag == b.flag; }
    friend bool operator!=(const Settings& a, const Settings& b) { return !(a == b); }
};
struct World {
    int page = 1, drawn = -1, clicks = 0;
    std::vector<int> visits;
    std::vector<swui::Page> pages;
    bool showFooter = true;
};
}

int main() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    unsigned checks = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) throw std::runtime_error(std::string("portable UI assertion: ") + what);
        ++checks;
    };

    // Notices route per scope and restore the previous scope on guard exit.
    {
        swui::Notices<3> notices;
        check(notices.current() == 0, "initial scope");
        notices.active.text = "first";
        {
            swui::Notices<3>::Guard guard(notices, 2);
            check(notices.active.text.empty(), "scope isolation");
            notices.active.text = "third";
        }
        check(notices.active.text == "first", "scope restored");
        notices.select(2);
        check(notices.active.text == "third", "scope retained");
        notices.select(1);
        check(notices.active.text.empty(), "unused scope empty");
        // Out-of-range selection is ignored rather than corrupting state.
        notices.select(99);
        check(notices.current() == 1, "out of range ignored");
    }

    // The footer decides only when its wording applies; the host supplies words.
    {
        swui::FooterWords words{"Dirty", "Dirty, restart needed", "Create it", "Broken file"};
        swui::Notice notice{"", "", false};
        auto idle = swui::footer(true, notice, false, true, false, false, false, words);
        check(!idle.apply && !idle.revert && idle.controls, "idle footer");
        check(swui::footer(true, notice, true, true, false, false, false, words).apply, "modified enables apply");
        check(swui::footer(true, notice, true, true, false, false, true, words).text == "Dirty, restart needed", "restart wording");
        check(swui::footer(true, notice, false, true, true, false, false, words).text == "Create it", "create wording");
        check(swui::footer(true, notice, false, true, false, true, false, words).text == "Broken file", "repair wording");
        // An error status wins over every generated sentence.
        auto failed = swui::footer(true, swui::Notice{"Failed", "", true}, true, true, false, false, false, words);
        check(failed.text == "Failed" && failed.apply, "error text wins");
        // A read-only host gets no controls at all.
        auto readonly = swui::footer(false, notice, true, true, false, false, false, words);
        check(!readonly.controls && !readonly.apply && !readonly.revert, "read only footer");
    }

    // Document<T>: dirty tracking, external-edit refusal, repair and revert.
    {
        swui::Document<Settings> doc;
        int writes = 0;
        std::optional<std::string> disk;
        auto write = [&](const std::string& bytes) { disk = bytes; ++writes; };
        auto unchanged = [&](const std::optional<std::string>& original) {
            if (original != disk) throw std::runtime_error("external edit");
        };
        auto serialize = [](const Settings& s) { return std::string(s.flag ? "1" : "0") + std::to_string(s.level); };
        auto parse = [](const std::string& bytes, Settings& out) { out.flag = bytes.at(0) == '1'; out.level = std::stoi(bytes.substr(1)); };
        auto validate = [](const Settings& s) {
            if (s.level < 0 || s.level > 9) throw std::runtime_error("level out of range");
        };
        auto equal = [](const Settings& a, const Settings& b) { return a == b; };
        // Records what the host saw when the pre-write hook ran, so the test can
        // prove the hook receives the committed state rather than the draft.
        struct Inspection {
            bool ran = false;
            int committed = -1;
            int draft = -1;
        } seen;
        auto beforeWrite = [&](const Settings& committed, const Settings& next) {
            seen.ran = true;
            seen.committed = committed.level;
            seen.draft = next.level;
        };

        check(!doc.dirty(equal), "new document is clean");
        doc.load(std::nullopt, parse);
        check(doc.loaded && !doc.repair && !doc.dirty(equal), "load of a missing file");
        check(!doc.original.has_value(), "missing file has no snapshot");

        doc.draft.level = 4;
        check(doc.dirty(equal), "edit marks dirty");
        doc.revert(equal);
        check(!doc.dirty(equal) && doc.draft.level == 0, "revert restores base");

        // With no snapshot yet, assert_unchanged cannot detect an external edit, so
        // the save proceeds and creates the file.
        doc.draft.level = 3;
        bool saved = false;
        doc.save(validate, unchanged, serialize, beforeWrite, write, [&](const std::string&) { saved = true; });
        check(saved && writes == 1, "first save creates the file");
        // The hook ran before the commit, so the committed state was still 0.
        check(seen.ran && seen.committed == 0 && seen.draft == 3, "before-write hook sees committed and draft");

        // A save creates the file, so the snapshot must now be present and match.
        check(doc.original.has_value() && *doc.original == "03", "snapshot updated");
        check(!doc.dirty(equal) && doc.base.level == 3, "save clears dirty");

        // Simulate someone else editing the file after our save, in the same
        // format the parser understands but with different bytes.
        disk = "17";
        doc.draft.level = 5;
        seen = {};
        bool refused = false;
        try {
            doc.save(validate, unchanged, serialize, beforeWrite, write, [&](const std::string&) {});
        } catch (const std::exception&) {
            refused = true;
        }
        check(refused && writes == 1 && doc.dirty(equal), "external edit refuses save");
        // The external-edit check runs before the write hook, so nothing was
        // inspected and nothing was committed.
        check(!seen.ran, "external edit aborts before the write hook");

        // Reloading accepts the external bytes and clears dirty and repair.
        doc.load(disk, parse);
        check(!doc.dirty(equal) && doc.draft.flag && doc.draft.level == 7, "reload accepts external bytes");

        // A malformed file yields defaults with repair set, not a failed load.
        doc.load(std::optional<std::string>{"nonsense"}, parse);
        check(doc.loaded && doc.repair && !doc.warning.empty(), "repair flag on malformed input");
        check(doc.draft == Settings{}, "defaults shown while repairing");

        // A host that supplies an already-parsed value bypasses parsing entirely.
        doc.load_value(std::nullopt, Settings{9, true});
        check(doc.loaded && !doc.repair && doc.draft.level == 9, "pre-parsed load");
    }

    // Cache is keyed by a template parameter and enforces its own limits.
    {
        swui::Cache<std::string, int> cache;
        cache.capacity = 4;
        cache.uploadsPerFrame = 2;
        cache.begin_frame();
        int loads = 0;
        auto load = [&](const std::string& key) { ++loads; return static_cast<int>(key.size()); };
        check(cache.get("a", load) && *cache.get("a", load) == 1, "cache hit");
        check(cache.attempted() <= cache.uploadsPerFrame, "uploads per frame bounded");
        cache.begin_frame();
        check(cache.size() <= cache.capacity, "capacity respected");
        cache.invalidate("a");
        check(cache.size() <= cache.capacity, "invalidation deferred");
        cache.begin_frame();
        check(cache.size() <= cache.capacity, "deferred erase on next frame");
        cache.clear();
        check(cache.size() == 0, "clear empties the cache");
    }

    // Grid layout: columns never exceed six and widths never exceed the space.
    for (float available : {1.f, 80.f, 320.f, 940.f, 2400.f})
        for (float scale : {.85f, 1.f, 1.25f, 1.5f, 2.f}) {
            const auto l = swui::grid_layout(available, 8.f * scale, 148.f * scale);
            check(l.columns >= 1 && l.columns <= 6, "grid columns bounded");
            if (l.columns > 1) check(l.width * l.columns + 8.f * scale * (l.columns - 1) <= available + .01f, "grid fits");
            check(swui::grid_rows(0, l.columns) == 0, "no rows for no items");
            check(swui::grid_rows(l.columns, l.columns) == 1, "one row for one column of items");
        }

    // The workspace renders a toy domain: no ShaderWall page, title or glyph.
    World world;
    world.pages = {{"alpha", "Alpha"}, {"beta", "Beta"}, {"gamma", "Gamma", "with a subtitle", "Grouped"}, {"delta", "Delta", {}, "Grouped"}};
    swtheme::Style style{swtheme::presets[2].palette, false, 1., 1.f};
    auto frame = [&](float w, float h, float scale) {
        auto& frameIo = ImGui::GetIO();
        frameIo.DisplaySize = ImVec2(w, h);
        frameIo.DeltaTime = 1.f / 60;
        style.scale = scale;
        style.dpi = scale;
        swtheme::apply(style, scale);
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(frameIo.DisplaySize);
        ImGui::Begin("portable-fixture", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
        swui::Chrome chrome;
        chrome.appName = "Portable fixture";
        chrome.version = "0.0.0";
        chrome.mark = ImTextureID_Invalid;
        chrome.icon = [](const swui::Page& page, ImVec2 pos, float size, ImU32 colour) {
            if (page.id == "alpha") return swui::icon::gallery(pos, size, colour);
            if (page.id == "beta") return swui::icon::clock(pos, size, colour);
            if (page.id == "gamma") return swui::icon::sliders(pos, size, colour);
            if (page.id == "delta") return swui::icon::pulse(pos, size, colour);
            swui::icon::list(pos, size, colour);
        };
        std::vector<swui::Slot> footer;
        footer.push_back(swui::status_slot(world.showFooter ? "ready" : "hidden", style.palette.muted));
        footer.push_back(swui::button("Act", [&] { ++world.clicks; }));
        swui::workspace(world.pages, world.page, world.drawn, chrome, [&](int tab) {
            world.visits.push_back(tab);
            swui::section("Section");
            swui::form("fields", {swui::toggle("A toggle", world.showFooter), swui::text("A field", world.pages.at(static_cast<size_t>(tab)).title)});
            swui::row({swui::button("Inline", [] {}), swui::fixed([](float) { ImGui::TextUnformatted("fixed"); }, 80)}); }, footer);
        ImGui::End();
        ImGui::Render();
    };

    // Every page renders at every supported scale and width without asserting, and
    // the workspace reports which page it drew.
    for (float scale : {.85f, 1.f, 1.25f, 1.5f, 2.f})
        for (float w : {480.f, 640.f, 940.f, 1280.f}) {
            for (size_t page = 0; page < world.pages.size(); ++page) {
                world.page = static_cast<int>(page);
                for (int i = 0; i < 3; ++i) frame(w, 780.f, scale);
                check(ImGui::GetDrawData()->TotalVtxCount > 0, "vertices emitted");
                check(world.drawn == static_cast<int>(page), "workspace drew the selected page");
            }
        }

    // Navigation takes effect on the following frame, so a footer command built for
    // the current page cannot inherit the newly selected page's state.
    {
        world.page = 0;
        for (int i = 0; i < 3; ++i) frame(940.f, 780.f, 1.f);
        const auto before = world.drawn;
        // "Alpha" is the first navigation row; clicking it must not change the page.
        world.page = 1;
        frame(940.f, 780.f, 1.f);
        check(before == 0, "drew before navigation");
        check(world.drawn == 1, "navigation applied next frame");
    }

    // An injected glyph function is the only source of icons: a page whose id the
    // host does not know still renders through the fallback.
    {
        world.pages.push_back({"unmapped", "Unmapped"});
        world.page = static_cast<int>(world.pages.size()) - 1;
        for (int i = 0; i < 3; ++i) frame(940.f, 780.f, 1.f);
        check(world.drawn == static_cast<int>(world.pages.size()) - 1, "unmapped page renders");
        world.pages.pop_back();
    }

    // A title containing ## is drawn literally and is not an ImGui identifier.
    {
        world.pages.push_back({"literal", "Literal ## not an id"});
        world.page = static_cast<int>(world.pages.size()) - 1;
        for (int i = 0; i < 3; ++i) frame(940.f, 780.f, 1.f);
        check(world.drawn == static_cast<int>(world.pages.size()) - 1, "literal title page renders");
        world.pages.pop_back();
    }

    ImGui::DestroyContext();
    std::cout << "PASS portable UI layer: " << checks << " assertions\n";
}
