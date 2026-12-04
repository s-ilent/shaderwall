#pragma once
#include <vector>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <limits>
#include <string>
#include <sstream>
#include <iomanip>
#include <locale>
inline double na() { return std::numeric_limits<double>::quiet_NaN(); }
inline std::string number(double x) {
    if (!std::isfinite(x)) return "null";
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << std::setprecision(10) << x;
    return s.str();
}
inline std::string csvnum(double x) { return std::isfinite(x) ? number(x) : ""; }
struct Series {
    std::vector<double> v;
    void add(double x) {
        if (std::isfinite(x)) v.push_back(x);
    }
    double mean() const { return v.empty() ? na() : std::accumulate(v.begin(), v.end(), 0.0) / v.size(); }
    double sd() const {
        if (v.size() < 2) return na();
        double m = mean(), s = 0;
        for (double x : v) s += (x - m) * (x - m);
        return std::sqrt(s / (v.size() - 1));
    }
    double quantile(double p) const {
        if (v.empty()) return na();
        auto a = v;
        std::sort(a.begin(), a.end());
        double i = std::clamp(p, 0., 1.) * (a.size() - 1);
        auto j = static_cast<size_t>(i);
        return a[j] + (a[std::min(j + 1, a.size() - 1)] - a[j]) * (i - j);
    }
    std::string json() const { return "{\"n\":" + std::to_string(v.size()) + ",\"mean\":" + number(mean()) + ",\"sd\":" + number(sd()) + ",\"p50\":" + number(quantile(.5)) + ",\"p95\":" + number(quantile(.95)) + ",\"p99\":" + number(quantile(.99)) + "}"; }
};
struct BoardSample {
    double watts = na(), gpu = na(), mem = na(), graphics = na(), memory = na(), pstate = na();
};
struct PhaseSpec {
    std::string kind;
    double fps, scale;
    int repeat, config;
};
inline std::vector<PhaseSpec> plan(double fps, double scale, bool sweep, int repeat, bool resident = false) {
    std::vector<PhaseSpec> p;
    int config = 0;
    auto add = [&](double f, double s) {for(int r=0;r<repeat;++r){for(const char* k:{"idle","solid","idle","shader","idle"})p.push_back({k,f,s,r,config});if(resident){p.push_back({"resident",f,s,r,config});p.push_back({"idle",f,s,r,config});}}++config; };
    if (sweep) {
        for (double s : {.25, .5, 1.})
            for (double f : {10., 20., 30., 60.}) add(f, s);
    } else
        add(fps, scale);
    return p;
}
// Bracketed baseline; negative deltas are retained, not clipped.
inline double delta(double before, double active, double after) { return active - (before + after) * .5; }
