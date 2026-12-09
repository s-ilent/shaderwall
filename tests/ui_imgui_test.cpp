// Real Dear ImGui, no desktop/window/backend dependencies. Exercise the same
// workspace, gallery, command bar, fields and display controls as the editor.
#include "theme_model.h"
#include "ui/ui_icons.h"
#include "ui/ui_workspace.h"
#include "display_controls.h"
#include "gallery_model.h"
#include "ui/ui_gallery.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <array>
#include <cmath>
#include <cstdlib>
namespace {
struct Texture {
    int width = 0, height = 0;
    std::vector<unsigned char> rgba;
};
struct Raster {
    std::map<ImTextureID, Texture> textures;
    ImTextureID next = 1000;
    void upload(ImDrawData* data) {
        if (!data->Textures) return;
        for (auto* t : *data->Textures) {
            if (t->Status == ImTextureStatus_WantDestroy) {
                textures.erase(t->GetTexID());
                t->SetTexID(ImTextureID_Invalid);
                t->SetStatus(ImTextureStatus_Destroyed);
                continue;
            }
            if (t->Status != ImTextureStatus_WantCreate && t->Status != ImTextureStatus_WantUpdates) continue;
            if (t->Status == ImTextureStatus_WantCreate) t->SetTexID(next++);
            auto& tex = textures[t->GetTexID()];
            tex.width = t->Width;
            tex.height = t->Height;
            tex.rgba.resize(size_t(tex.width) * tex.height * 4);
            for (size_t i = 0; i < size_t(tex.width) * tex.height; ++i) {
                if (t->BytesPerPixel == 4)
                    std::memcpy(tex.rgba.data() + i * 4, t->Pixels + i * 4, 4);
                else {
                    auto* p = tex.rgba.data() + i * 4;
                    p[0] = p[1] = p[2] = 255;
                    p[3] = t->Pixels[i];
                }
            }
            t->SetStatus(ImTextureStatus_OK);
        }
    }
    static float edge(ImVec2 a, ImVec2 b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); }
    static float channel(ImU32 c, int i) { return float((c >> (8 * i)) & 255u) / 255.f; }
    static std::array<float, 4> sample(const Texture& t, float u, float v) {
        float x = std::clamp(u * t.width - .5f, 0.f, float(t.width - 1)), y = std::clamp(v * t.height - .5f, 0.f, float(t.height - 1));
        int x0 = int(x), y0 = int(y), x1 = std::min(x0 + 1, t.width - 1), y1 = std::min(y0 + 1, t.height - 1);
        float a = x - x0, b = y - y0;
        std::array<float, 4> result{};
        for (int i = 0; i < 4; ++i) {
            auto p = [&](int X, int Y) { return float(t.rgba[(size_t(Y) * t.width + X) * 4 + i]) / 255.f; };
            result[i] = (p(x0, y0) * (1 - a) + p(x1, y0) * a) * (1 - b) + (p(x0, y1) * (1 - a) + p(x1, y1) * a) * b;
        }
        return result;
    }
    void export_ppm(const char* filename, ImDrawData* data) {
        upload(data);
        int width = int(data->DisplaySize.x), height = int(data->DisplaySize.y);
        std::vector<unsigned char> rgb(size_t(width) * height * 3, 24);
        for (auto* list : data->CmdLists)
            for (const auto& cmd : list->CmdBuffer) {
                if (cmd.UserCallback) continue;
                const auto& tex = textures.at(cmd.GetTexID());
                int l = std::max(0, int(std::floor(cmd.ClipRect.x))), r = std::min(width, int(std::ceil(cmd.ClipRect.z))), t = std::max(0, int(std::floor(cmd.ClipRect.y))), b = std::min(height, int(std::ceil(cmd.ClipRect.w)));
                for (unsigned j = 0; j + 2 < cmd.ElemCount; j += 3) {
                    const auto& v0 = list->VtxBuffer[cmd.VtxOffset + list->IdxBuffer[cmd.IdxOffset + j]];
                    const auto& v1 = list->VtxBuffer[cmd.VtxOffset + list->IdxBuffer[cmd.IdxOffset + j + 1]];
                    const auto& v2 = list->VtxBuffer[cmd.VtxOffset + list->IdxBuffer[cmd.IdxOffset + j + 2]];
                    float area = edge(v0.pos, v1.pos, v2.pos.x, v2.pos.y);
                    if (std::abs(area) < .0001f) continue;
                    int x0 = std::max(l, int(std::floor(std::min({v0.pos.x, v1.pos.x, v2.pos.x})))), x1 = std::min(r, int(std::ceil(std::max({v0.pos.x, v1.pos.x, v2.pos.x}))));
                    int y0 = std::max(t, int(std::floor(std::min({v0.pos.y, v1.pos.y, v2.pos.y})))), y1 = std::min(b, int(std::ceil(std::max({v0.pos.y, v1.pos.y, v2.pos.y}))));
                    for (int y = y0; y < y1; ++y)
                        for (int x = x0; x < x1; ++x) {
                            float a = edge(v1.pos, v2.pos, x + .5f, y + .5f) / area, bb = edge(v2.pos, v0.pos, x + .5f, y + .5f) / area, c = 1 - a - bb;
                            if (a < 0 || bb < 0 || c < 0) continue;
                            auto color = sample(tex, a * v0.uv.x + bb * v1.uv.x + c * v2.uv.x, a * v0.uv.y + bb * v1.uv.y + c * v2.uv.y);
                            for (int i = 0; i < 4; ++i) color[i] *= a * channel(v0.col, i) + bb * channel(v1.col, i) + c * channel(v2.col, i);
                            auto* dst = rgb.data() + (size_t(y) * width + x) * 3;
                            for (int i = 0; i < 3; ++i) dst[i] = static_cast<unsigned char>(std::clamp(std::lround(color[i] * color[3] * 255 + dst[i] * (1 - color[3])), 0l, 255l));
                        }
                }
            }
        std::ofstream out(filename, std::ios::binary);
        out << "P6\n"
            << width << ' ' << height << "\n255\n";
        out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
        if (!out) throw std::runtime_error("Cannot export UI fixture");
    }
    void thumbnails() {
        const std::array<std::array<float, 3>, 6> colors{{{.18f, .67f, .59f}, {.57f, .34f, .79f}, {.19f, .42f, .88f}, {.85f, .41f, .13f}, {.84f, .24f, .55f}, {.42f, .54f, .69f}}};
        for (int i = 0; i < 6; ++i) {
            Texture t;
            t.width = 320;
            t.height = 180;
            t.rgba.resize(320 * 180 * 4);
            for (int y = 0; y < 180; ++y)
                for (int x = 0; x < 320; ++x) {
                    float u = x / 320.f, v = y / 180.f;
                    float wave = std::sin(u * 8 + std::sin(v * 8 + i) * 2 + i);
                    float d = std::abs(v - .52f + .22f * wave);
                    float intensity = .12f + .8f * std::exp(-d * d * (i == 5 ? 9.f : 40.f));
                    intensity *= .65f + .35f * std::sin(u * 3 + v * 5 + i) * std::sin(u * 3 + v * 5 + i);
                    auto* p = t.rgba.data() + (y * 320 + x) * 4;
                    for (int c = 0; c < 3; ++c) p[c] = static_cast<unsigned char>(std::clamp(colors[i][c] * intensity * 255 + 8, 0.f, 255.f));
                    p[3] = 255;
                }
            textures.emplace(ImTextureID(i + 1), std::move(t));
        }
    }
};
struct Fixture {
    Raster raster;
    swtheme::Preferences prefs;
    swsettings::Settings settings;
    int selected = 1, last = -1, choice = 0, mode = 0;
    std::string filter;
    std::vector<swlibrary::Entry> entries;
    int apply = 0, refresh = 0, import = 0;
    bool testControl = true;
    double numericProbe = .375;
    ImVec2 applyPos{}, checkPos{}, numericMin{}, numericMax{}, literalPos{};
    int literalClicks = 0;
    std::array<int, 2> displayChoice{};
    int saverChoice = 0;
    std::string pickerFilter;
    std::array<ImVec2, 6> cards{};
    Fixture() {
        raster.thumbnails();
        const char* names[]{"Aurora Drift", "Caustic Folds", "Tokyo Rain", "Basalt Flow", "Neon Prism", "Quiet Gradient"};
        for (int i = 0; i < 6; ++i) entries.push_back({std::to_string(i), i % 2 ? "wallpaper.swp" : "wallpaper.hlsl", names[i], i % 2 == 0});
        settings.hdr = true;
        settings.gpuBudget = 50;
    }
    void frame(float w, float h, float dpi) {
        auto& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(w, h);
        io.DeltaTime = 1.f / 60;
        swtheme::apply({swtheme::palette(prefs, false), prefs.compact, prefs.scale, dpi}, dpi);
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("fixture", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
        auto palette = swtheme::palette(prefs, false);
        auto action = swui::button("Apply", [&] { ++apply; }, true, &palette);
        auto original = action.draw;
        action.draw = [&](float width) {original(width);auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();applyPos=ImVec2((a.x+b.x)*.5f,(a.y+b.y)*.5f); };
        std::vector<swui::Page> pages{{"general", "General"}, {"dell", "Dell S3225QC", {}, "Displays"}, {"spectrum", "Spectrum ES07D03 ## long literal monitor title", {}, "Displays"}, {"library", "Library"}, {"screensaver", "Screensaver"}, {"appearance", "Appearance", {}, "Settings"}, {"diagnostics", "Diagnostics", {}, "Settings"}};
        swui::Chrome chrome;
        chrome.appName = "UI component test";
        chrome.version = "1.2.3";
        chrome.icon = [](const swui::Page& page, ImVec2 pos, float size, ImU32 color) { if (page.group == "Displays") return swui::icon::monitor(pos, size, color); swui::icon::list(pos, size, color); };
        swui::workspace(pages, selected, last, chrome, [&](int tab) {
            if (tab == 0) {
                auto numeric = swui::range("Numeric probe", numericProbe, .1, 1, 100, "%.1f");
                auto drawNumeric = numeric.draw;
                numeric.draw = [&](float width) {
                    drawNumeric(width);
                    numericMin = ImGui::GetItemRectMin();
                    numericMax = ImGui::GetItemRectMax();
                };
                swui::form("numeric-probe", {numeric});
                if (swui::navigation_item({"literal-test", "Long literal ## display name", {}, "Displays"}, false, chrome)) ++literalClicks;
                auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
                literalPos = ImVec2((lo.x + hi.x) * .5f, (lo.y + hi.y) * .5f);
                swui::section("Application");
                swui::form("startup", {{"Start at sign-in", [](float) { bool enabled = true; ImGui::BeginDisabled(); ImGui::Checkbox("##value", &enabled); ImGui::EndDisabled(); }, "Automatically start ShaderWall when you sign in to Windows."}});
                swui::form("general", {swui::toggle("Pause during games and GPU workloads", settings.pauseGpu), swui::toggle("Pause during fullscreen applications", settings.pauseFullscreen), swui::text("Additional applications", settings.pauseApps, "Optional")});
                return;
            }
            if (tab == 3) {
                swui::split("library-browser", [&] {
                    static constexpr const char* modes[] = {"All modes", "SDR", "HDR"};
                    swgallery::toolbar(filter, mode, modes, 3, [&] { ++refresh; }, [&] { ++import; }, {.placeholder = "Search wallpapers"});
                    // One view list for this frame: indices are positions into it, so a
                    // second temporary would be a different (and shorter-lived) list.
                    const auto views = swgallery::views_of(entries);
                    auto indices = swgallery::filtered(views, filter, mode == 0 ? std::string{} : mode == 2 ? "hdr" : "sdr");
                    choice = swgallery::grid_view(views, indices, choice, palette, [&](const auto& e) {
                        auto i = static_cast<size_t>(std::stoi(e.key));
                        auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                        cards.at(i) = ImVec2((a.x + b.x) * .5f, (a.y + b.y) * .5f);
                        return swgallery::Image{static_cast<ImTextureID>(i + 1), true};
                    }); }, [&] {
                    ImGui::TextUnformatted(entries[static_cast<size_t>(choice)].title.c_str());
                    const float width = std::max(1.f, ImGui::GetContentRegionAvail().x);
                    swgallery::thumbnail_view(ImVec2(width, width * 9.f / 16.f), palette, [&] { return swgallery::Image{static_cast<ImTextureID>(choice + 1), true}; });
                    swui::row({swui::button("Preview", [] {})}); });
                return;
            }
            if (tab != 1 && tab != 2 && tab != 4) return;
            int& assigned = tab == 4 ? saverChoice : displayChoice.at(static_cast<size_t>(tab - 1));
            ImGui::TextDisabled("3840 x 2160  |  Rendering");
            swui::section("Wallpapers");
            swgallery::thumbnail_view(ImVec2(swui::dp(80), swui::dp(45)), palette, [&] { return swgallery::Image{static_cast<ImTextureID>(assigned + 1), true}; });
            ImGui::SameLine();
            ImGui::TextWrapped("%s", entries[static_cast<size_t>(assigned)].title.c_str());
            swui::row({swui::button("Browse file...", [] {}), swui::button("Use built-in", [] {})});
            if (testControl) swui::form("event-test", {{"Test toggle", [&](float) {
                                                            ImGui::Checkbox("##value", &settings.pauseGpu);
                                                            auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                                                            checkPos = ImVec2((a.x + b.x) * .5f, (a.y + b.y) * .5f);
                                                        }}});
            const auto pickerViews = swgallery::views_of(entries);
            assigned = swgallery::picker(pickerViews, pickerFilter, assigned, palette, [&](const auto& e) {
                const auto i = static_cast<size_t>(std::stoi(e.key));
                const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                cards.at(i) = ImVec2((a.x + b.x) * .5f, (a.y + b.y) * .5f);
                return swgallery::Image{static_cast<ImTextureID>(i + 1), true};
            });
            swui::section("Rendering");
            // Identity is semantic, not textual. Two controls may show the same
            // translated word and must still be separate widgets, while one control
            // must keep its identity when only the text changes. That second property
            // is what preserves focus and the edit buffer when the language changes
            // mid-edit, because ImGui keys both on the widget id.
            {
                const swui::Label english{"Apply", "cmd.apply"};
                const swui::Label german{"Anwenden", "cmd.apply"};
                const swui::Label second{"Apply", "cmd.apply-secondary"};
                ImGui::PushID(english.id);
                const ImGuiID first = ImGui::GetID("##value");
                ImGui::PopID();
                ImGui::PushID(german.id);
                const ImGuiID translated = ImGui::GetID("##value");
                ImGui::PopID();
                ImGui::PushID(second.id);
                const ImGuiID other = ImGui::GetID("##value");
                ImGui::PopID();
                assert(first == translated);
                assert(first != other);
                // The command convention puts the id after ###, so the drawn text is
                // free to change without moving the widget.
                assert(swui::identified(english) == "Apply###cmd.apply");
                assert(swui::identified(german) == "Anwenden###cmd.apply");
                assert(swui::identified(english) != swui::identified(second));
                // A field being typed into keeps its identity when the label changes
                // with the language. ImGui keys focus and the edit buffer on this id,
                // so an unchanged id is exactly what stops a switch from stealing the
                // caret or discarding what was typed.
                // The id ImGui keys focus and the edit buffer on must not contain
                // the visible text. Three hashes reset the hash to the id, which is
                // the contract every translatable label here relies on.
                ImGui::PushID("edit");
                const ImGuiID englishLabel = ImGui::GetID("Name###edit.name");
                const ImGuiID germanLabel = ImGui::GetID("Nom###edit.name");
                const ImGuiID otherField = ImGui::GetID("Name###edit.other");
                ImGui::PopID();
                // A language change moves the visible text and nothing else, which is
                // what keeps focus, the caret and the typed buffer where they were.
                assert(englishLabel == germanLabel);
                // The same text in a different field stays a different field.
                assert(englishLabel != otherField);
            }
            swui::display_controls(settings);
        },
            {swui::status_slot("Unsaved changes - live update available", palette.warning), swui::button("Details", [] {}), swui::button("Reload", [] {}), action});
        ImGui::End();
        ImGui::Render();
        raster.upload(ImGui::GetDrawData());
    }
};
}
int main(int argc, char** argv) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    // Optional installed fonts are not redistributed. The default font path is
    // intentionally portable and used by Windows validation as well.
    if (const char* font = std::getenv("SWUI_FONT")) io.FontDefault = io.Fonts->AddFontFromFileTTF(font, 14);
    if (const char* font = std::getenv("SWUI_SEMIBOLD")) swtheme::semiboldFont = io.Fonts->AddFontFromFileTTF(font, 14);
    Fixture f;
    unsigned checks = 0;
    auto check = [&](bool ok) {if(!ok)throw std::runtime_error("UI assertion "+std::to_string(checks+1));++checks; };
    for (float scale : {.85f, 1.f, 1.25f, 1.5f, 2.f})
        for (float w : {480.f, 640.f, 940.f, 1280.f}) {
            for (int i = 0; i < 3; ++i) f.frame(w, 780, scale);
            check(ImGui::GetDrawData()->TotalVtxCount > 0);
            check(f.selected == 1);
            check(f.applyPos.x >= 0 && f.applyPos.x < w && f.applyPos.y > 0 && f.applyPos.y < 780);
        }
    for (int i = 0; i < 3; ++i) f.frame(940, 780, 1);
    check(f.apply == 0);
    auto& events = ImGui::GetIO();
    events.AddMousePosEvent(f.applyPos.x, f.applyPos.y);
    events.AddMouseButtonEvent(0, true);
    f.frame(940, 780, 1);
    events.AddMouseButtonEvent(0, false);
    f.frame(940, 780, 1);
    check(f.apply == 1);
    auto prev = f.settings.pauseGpu;
    events.AddMousePosEvent(f.checkPos.x, f.checkPos.y);
    events.AddMouseButtonEvent(0, true);
    f.frame(940, 780, 1);
    events.AddMouseButtonEvent(0, false);
    f.frame(940, 780, 1);
    check(f.settings.pauseGpu != prev);
    check(f.cards[2].x > 0 && f.cards[2].y > 0 && f.cards[2].x < 940 && f.cards[2].y < 780);
    events.AddMousePosEvent(f.cards[2].x, f.cards[2].y);
    events.AddMouseButtonEvent(0, true);
    f.frame(940, 780, 1);
    events.AddMouseButtonEvent(0, false);
    f.frame(940, 780, 1);
    check(f.selected == 1 && f.last == 1 && f.displayChoice[0] == 2 && f.displayChoice[1] == 0 && f.saverChoice == 0 && f.choice == 0);
    f.selected = 4;
    for (int i = 0; i < 4; ++i) f.frame(940, 780, 1);
    events.AddMousePosEvent(f.cards[1].x, f.cards[1].y);
    events.AddMouseButtonEvent(0, true);
    f.frame(940, 780, 1);
    events.AddMouseButtonEvent(0, false);
    f.frame(940, 780, 1);
    check(f.selected == 4 && f.last == 4 && f.saverChoice == 1 && f.displayChoice[0] == 2 && f.displayChoice[1] == 0);
    f.selected = 3;
    for (int i = 0; i < 4; ++i) f.frame(940, 780, 1);
    check(f.last == 3 && f.choice == 0 && f.displayChoice[0] == 2 && f.saverChoice == 1);
    check(f.cards[2].x > 0 && f.cards[2].y > 0 && f.cards[2].x < 940 && f.cards[2].y < 780);
    events.AddMousePosEvent(f.cards[2].x, f.cards[2].y);
    events.AddMouseButtonEvent(0, true);
    f.frame(940, 780, 1);
    events.AddMouseButtonEvent(0, false);
    f.frame(940, 780, 1);
    check(f.choice == 2);
    f.choice = 0;
    f.selected = 0;
    for (int i = 0; i < 4; ++i) f.frame(940, 780, 1);
    check(f.selected == 0 && f.last == 0);
    check(f.numericProbe == .375);
    check(f.numericMax.x > f.numericMin.x && f.numericMax.y > f.numericMin.y);
    events.AddMousePosEvent(f.numericMin.x + (f.numericMax.x - f.numericMin.x) * .60f, (f.numericMin.y + f.numericMax.y) * .5f);
    events.AddMouseButtonEvent(0, true);
    f.frame(940, 780, 1);
    events.AddMouseButtonEvent(0, false);
    f.frame(940, 780, 1);
    check(f.numericProbe > .375 && f.numericProbe <= 1);
    events.AddMousePosEvent(f.literalPos.x, f.literalPos.y);
    events.AddMouseButtonEvent(0, true);
    f.frame(940, 780, 1);
    events.AddMouseButtonEvent(0, false);
    f.frame(940, 780, 1);
    check(f.literalClicks == 1 && f.selected == 0);
    f.selected = 1;
    for (int i = 0; i < 4; ++i) f.frame(940, 780, 1);
    check(f.selected == 1 && f.last == 1);
    events.AddMousePosEvent(-1000, -1000);
    f.frame(940, 780, 1);
    f.testControl = false;
    for (const char* theme : {"graphite", "light", "tokyo-night", "catppuccin", "spectrum"}) {
        f.prefs.theme = theme;
        for (bool compact : {false, true}) {
            f.prefs.compact = compact;
            for (int page : {0, 1, 2, 3, 4}) {
                f.selected = page;
                for (int i = 0; i < 3; ++i) f.frame(940, 780, 1.25f);
                check(f.last == page && ImGui::GetDrawData()->TotalVtxCount > 0);
                check(f.applyPos.x >= 0 && f.applyPos.x < 940 && f.applyPos.y > 0 && f.applyPos.y < 780);
            }
        }
    }
    f.prefs = swtheme::Preferences{};
    f.selected = 1;
    for (int i = 0; i < 3; ++i) f.frame(940, 780, 1);
    // Keyboard navigation, positively: Tab moves focus through the interface and
    // Enter activates what is focused. A headless context has no window manager, so
    // focus is seeded with SetWindowFocus; the input path is the real one.
    {
        f.selected = 0;
        ImGui::SetWindowFocus("fixture");
        for (int i = 0; i < 3; ++i) f.frame(940, 780, 1);

        // Activation works: an arrow key enters navigation, and Enter runs the
        // focused command. The footer button is the first focusable item.
        f.apply = 0;
        ImGui::SetWindowFocus("fixture");
        f.frame(940, 780, 1);
        const int applyBefore = f.apply;
        events.AddKeyEvent(ImGuiKey_DownArrow, true);
        f.frame(940, 780, 1);
        events.AddKeyEvent(ImGuiKey_DownArrow, false);
        f.frame(940, 780, 1);
        events.AddKeyEvent(ImGuiKey_Enter, true);
        f.frame(940, 780, 1);
        events.AddKeyEvent(ImGuiKey_Enter, false);
        f.frame(940, 780, 1);
        check(f.apply > applyBefore);

        // A page in the middle of the list is reached by keyboard alone.
        f.selected = 0;
        for (int i = 0; i < 3; ++i) f.frame(940, 780, 1);
        int reached = 0;
        for (int step = 0; step < 12 && reached < 4; ++step) {
            events.AddKeyEvent(ImGuiKey_Tab, true);
            f.frame(940, 780, 1);
            events.AddKeyEvent(ImGuiKey_Tab, false);
            f.frame(940, 780, 1);
            events.AddKeyEvent(ImGuiKey_Enter, true);
            f.frame(940, 780, 1);
            events.AddKeyEvent(ImGuiKey_Enter, false);
            f.frame(940, 780, 1);
            if (f.selected > reached) reached = f.selected;
        }
        check(reached >= 4);
        check(f.last == f.selected);

        // Traversal wraps, so the interface is fully reachable from any start.
        f.selected = 0;
        for (int i = 0; i < 3; ++i) f.frame(940, 780, 1);
        bool wrapped = false;
        int previous = f.selected;
        for (int step = 0; step < 24 && !wrapped; ++step) {
            events.AddKeyEvent(ImGuiKey_Tab, true);
            f.frame(940, 780, 1);
            events.AddKeyEvent(ImGuiKey_Tab, false);
            f.frame(940, 780, 1);
            events.AddKeyEvent(ImGuiKey_Enter, true);
            f.frame(940, 780, 1);
            events.AddKeyEvent(ImGuiKey_Enter, false);
            f.frame(940, 780, 1);
            if (f.selected < previous) wrapped = true;
            previous = f.selected;
        }
        check(wrapped);

        // Focus must be visible whenever navigation is in use, so a reader who
        // tabs into a page can see where they are without pressing an arrow key.
        check(ImGui::GetIO().ConfigNavCursorVisibleAlways);

        // And a page must still draw after keyboard navigation.
        check(ImGui::GetDrawData()->TotalVtxCount > 0);
    }
    if (argc > 1) f.raster.export_ppm(argv[1], ImGui::GetDrawData());
    if (argc > 2) {
        for (int i = 0; i < 3; ++i) f.frame(640, 680, 1.25f);
        f.raster.export_ppm(argv[2], ImGui::GetDrawData());
    }
    swtheme::semiboldFont = nullptr;
    ImGui::DestroyContext();
    std::cout << "PASS real ImGui workspace: " << checks << " assertions\n";
}
