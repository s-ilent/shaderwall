#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>
#include <utility>
#include <cstddef>
namespace swocclusion {
struct Rect {
    int64_t left, top, right, bottom;
};
inline bool valid(Rect r) { return r.left < r.right && r.top < r.bottom; }
inline Rect intersect(Rect a, Rect b) { return {std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom)}; }
// Exact union of clipped rectangles, not a sum of potentially overlapping areas.
inline double fraction(Rect area, const std::vector<Rect>& windows) {
    if (!valid(area)) return 0;
    std::vector<Rect> clipped;
    std::vector<int64_t> xs;
    clipped.reserve(windows.size());
    xs.reserve(windows.size() * 2);
    for (auto r : windows) {
        r = intersect(area, r);
        if (valid(r)) {
            if (r.left == area.left && r.top == area.top && r.right == area.right && r.bottom == area.bottom) return 1;
            clipped.push_back(r);
            xs.push_back(r.left);
            xs.push_back(r.right);
        }
    }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    double covered = 0;
    std::vector<std::pair<int64_t, int64_t>> ys;
    ys.reserve(clipped.size());
    for (size_t i = 1; i < xs.size(); ++i) {
        ys.clear();
        for (auto r : clipped)
            if (r.left <= xs[i - 1] && r.right >= xs[i]) ys.emplace_back(r.top, r.bottom);
        std::sort(ys.begin(), ys.end());
        double height = 0;
        int64_t end = area.top;
        for (auto y : ys) {
            if (y.second > end) {
                height += double(y.second) - double(std::max(end, y.first));
                end = y.second;
            }
        }
        covered += (double(xs[i]) - double(xs[i - 1])) * height;
    }
    return std::clamp(covered / ((double(area.right) - double(area.left)) * (double(area.bottom) - double(area.top))), 0., 1.);
}
// Pause at 99% of the work area; resume below that same threshold. Taskbars are
// not included in the work area. Avoid treating a small visible strip as hidden.
inline bool hidden(Rect area, const std::vector<Rect>& windows) { return fraction(area, windows) >= .99; }
}
