#include "../src/d3d12_graph_layout.h"
#include <array>
#include <iostream>
#include <cstdlib>
#include <set>
using namespace sw12;
static unsigned checks = 0;
static void expect(bool ok) {
    ++checks;
    if (!ok) {
        std::cerr << "Graph layout assertion " << checks << " failed\n";
        std::exit(1);
    }
}
int main() {
    std::array<unsigned char, GraphLayout::bytes> mem{};
    std::set<size_t> offsets;
    for (unsigned f = 0; f < 2; ++f)
        for (unsigned p = 0; p < 5; ++p)
            for (unsigned b = 0; b < 6; ++b) {
                auto offset = GraphLayout::offset(f, p, b);
                expect(offset % 256 == 0 && offset + 256 <= mem.size());
                expect(offsets.insert(offset).second);
                unsigned char marker = static_cast<unsigned char>(1 + f * 30 + p * 6 + b);
                GraphLayout::write(mem.data(), f, p, b, &marker, 1);
            }
    for (size_t i = 0; i < 60; ++i) {
        expect(mem[i * 256] == i + 1);
        for (unsigned j = 1; j < 256; ++j) expect(mem[i * 256 + j] == 0);
    }
    std::array<unsigned char, 256> full{};
    full.fill(0xff);
    GraphLayout::write(mem.data(), 1, 4, 3, full.data(), full.size());
    GraphLayout::write(mem.data(), 1, 4, 3, nullptr, 0);
    for (unsigned i = 0; i < 256; ++i) expect(mem[GraphLayout::offset(1, 4, 3) + i] == 0);
    auto invalid = [&](unsigned f, unsigned p, unsigned b, const void* src, size_t n) {bool rejected=false;try{GraphLayout::write(mem.data(),f,p,b,src,n);}catch(const std::runtime_error&){rejected=true;}expect(rejected); };
    invalid(2, 0, 0, full.data(), 1);
    invalid(0, 5, 0, full.data(), 1);
    invalid(0, 0, 6, full.data(), 1);
    invalid(0, 0, 0, nullptr, 1);
    invalid(0, 0, 0, full.data(), 257);
    for (unsigned w = 1; w <= 16384; w *= 2)
        for (unsigned h = 1; h <= 16384; h *= 2) {
            unsigned levels = mip_count(w, h, true);
            expect(levels >= 1 && levels <= 15);
            expect((std::max(w, h) >> (levels - 1)) == 1);
            expect(mip_count(w, h, false) == 1);
            std::set<unsigned> subs;
            for (unsigned s = 0; s < 6; ++s)
                for (unsigned m = 0; m < levels; ++m) expect(subs.insert(subresource(m, s, levels)).second);
            expect(subs.size() == 6 * levels);
        }
    expect(mip_count(3, 5, true) == 3);
    expect(mip_count(1, 7, true) == 3);
    GraphBudget budget;
    budget.add(3, 5, 4, 1, true);
    expect(budget.used == (15 + 2 + 1) * 4);
    budget.add(4, 4, 4, 6, true);
    expect(budget.used == 72 + (16 + 4 + 1) * 4 * 6);
    GraphBudget max;
    max.add(8192, 4096, 16, 1, false);
    expect(max.used == GraphBudget::limit);
    bool rejected = false;
    try {
        max.add(1, 1, 1, 1, false);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    expect(rejected && max.used == GraphBudget::limit);
    rejected = false;
    try {
        max.add(0, 1, 1, 1, false);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    expect(rejected);
    GraphBudget over;
    rejected = false;
    try {
        over.add(16384, 16384, 16, 6, true);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    expect(rejected && over.used == 0);
    std::cout << "D3D12 graph layout PASS (" << checks << " assertions)\n";
}
