#include "ui_layout.h"
#include <cassert>
#include <iostream>
#include <random>
int main() {
    unsigned checks = 0;
    auto check = [&](bool b) {assert(b);++checks; };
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
