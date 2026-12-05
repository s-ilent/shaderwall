#include "cursor_policy.h"
#include <cassert>
#include <iostream>
#include <limits>
int main() {
    using namespace swparam;
    unsigned assertions = 0;
    auto test = [&](bool value) { if (!value) throw std::runtime_error("Cursor test failed: " + std::to_string(assertions + 1)); ++assertions; };
    unsigned reads = 0;
    auto read = [&] { ++reads; return PointerSample{-100, 100, 15, true}; };
    PointerCycle cycle;
    test(!cycle.get(false, read).valid && reads == 0);
    auto a = cycle.get(true, read);
    test(a.valid && reads == 1);
    test(!cycle.get(false, read).valid && reads == 1);
    auto b = cycle.get(true, read);
    test(b.x == a.x && b.y == a.y && reads == 1);
    auto c = monitor_cursor(b, -200, 0, 0, 200, 100, 100);
    test(c.valid && c.x == 50.25f && c.y == 49.75f && c.buttons == 7);
    test(!monitor_cursor(b, 0, 0, 200, 200, 100, 100).valid);
    test(!monitor_cursor({}, -200, 0, 0, 200, 100, 100).valid);
    test(!monitor_cursor(b, -200, 0, -200, 200, 100, 100).valid);
    test(!monitor_cursor(b, -200, 0, 0, 200, 0, 100).valid);
    test(PointerCycle{}.get(true, read).valid && reads == 2);
    PointerCycle failed;
    auto fail = [&] { ++reads; return PointerSample{}; };
    test(!failed.get(true, fail).valid && reads == 3);
    test(!failed.get(true, read).valid && reads == 3);
    auto local = [&](float x, float y, bool hover = true) { return preview_cursor_at(x, y, -100, 10, 640, 360, 320, 180, 15, hover); };
    auto center = local(220, 190);
    test(center.valid && center.x == 160 && center.y == 90 && center.buttons == 7);
    test(!local(220, 190, false).valid);
    test(!local(-101, 190).valid);
    test(!local(540, 190).valid);
    test(!local(220, 9).valid);
    test(!local(220, 370).valid);
    test(local(-100, 10).valid && local(-100, 10).y < 180 && local(-100, 10).y > 179);
    test(local(539.99f, 369.99f).valid && local(539.99f, 369.99f).x < 320 && local(539.99f, 369.99f).y > 0);
    test(!local(std::numeric_limits<float>::quiet_NaN(), 190).valid);
    test(!local(220, std::numeric_limits<float>::infinity()).valid);
    test(!preview_cursor_at(1, 1, 0, 0, 0, 1, 320, 180, 0, true).valid);
    test(!preview_cursor_at(1, 1, 0, 0, 1, 1, 0, 180, 0, true).valid);
    std::cout << "Cursor policy: " << assertions << " assertions passed\n";
}
