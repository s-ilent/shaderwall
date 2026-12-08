#include "playback_policy.h"
#include <cstdlib>
#include <iostream>
#include <set>
using namespace std::chrono_literals;
using namespace swplayback;
static int checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::cerr << "Failure at line " << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while (false)
int main() {
    const auto t = Clock::time_point{};
    Policy p({10s, 20s, 30s}, Order::Sequential, 42, 0);
    CHECK(!p.poll(t, true));
    CHECK(p.deadline() == t + 10s);
    CHECK(!p.poll(t + 9s, true));
    CHECK(p.poll(t + 10s, true) == 1);
    CHECK(p.active() == 0);
    CHECK(!p.deadline());
    CHECK(!p.poll(t + 50s, true));
    p.complete(1, true, t + 50s);
    CHECK(p.active() == 1);
    CHECK(!p.poll(t + 69s, true));
    CHECK(p.poll(t + 70s, true) == 2);
    p.complete(2, false, t + 70s);
    CHECK(p.active() == 1);
    CHECK(p.poll(t + 70s, true) == 0);
    p.complete(0, false, t + 70s);
    CHECK(!p.poll(t + 70s, true));
    CHECK(!p.deadline());
    p.next();
    CHECK(p.poll(t + 71s, true) == 2);
    p.complete(2, true, t + 71s);
    CHECK(p.active() == 2);
    CHECK(p.poll(t + 101s, true) == 0);

    Policy paused({10s, 10s}, Order::Sequential, 3, 0);
    CHECK(!paused.poll(t, true));
    CHECK(!paused.poll(t + 4s, true));
    CHECK(!paused.poll(t + 4s, false));
    CHECK(!paused.deadline());
    CHECK(!paused.poll(t + 100h, false));
    CHECK(!paused.poll(t + 100h, true));
    CHECK(paused.deadline() == t + 100h + 6s);
    CHECK(paused.poll(t + 100h + 6s, true) == 1);
    paused.complete(1, true, t + 100h + 6s);
    CHECK(!paused.poll(t + 200h, false));
    paused.next();
    CHECK(!paused.poll(t + 200h, false));
    CHECK(paused.poll(t + 200h, true) == 0);

    Policy one({1s}, Order::Shuffle, 1, 0);
    CHECK(!one.poll(t, true));
    CHECK(!one.deadline());
    CHECK(!one.poll(t + 100s, true));
    one.next();
    CHECK(!one.poll(t + 100s, true));
    Policy empty({}, Order::Sequential, 0);
    CHECK(!empty.poll(t, true));
    CHECK(!empty.deadline());

    for (unsigned seed = 0; seed < 100; ++seed) {
        Policy shuffle({1s, 1s, 1s, 1s}, Order::Shuffle, seed, 0);
        shuffle.poll(t, true);
        auto last = size_t{0};
        std::set<size_t> round{0};
        for (int i = 1; i <= 15; ++i) {
            auto item = shuffle.poll(t + i * 1s, true);
            CHECK(item && *item != last);
            CHECK(round.insert(*item).second);
            shuffle.complete(*item, true, t + i * 1s);
            last = *item;
            if (round.size() == 4) round.clear();
        }
    }
    Policy initial({2s, 3s}, Order::Sequential, 0);
    CHECK(!initial.active());
    CHECK(initial.poll(t, true) == 0);
    initial.complete(0, false, t);
    CHECK(initial.poll(t, true) == 1);
    initial.complete(1, true, t);
    CHECK(!initial.deadline()); // only alternative failed
    initial.next();
    CHECK(initial.poll(t + 1s, true) == 0);
    initial.complete(0, true, t + 1s);
    CHECK(initial.deadline() == t + 3s);
    Policy late({2s, 3s}, Order::Sequential, 0, 0);
    Policy independent({7s, 8s}, Order::Sequential, 0, 0);
    late.poll(t, true);
    independent.poll(t, true);
    CHECK(late.poll(t + 1h, true) == 1);
    CHECK(!independent.poll(t + 6s, true));
    late.complete(1, true, t + 1h);
    CHECK(!late.poll(t + 1h, true));
    CHECK(late.deadline() == t + 1h + 3s);
    CHECK(independent.poll(t + 7s, true) == 1);
    bool rejected = false;
    try { Policy bad({0s}, Order::Sequential, 0); } catch (const std::invalid_argument&) { rejected = true; }
    CHECK(rejected);
    rejected = false;
    try { initial.complete(1, true, t); } catch (const std::logic_error&) { rejected = true; }
    CHECK(rejected);
    std::cout << "Playback policy: " << checks << " assertions passed\n";
}
