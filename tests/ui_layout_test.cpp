#include "ui/ui_layout.h"
#include "editor_scope.h"
#include "utf8_path.h"
#include "session_log_model.h"
#include "preview_hover.h"
#include <cassert>
#include <iostream>
#include <random>
int main() {
    unsigned checks = 0;
    auto check = [&](bool b) {assert(b);++checks; };
    {
        using Clock = std::chrono::steady_clock;
        using Ms = std::chrono::milliseconds;
        swpreview::HoverDelay hover;
        const auto t = Clock::time_point{};
        auto frame = [&](unsigned id, int ms) {
            hover.begin_frame();
            const bool result = id && hover.offer(id, t + Ms(ms));
            check(!hover.offer(0, t + Ms(ms)));
            if (id) check(!hover.offer(id + 1, t + Ms(ms)));
            hover.end_frame();
            return result;
        };
        check(!frame(1, 0));
        check(!frame(1, 499));
        check(frame(1, 500));
        check(frame(1, 15000));
        check(!frame(2, 15001));
        check(!frame(2, 15500));
        check(frame(2, 15501));
        check(!frame(0, 15502) && !hover.target());
        check(!frame(2, 20000));
        check(frame(2, 20500));
        check(!frame(2, 20400));
        hover.clear();
        check(!hover.target());
        check(!frame(2, 30000));
    }
    {
        const auto checkTail = [&](const std::string& bytes, bool truncated, const std::string& expected) {
            const auto tail = swlog::tail(bytes, truncated);
            check(tail.truncated == truncated);
            check(tail.text == expected);
        };
        checkTail("", false, "");
        checkTail("first\r\nsecond\r\n", false, "first\nsecond\n");
        checkTail("\nfirst\nsecond\n", true, "first\nsecond\n");
        checkTail("partial\nnext\n", true, "next\n");
        checkTail("xlong line", true, "long line");
        checkTail("xlong line\n", true, "long line\n");
        checkTail(std::string("a\0\x01\tb\n", 6), false, "a??\tb\n");
        checkTail("\n", true, "");
        checkTail("", true, "");
        for (std::size_t n = 1; n <= 128; ++n) {
            const auto text = std::string(n, 'x') + "\nlast entry\r\n";
            checkTail(text, true, "last entry\n");
            checkTail("\n" + text, true, std::string(n, 'x') + "\nlast entry\n");
        }
        const auto longLine = std::string(swlog::maxBytes, 'x');
        checkTail("x" + longLine, true, longLine);
        checkTail("\n" + longLine, true, longLine);
    }
    {
        using namespace swscope;
        Notices n;
        auto& status = n.active.text;
        auto& error = n.active.error;
        status = "desktop";
        error = true;
        n.active.detail = "desktop detail";
        // Routing is by scope, which is the enumeration value; the host decides
        // which page maps to which scope.
        check(slot(Scope::Desktop) == 0 && slot(Scope::Diagnostics) == 4);
        check(editable(Scope::Desktop) && editable(Scope::Screensaver) && editable(Scope::Appearance));
        check(!editable(Scope::Library) && !editable(Scope::Diagnostics));
        {
            Notices::Guard library(n, Scope::Library);
            check(status.empty() && !error && n.active.detail.empty());
            status = "library";
            {
                Notices::Guard theme(n, Scope::Appearance);
                status = "appearance";
                error = true;
                n.active.detail = "appearance detail";
            }
            check(status == "library" && !error);
        }
        check(status == "desktop" && error && n.active.detail == "desktop detail");
        n.select(Scope::Appearance);
        check(status == "appearance" && error && n.active.detail == "appearance detail");
        n.select(Scope::Library);
        check(status == "library" && !error);
        n.select(Scope::Desktop);
        check(status == "desktop" && error);
        for (auto scope : {Scope::Desktop, Scope::Screensaver, Scope::Appearance, Scope::Library, Scope::Diagnostics})
            for (unsigned mask = 0; mask < 64; ++mask) {
                const bool modified = mask & 1, available = mask & 2, fresh = mask & 4, repair = mask & 8, restart = mask & 16, failed = mask & 32;
                const bool settings = scope == Scope::Desktop || scope == Scope::Screensaver || scope == Scope::Appearance;
                const auto result = footer(scope, swscope::Notice{"message", "detail", failed}, modified, available, fresh, repair, restart);
                check(result.controls == settings);
                check(result.apply == (settings && available && (modified || fresh || repair)));
                check(result.revert == (settings && modified));
                // A rejected document names its own file: the screensaver
                // sentence must not stand in for a profile or appearance repair.
                const char* repairText = scope == Scope::Screensaver ? "The saved screensaver settings are invalid. Apply to replace them."
                    : scope == Scope::Appearance                     ? "The saved appearance settings are invalid. Apply to replace them."
                                                                     : "The saved wallpaper settings are invalid. Apply to replace them.";
                check(result.text == (failed || !settings ? "message" : repair ? repairText
                                             : modified                        ? (restart ? swscope::restart_text() : "Unsaved changes")
                                             : fresh                           ? "Apply to create the profile."
                                                                               : "message"));
            }
        // The caller may supply its own wording, and that sentence must still be
        // there when the footer reads it. The shape that broke during the C++23
        // migration was a restart sentence built from a temporary, so it is
        // exercised here rather than left to inspection.
        {
            const std::string restartSentence = swscope::restart_text();
            const swui::FooterWords words{"Unsaved", restartSentence.c_str(), "Create", "Repair"};
            const auto supplied = footer(Scope::Desktop, swscope::Notice{}, true, true, false, false, true, &words);
            check(supplied.text == restartSentence);
            check(supplied.text == swscope::restart_text());
            const auto byDefault = footer(Scope::Desktop, swscope::Notice{}, true, true, false, false, true);
            check(byDefault.text == swscope::restart_text());
            const auto plain = footer(Scope::Desktop, swscope::Notice{}, true, true, false, false, false);
            check(plain.text == "Unsaved changes");
        }
        check(std::string(discard_message(Scope::Desktop)) == "Discard unsaved desktop wallpaper settings?");
        check(std::string(discard_message(Scope::Screensaver)) == "Discard unsaved screensaver settings?");
        check(std::string(discard_message(Scope::Appearance)) == "Discard unsaved appearance settings?");
    }
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> size(1, 300), weight(0, 2);
    for (unsigned k = 0; k < 2000; ++k) {
        float width = size(rng) * 3, gap = size(rng) * .03f;
        std::vector<swui::Item> items;
        for (unsigned j = 0; j < k % 12 + 1; ++j) {
            float m = size(rng);
            items.push_back({m, m + size(rng), weight(rng)});
        }
        auto p = swui::flow(width, gap, items);
        check(p.size() == items.size());
        for (size_t i = 0; i < p.size(); ++i) {
            check(p[i].width > 0);
            check(p[i].x >= 0 && p[i].x + p[i].width <= width + .01f);
            if (i && p[i].line == p[i - 1].line) check(p[i].x >= p[i - 1].x + p[i - 1].width + gap - .001f);
            if (i && p[i].line != p[i - 1].line) check(p[i].line == p[i - 1].line + 1 && p[i].x == 0);
        }
    }
    {
        // Density is published by the style adapter and read by widgets that
        // measure themselves. A compact layout must be smaller, not just tighter.
        const auto comfortable = swui::metrics(false);
        const auto compact = swui::metrics(true);
        check(compact.font < comfortable.font);
        check(compact.heading < comfortable.heading);
        check(compact.thumbnail < comfortable.thumbnail);
        check(compact.fieldMin < comfortable.fieldMin);
        check(compact.rowGap < comfortable.rowGap);
        check(compact.radius < comfortable.radius);
        swui::compact_density() = true;
        check(swui::metrics().font == compact.font);
        check(swui::metrics().thumbnail == compact.thumbnail);
        swui::compact_density() = false;
        check(swui::metrics().font == comfortable.font);
    }
    for (float s : {.85f, 1.f, 1.25f, 1.5f, 2.f, 3.f})
        for (float w : {1.f, 80.f, 160.f, 280.f, 500.f, 940.f, 1400.f}) {
            auto l = swui::form_layout(w, 200 * s, s, swui::metrics(false));
            const auto numeric = swui::numeric_layout(w, 8 * s, s);
            check(numeric.number > 0 && numeric.number <= w);
            check(numeric.slider >= 0);
            if (numeric.slider > 0) {
                check(std::abs(numeric.number - 88 * s) < .01f);
                check(std::abs(numeric.number + numeric.slider + 8 * s - w) < .01f);
            } else
                check(numeric.number == w);
            const auto sidebar = swui::sidebar_width(w, s);
            check(sidebar >= 1 && sidebar <= w);
            if (w >= 80) check(sidebar <= w * .36f + .01f && sidebar <= 232 * s + .01f);
            const auto nav = swui::navigation_row(sidebar, s);
            check(nav.textWidth >= 0 && nav.textX >= nav.padding);
            check(nav.textX + nav.textWidth + nav.padding <= sidebar + .01f);
            check(nav.icon == 0 || nav.textX >= nav.padding + nav.icon);
            for (float h : {40.f, 160.f, 320.f, 780.f, 1200.f}) {
                auto split = swui::split_layout(w, h, 8 * s, 6 * s, s);
                check(split.horizontal == (w >= 620 * s));
                check(split.main >= 1 && split.detail >= 1);
                const float available = split.horizontal ? w - 8 * s : h - 6 * s;
                check(std::abs(split.main + split.detail - std::max(2.f, available)) < .01f);
            }
            check(l.field > 0 && l.field <= w + .01f);
            if (!l.stacked) check(l.label + l.field + swui::metrics(false).gap * s <= w + .01f);
        }
    std::cout << "PASS constraint layout: " << checks << " assertions\n";
}
