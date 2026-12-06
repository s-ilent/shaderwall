#include "graph_inputs_policy.h"
#include <iostream>
#include <limits>
static unsigned checks = 0;
static void expect(bool ok) {
    if (!ok) throw std::runtime_error("Graph input assertion " + std::to_string(checks + 1));
    ++checks;
}
int main() {
    using namespace swparam;
    Schema s;
    for (unsigned i = 0; i < 16; ++i) declaration(s, "param", "float p" + std::to_string(i) + " .5 0 1 \"P\"");
    declaration(s, "cursor", "");
    for (unsigned i = 0; i < 16; ++i) {
        auto name = "swSlot" + std::to_string(i);
        expect(packed_field(s, parameterSlot, name, i * 16));
        expect(packed_field(s, parameterSlot, "sw_parameters_" + name, i * 16));
        expect(!packed_field(s, parameterSlot, name, ((i + 1) % 16) * 16));
    }
    expect(!packed_field(s, parameterSlot, "swSlot16", 256));
    expect(!packed_field(s, parameterSlot, "xswSlot0", 0));
    expect(!packed_field(s, parameterSlot, "swSlot0", 4));
    expect(!packed_field({}, parameterSlot, "swSlot0", 0));
    expect(packed_field(s, cursorSlot, "sw_cursor_swCursorSlot", 0));
    expect(packed_field(s, cursorSlot, "swCursorSlot", 0));
    expect(!packed_field(s, cursorSlot, "swCursorSlot", 16));
    expect(!packed_field({}, cursorSlot, "swCursorSlot", 0));
    expect(!packed_field(s, 2, "swSlot0", 0));
    auto c = pass_cursor({6, 1, 1, 15}, 8, 4, 2, 2);
    expect(c.x == 1.5f && c.y == .5f && c.valid == 1 && c.buttons == 7);
    c = pass_cursor({6, 1, 1, 1}, 8, 4, 8, 4);
    expect(c.x == 6 && c.y == 1 && c.buttons == 1);
    c = pass_cursor({6, 1, 1, 0}, 8, 4, 1, 1);
    expect(c.x == .75f && c.y == .25f && c.valid);
    for (Cursor invalid : {Cursor{}, Cursor{8, 1, 1, 1}, Cursor{1, 4, 1, 1}, Cursor{-1, 1, 1, 1}, Cursor{1, -1, 1, 1}, Cursor{std::numeric_limits<float>::quiet_NaN(), 1, 1, 1}, Cursor{1, std::numeric_limits<float>::infinity(), 1, 1}, Cursor{1, 1, 2, 1}}) {
        auto v = pass_cursor(invalid, 8, 4, 2, 2);
        expect(!v.valid && !v.buttons && v.x == 0 && v.y == 0);
    }
    for (unsigned i = 0; i < 4; ++i) {
        unsigned dims[] = {8, 4, 2, 2};
        dims[i] = 0;
        expect(!pass_cursor({1, 1, 1, 1}, dims[0], dims[1], dims[2], dims[3]).valid);
    }
    c = pass_cursor({std::nextafter(8.f, 0.f), std::nextafter(4.f, 0.f), 1, 0}, 8, 4, 16384, 3);
    expect(c.valid && c.x < 16384 && c.y < 3);
    std::cout << checks << " graph input policy assertions passed\n";
}
