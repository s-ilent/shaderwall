#include "../src/d3d12_dirty_upload.h"
#include <algorithm>
#include <iostream>
#include <random>
#include <stdexcept>
using namespace sw12;
static unsigned checks = 0;
static void expect(bool b) {
    ++checks;
    if (!b) throw std::runtime_error("Dirty upload invariant");
}
template <class Fn>
static void rejects(Fn f) {
    bool caught = false;
    try {
        f();
    } catch (const std::runtime_error&) {
        caught = true;
    }
    expect(caught);
}
int main() {
    // Exact write size, shrinking, zero length and first-use tail clearing.
    UploadShadow<256> block;
    std::array<unsigned char, 256> a{}, data{};
    a.fill(0xc7);
    data.fill(0x5a);
    expect(block.write(a.data(), data.data(), 256) == 256);
    expect(block.write(a.data(), data.data(), 256) == 0);
    expect(block.write(a.data(), data.data(), 12) == 256);
    expect(std::all_of(a.begin() + 12, a.end(), [](auto x) { return x == 0; }));
    expect(block.write(a.data(), nullptr, 0) == 12);
    expect(block.write(a.data(), nullptr, 0) == 0);
    block.invalidate();
    a.fill(0xff);
    expect(block.write(a.data(), nullptr, 0) == 256);
    expect(std::all_of(a.begin(), a.end(), [](auto x) { return x == 0; }));
    rejects([&] { block.write(a.data(), nullptr, 1); });
    rejects([&] { block.write(a.data(), data.data(), 257); });
    rejects([&] { block.write(nullptr, data.data(), 1); });
    // Compare every byte of the upload allocation, including untouched padding.
    NativeUploads native(true, true);
    std::array<unsigned char, NativeLayout::bytes> nr{}, nd{};
    std::array<unsigned char, 32> frame{}, display{};
    std::array<unsigned char, 16> date{}, cursor{};
    std::array<unsigned char, 256> params{};
    std::mt19937 rng(0x51a7);
    auto mutate = [&](auto& b) { b[rng() % b.size()] = static_cast<unsigned char>(rng()); };
    auto native_write = [&](unsigned slot, std::size_t n) {
        NativeLayout::write(nr.data(), slot, frame.data(), date.data(), params.data(), n, cursor.data(), display.data());
        native.write(nd.data(), slot, frame.data(), date.data(), params.data(), n, cursor.data(), display.data());
        expect(nr == nd);
    };
    for (unsigned i = 0; i < 20000; ++i) {
        if (i % 2 == 0) mutate(frame);
        if (i % 31 == 0) mutate(display);
        if (i % 59 == 0) mutate(date);
        if (i % 11 == 0) mutate(cursor);
        if (i % 17 == 0) mutate(params);
        const auto n = i % 3 == 0 ? 0u : i % 7 == 0 ? 256u
                                                    : 48u;
        native_write(rng() % 2, n);
    }
    expect(native.traffic.skipped > 0 && native.traffic.written < native.traffic.baseline);
    // Simulate switch to reference mode then back, and reallocation at the same address.
    native.configure(false, true);
    mutate(params);
    native_write(0, 256);
    native.configure(true, true);
    native_write(0, 0);
    nd.fill(0);
    nr.fill(0);
    native.bind(nd.data());
    native_write(1, 48);
    auto nr2 = nr, nd2 = nd;
    native.bind(nd2.data());
    native.write(nd2.data(), 0, frame.data(), date.data(), params.data(), 48, cursor.data(), display.data());
    NativeLayout::write(nr2.data(), 0, frame.data(), date.data(), params.data(), 48, cursor.data(), display.data());
    expect(nr2 == nd2);
    rejects([&] { native.write(nd.data(), 2, frame.data(), date.data(), nullptr, 0, cursor.data(), display.data()); });
    // Independently address all 60 graph blocks, including feedback frame slots.
    GraphUploads graph(true, true);
    std::array<unsigned char, GraphLayout::bytes> gr{}, gd{};
    gr.fill(0xaa);
    gd.fill(0xaa);
    std::array<std::array<unsigned char, 256>, 60> sources{};
    std::array<std::size_t, 60> sizes{};
    for (unsigned i = 0; i < 30000; ++i) {
        unsigned f = rng() % 2, p = rng() % 5, b = rng() % 6;
        auto id = (f * 5 + p) * 6 + b;
        if (i % 11 == 0) sizes[id] = rng() % 257;
        if (i % 7 == 0) mutate(sources[id]);
        auto n = sizes[id];
        auto* src = n ? sources[id].data() : nullptr;
        GraphLayout::write(gr.data(), f, p, b, src, n);
        graph.write(gd.data(), f, p, b, src, n);
        expect(gr == gd);
    }
    expect(graph.traffic.skipped > 0 && graph.traffic.written < graph.traffic.baseline);
    rejects([&] { graph.write(gd.data(), 0, 5, 0, nullptr, 0); });
    rejects([&] { graph.write(gd.data(), 0, 0, 6, nullptr, 0); });
    rejects([&] { graph.write(gd.data(), 2, 0, 0, nullptr, 0); });
    // Aurora-like stream: frame data changes, other four blocks stay fixed.
    NativeUploads simple(true, true);
    nd.fill(0);
    frame.fill(0);
    for (unsigned i = 0; i < 400; ++i) {
        std::memcpy(frame.data(), &i, sizeof i);
        simple.write(nd.data(), i % 2, frame.data(), date.data(), nullptr, 0, cursor.data(), display.data());
    }
    expect(simple.traffic.blocks == 2000 && simple.traffic.skipped == 1592);
    expect(simple.traffic.written == 400 * 32 + 2 * (16 + 256 + 16 + 32));
    expect(simple.traffic.baseline == 400 * (32 + 16 + 256 + 16 + 32));
    std::cout << "PASS " << checks << " assertions; native steady store bytes " << simple.traffic.written << " / " << simple.traffic.baseline << "\n";
}
