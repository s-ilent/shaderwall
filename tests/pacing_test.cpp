#include "pacing.h"
#include <cassert>
#include <iostream>
int main() {
    using namespace std::chrono;
    auto t = Clock::time_point{};
    auto p = milliseconds(50);
    assert(next_frame(t, t + milliseconds(2), p) == t + p);
    assert(next_frame(t, t + milliseconds(120), p) == t + milliseconds(120));
    assert(wait_ms(t + microseconds(100), t) == 1);
    assert(wait_ms(t, t + p) == 0);
    assert(wait_ms(t + seconds(2), t) == 1000);
    std::cout << "5 pacing assertions passed\n";
}
