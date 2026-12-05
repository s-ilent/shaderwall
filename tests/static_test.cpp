#include "static_policy.h"
#include <cassert>
#include <iostream>
#include <array>
int main() {
    using namespace swstatic;
    unsigned n = 0;
    auto ok = [&](bool value) {assert(value);++n; };
    ok(immutable_range(0, 0, 12));
    ok(immutable_range(0, 4, 4));
    ok(!immutable_range(0, 0, 16));
    ok(!immutable_range(0, 12, 4));
    ok(!immutable_range(0, 16, 4));
    ok(!immutable_range(0, 20, 4));
    ok(!immutable_range(0, 24, 8));
    ok(!immutable_range(0, 0, 0));
    ok(!immutable_range(0, 0xffffffffu, 4));
    ok(!immutable_range(0, 8, 0xffffffffu));
    ok(!immutable_range(1, 0, 16));
    ok(!immutable_range(2, 0, 16));
    ok(immutable_range(2, 16, 64));
    ok(!immutable_range(2, 12, 8));
    ok(!immutable_range(2, 76, 8));
    ok(!immutable_range(3, 0, 4));
    ok(immutable_range(7, 0, 32));
    ok(!immutable_range(7, 28, 8));
    ok(!immutable_range(7, 0, 0));
    ok(history_edge(0, 0));
    ok(history_edge(0, 3));
    ok(!history_edge(3, 0));
    ok(!history_edge(4, 3));
    std::array<unsigned char, 60> dxbc{};
    std::memcpy(dxbc.data(), "DXBC", 4);
    dxbc[24] = 60;
    dxbc[28] = 1;
    dxbc[32] = 36;
    std::memcpy(dxbc.data() + 36, "RDEF", 4);
    dxbc[40] = 16;
    ok(has_rdef(dxbc.data(), dxbc.size()));
    ok(!has_rdef(nullptr, 0));
    ok(!has_rdef(dxbc.data(), 59));
    dxbc[36] = 'X';
    ok(!has_rdef(dxbc.data(), dxbc.size()));
    dxbc[36] = 'R';
    dxbc[32] = 250;
    ok(!has_rdef(dxbc.data(), dxbc.size()));
    dxbc[32] = 36;
    dxbc[40] = 17;
    ok(!has_rdef(dxbc.data(), dxbc.size()));
    dxbc[40] = 16;
    dxbc[28] = 255;
    ok(!has_rdef(dxbc.data(), dxbc.size()));
    Latch s;
    ok(s.needs_frame());
    s.loaded(true);
    ok(s.needs_frame()); // no latch until a successful presentation
    ok(s.needs_frame());
    s.presented_ok();
    ok(!s.needs_frame());
    ok(s.needs_frame(true));
    // failed reload must not call loaded(); still resident. A successful reload re-arms.
    ok(!s.needs_frame());
    s.loaded(true);
    ok(s.needs_frame());
    s.presented_ok();
    ok(!s.needs_frame());
    s.loaded(false);
    ok(s.needs_frame());
    s.presented_ok();
    ok(s.needs_frame());
    Latch other;
    other.loaded(true);
    ok(other.needs_frame());
    ok(s.needs_frame());
    other.presented_ok();
    ok(!other.needs_frame());
    ok(s.needs_frame());
    std::cout << "PASS " << n << " static policy assertions\n";
}
