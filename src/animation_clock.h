#pragma once
// Reusable per-instance animation timing for authored artwork.
//
// `iTime` is a baseline every shader understands, so its meaning cannot change.
// Some artwork needs two further things that a single accumulated scalar cannot
// express:
//
//   * A rate the user can edit while the animation keeps running. Multiplying
//     the baseline accumulates phase at a constant rate, so editing the rate
//     makes the animation jump to a different position in its cycle. An
//     integrated clock instead accumulates `rate * dt`, so the phase is
//     continuous across a rate change.
//
//   * A secondary animation, such as a star shimmer, that advances on wall
//     time and must not speed up when the artwork's drift rate changes.
//
// Both are opt-in. A shader that declares neither sees exactly the baseline
// value, which keeps every existing shader's appearance unchanged.
#include <cmath>
#include <cstdint>

namespace swanim {
inline constexpr double maxRate = 1024.0;
inline constexpr double maxStepSeconds = 1.0;

// One integrated accumulator. Advancing by the elapsed interval is what makes a
// rate change continuous; the caller supplies the interval and the rate in
// effect for it.
struct Clock {
    double phase = 0;
    // Wall time since the instance started, advanced independently of `phase`.
    // Secondary animations read this so they keep their own cadence.
    double elapsed = 0;
    bool started = false;

    static bool usable(double value) { return std::isfinite(value) && value >= 0 && value <= maxRate; }

    // Advance by one frame. A non-finite, negative or absurd interval is ignored
    // rather than poisoning the accumulator: a paused or stalled host must not
    // teleport the artwork when it resumes.
    bool advance(double dt, double rate) {
        if (!std::isfinite(dt) || dt < 0 || dt > maxStepSeconds) return false;
        if (!usable(rate)) return false;
        phase += dt * rate;
        elapsed += dt;
        started = true;
        return true;
    }
    // Resume without counting the time spent paused. `elapsed` keeps running
    // because it is wall time, but `phase` must not jump.
    void restart() { started = true; }
    double time() const { return phase; }
    double wall() const { return elapsed; }
};

// A rate edit changes future advance only; the accumulated phase is untouched,
// which is what makes the change continuous rather than a seek.
struct RateBinding {
    double rate = 1;
    bool set(double next) {
        if (!Clock::usable(next)) return false;
        rate = next;
        return true;
    }
};

// Time-based cursor smoothing for artwork that eases toward the pointer.
// `1 - exp(-k * dt)` is frame-rate independent: the same wall time produces the
// same approach regardless of how the interval was subdivided.
inline constexpr double cursorSmoothingRate = 3.5;
inline double cursor_alpha(double dt, double k = cursorSmoothingRate) {
    if (!std::isfinite(dt) || dt <= 0) return 0;
    if (!std::isfinite(k) || k <= 0) return 1;
    return 1.0 - std::exp(-k * dt);
}
// Ease a smoothed position toward a target. The return to centre uses the same
// rule, so releasing the pointer is not a discontinuity.
struct SmoothedCursor {
    double x = 0, y = 0;
    bool seeded = false;
    void reset() {
        x = y = 0;
        seeded = false;
    }
    // `valid` false means the pointer left the surface: ease back to centre.
    void advance(double targetX, double targetY, double dt, bool valid) {
        const double tx = valid ? targetX : 0, ty = valid ? targetY : 0;
        if (!seeded) {
            // The first sample snaps, so a shader does not sweep in from origin
            // when it appears under a stationary pointer.
            x = tx;
            y = ty;
            seeded = true;
            return;
        }
        const double a = cursor_alpha(dt);
        x += (tx - x) * a;
        y += (ty - y) * a;
    }
};

// Smoothly move a parameter value toward a target. Used for preset transitions,
// with the convergence epsilon the author specified.
inline constexpr double transitionRate = 7.0;
inline constexpr double transitionEpsilon = 0.0005;
inline double approach(double current, double target, double dt) {
    const double n = cursor_alpha(dt, transitionRate);
    const double next = current + (target - current) * n;
    // Snap once the remaining distance is below the tolerance so a transition
    // actually terminates instead of asymptotically approaching forever.
    if (std::fabs(target - next) <= transitionEpsilon) return target;
    return next;
}
inline bool converging(double current, double target) { return std::fabs(target - current) <= transitionEpsilon; }

// What an artwork opted into. Every field defaults to the baseline behaviour, so
// a shader that declares nothing is unchanged in appearance, cadence and ABI.
struct OptIn {
    // iTime carries an integrated phase instead of a plain accumulator, so a
    // parameter that scales the rate can change without a phase jump.
    bool integratedTime = false;
    // A second uniform carries wall time, for a secondary animation that must
    // not be affected by the primary rate.
    bool independentTime = false;
    // Cursor input is eased toward the pointer instead of snapping.
    bool smoothedCursor = false;
    // The artwork reads a logical reference size rather than the render extent.
    bool referenceSize = false;
    bool any() const { return integratedTime || independentTime || smoothedCursor || referenceSize; }
};

// The parameter that scales the integrated phase, so the host can advance by
// rate * dt. The artwork's own drift control is the rate; it keeps its range,
// presets and profile behaviour and is not reinterpreted.
inline constexpr const char* rateKey = "drift";
inline constexpr const char* referenceKey = "reference_size";
// The uniforms an opt-in shader gains. They live in their own register so the
// baseline b0 block and every existing shader are untouched; a shader that does
// not declare an opt-in never receives this header at all. `iAnimTime` is the
// integrated phase and `iAnimElapsed` the independent wall clock, so declaring
// either one binds the block once.
inline constexpr const char* timeDeclaration = "cbuffer SWAnimation : register(b5) { float iAnimTime; float iAnimElapsed; float2 _animPad; };\n";
// True when the shader needs that block.
inline bool declares_time(const OptIn& o) { return o.integratedTime || o.independentTime; }
} // namespace swanim
