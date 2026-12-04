#include "metrics.h"
#include <cassert>
#include <iostream>
int main() {
    Series a;
    assert(std::isnan(a.mean()));
    assert(a.json().find("null") != std::string::npos);
    a.add(na());
    assert(a.v.empty());
    for (double x : {4., 1., 3., 2.}) a.add(x);
    assert(a.mean() == 2.5);
    assert(a.quantile(.5) == 2.5);
    assert(a.quantile(0) == 1);
    assert(a.quantile(1) == 4);
    assert(std::abs(a.sd() - std::sqrt(5. / 3)) < 1e-10);
    assert(std::abs(a.quantile(.95) - 3.85) < 1e-10);
    assert(delta(10, 9, 12) == -2);
    assert(std::isnan(delta(na(), 9, 12)));
    auto p = plan(20, .5, false, 3);
    assert(p.size() == 15);
    assert(p[0].kind == "idle" && p[1].kind == "solid" && p[3].kind == "shader" && p[4].kind == "idle");
    assert(p[5].repeat == 1);
    auto s = plan(20, .5, true, 1);
    assert(s.size() == 60);
    assert(s.back().fps == 60 && s.back().scale == 1 && s.back().config == 11);
    assert(csvnum(na()).empty());
    auto r = plan(20, .5, false, 1, true);
    assert(r.size() == 7 && r[5].kind == "resident" && r[6].kind == "idle");
    std::cout << "18 metric/phase assertions passed\n";
}
