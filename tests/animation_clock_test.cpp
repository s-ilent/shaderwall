// Portable policy checks for the shared animation timing.
//
// These assert the properties the artwork depends on, not the arithmetic in
// isolation: phase continuity across a rate edit, an independent secondary
// clock, frame-rate independent smoothing, and a transition that terminates.
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include "animation_clock.h"

namespace {
unsigned checks = 0;
void expect(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string("Animation policy: ") + what);
    ++checks;
}
bool near(double a, double b, double tolerance = 1e-9) { return std::fabs(a - b) <= tolerance; }
} // namespace

int main() {
    try {
        // A constant rate integrates to rate * time.
        {
            swanim::Clock c;
            const double dt = 1.0 / 60.0;
            for (int i = 0; i < 60; ++i) c.advance(dt, 1.0);
            expect(near(c.time(), 1.0, 1e-6), "constant rate does not integrate to elapsed time");
            expect(near(c.wall(), 1.0, 1e-6), "wall clock does not track elapsed time");
        }

        // Baseline equivalence: a rate of one reproduces the plain accumulator,
        // so an opt-in shader can still match `iTime * 1`.
        {
            swanim::Clock c;
            double plain = 0;
            const double dt = 0.016;
            for (int i = 0; i < 100; ++i) {
                c.advance(dt, 1.0);
                plain += dt;
            }
            expect(near(c.time(), plain, 1e-9), "rate of one diverged from the baseline accumulator");
        }

        // Editing the rate must not move the phase. This is the whole point:
        // `iTime * drift` jumps here, an integrated clock does not.
        {
            swanim::Clock c;
            for (int i = 0; i < 120; ++i) c.advance(1.0 / 60.0, 0.4);
            const double before = c.time();
            swanim::RateBinding rate;
            expect(rate.set(0.9), "rate binding rejected a usable rate");
            expect(near(c.time(), before, 1e-12), "editing the rate moved the accumulated phase");
            c.advance(1.0 / 60.0, rate.rate);
            // The step uses the new rate but starts from the old phase.
            expect(near(c.time(), before + (1.0 / 60.0) * 0.9, 1e-12), "phase after a rate edit is not continuous");
        }

        // Zero rate holds the phase while the secondary clock keeps running, so
        // a still artwork keeps twinkling.
        {
            swanim::Clock c;
            for (int i = 0; i < 60; ++i) c.advance(1.0 / 60.0, 0.5);
            const double held = c.time();
            for (int i = 0; i < 60; ++i) c.advance(1.0 / 60.0, 0.0);
            expect(near(c.time(), held, 1e-12), "zero rate advanced the drift phase");
            expect(c.wall() > 1.9, "zero rate stopped the independent secondary clock");
        }

        // A paused host resumes without a phase jump, and a stall cannot
        // teleport the artwork.
        {
            swanim::Clock c;
            c.advance(0.016, 1.0);
            const double phase = c.time();
            expect(!c.advance(1.0e6, 1.0), "an absurd interval was accepted");
            expect(near(c.time(), phase, 0), "a rejected interval advanced the phase");
            expect(!c.advance(-0.5, 1.0), "a negative interval was accepted");
            expect(!c.advance(0.016, -1.0), "a negative rate was accepted");
            expect(!c.advance(0.016, std::numeric_limits<double>::quiet_NaN()), "a non-finite rate was accepted");
            expect(!c.advance(std::numeric_limits<double>::infinity(), 1.0), "an infinite interval was accepted");
            expect(near(c.time(), phase, 0), "rejected updates still moved the phase");
        }

        // Two instances are independent: a preview and a monitor must not share
        // an accumulator.
        {
            swanim::Clock a, b;
            a.advance(1.0, 1.0);
            b.advance(0.5, 2.0);
            expect(near(a.time(), 1.0) && near(b.time(), 1.0), "independent instances share state");
            a.advance(1.0, 1.0);
            expect(near(a.time(), 2.0) && near(b.time(), 1.0), "advancing one instance moved another");
        }

        // Smoothing is frame-rate independent: one second in one step and one
        // second in sixty steps reach the same place.
        {
            swanim::SmoothedCursor coarse, fine;
            coarse.advance(1, 0, 1.0, true);
            fine.advance(1, 0, 1.0, true); // both seed
            coarse.advance(0, 0, 1.0, true);
            for (int i = 0; i < 60; ++i) fine.advance(0, 0, 1.0 / 60.0, true);
            expect(near(coarse.x, fine.x, 1e-9), "cursor smoothing depends on the frame rate");
        }

        // Releasing the pointer eases to centre through the same rule instead of
        // snapping there.
        {
            swanim::SmoothedCursor c;
            c.advance(0.5, 0.25, 1.0, true);
            c.advance(0.5, 0.25, 1.0, true);
            const double before = c.x;
            c.advance(0, 0, 1.0 / 60.0, false);
            expect(c.x < before && c.x > 0, "cursor release snapped instead of easing to centre");
            for (int i = 0; i < 600; ++i) c.advance(0, 0, 1.0 / 60.0, false);
            expect(near(c.x, 0, 1e-4) && near(c.y, 0, 1e-4), "smoothed cursor never reached centre");
        }

        // A transition converges and then terminates exactly on the target.
        {
            double v = 0;
            for (int i = 0; i < 600 && !swanim::converging(v, 1.0); ++i) v = swanim::approach(v, 1.0, 1.0 / 60.0);
            expect(v == 1.0, "parameter transition did not terminate on the target");
            expect(swanim::approach(0.9998, 1.0, 1.0 / 60.0) == 1.0, "epsilon snap did not fire");
        }

        std::cout << checks << " animation policy assertions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
