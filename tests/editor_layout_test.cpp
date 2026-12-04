#include "editor_layout.h"
#include <cassert>
#include <iostream>
int main() {
    unsigned n = 0;
    auto check = [&](bool ok) {assert(ok);++n; };
    for (float scale : {.85f, 1.f, 1.25f, 1.5f, 2.f, 3.f})
        for (float width : {480.f, 640.f, 900.f, 1200.f, 1920.f})
            for (float height : {300.f, 500.f, 780.f, 1000.f}) {
                const float frame = 28 * scale, gap = 9 * scale;
                auto l = swlayout::workspace(width, height, scale, frame, frame, gap);
                check(l.navWidth == 128 * scale);
                check(l.bodyHeight >= 1);
                check(l.footerHeight == 2 * frame + 3 * gap + 1);
                check(l.sidebar == (width >= 620 * scale && height - l.footerHeight >= 180 * scale));
                float used = l.bodyHeight + l.footerHeight + (l.sidebar ? 0 : frame + gap);
                if (height > l.footerHeight + (l.sidebar ? 0 : frame + gap) + 1) check(used <= height + .01f);
                check(swlayout::chart_height(16 * scale) >= 64);
                check(swlayout::chart_height(16 * scale) >= 16 * scale * 6.5f);
            }
    auto normal = swlayout::workspace(900, 700, 1, 28, 28, 9);
    check(normal.sidebar);
    check(normal.footerHeight < 90);
    check(normal.bodyHeight > 600);
    std::cout << "PASS editor layout: " << n << " assertions\n";
}
