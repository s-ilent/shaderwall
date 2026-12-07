#include "d3d12_root11_policy.h"
#include <iostream>
#include <stdexcept>
using namespace sw12;
static void expect(bool value) {
    if (!value) throw std::runtime_error("Root 1.1 policy mismatch");
}
int main() {
    for (unsigned bits = 0; bits < 8; ++bits)
        expect(use_root11(bits & 1, bits & 2, bits & 4) == (bits == 7));
    expect(wallpaper_cbv_policy() == RootData::WhileExecuting);
    auto a = wallpaper_range_policy(WallpaperRoot::Single, false);
    expect(!a.descriptorsVolatile && a.data == RootData::WhileExecuting);
    auto b = wallpaper_range_policy(WallpaperRoot::Graph, false);
    expect(b.descriptorsVolatile && b.data == RootData::Volatile);
    auto c = wallpaper_range_policy(WallpaperRoot::Graph, true);
    expect(!c.descriptorsVolatile && c.data == RootData::None);
    std::cout << "PASS: 12 capability and root data policy checks\n";
}
