#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <initializer_list>
#include <stdexcept>
#include "d3d12_native_layout.h"
#include "d3d12_graph_layout.h"

namespace sw12 {
// A shadow lives in normal CPU memory, never in a mapped UPLOAD heap. A
// caller must own the destination region (including GPU fence completion)
// before changing it. This class does not provide synchronization.
template <std::size_t Capacity>
struct UploadShadow {
    std::array<unsigned char, Capacity> bytes{};
    std::size_t length = 0;
    bool valid = false;
    void invalidate() noexcept { valid = false; }
    // Returns actual logical bytes stored to mapped memory, not bus traffic.
    std::size_t write(unsigned char* dst, const void* src, std::size_t n) {
        if (!dst || n > Capacity || (n && !src)) throw std::runtime_error("Invalid dirty upload block");
        if (valid && length == n && (!n || std::memcmp(bytes.data(), src, n) == 0)) return 0;
        const std::size_t tail = valid ? length : Capacity;
        if (n) {
            std::memcpy(dst, src, n);
            std::memcpy(bytes.data(), src, n);
        }
        if (tail > n) std::memset(dst + n, 0, tail - n);
        length = n;
        valid = true;
        return n + (tail > n ? tail - n : 0);
    }
};
struct UploadTraffic {
    uint64_t blocks = 0, skipped = 0, written = 0, baseline = 0;
    void add(std::size_t actual, std::size_t reference) noexcept {
        ++blocks;
        skipped += actual == 0;
        written += actual;
        baseline += reference;
    }
};
// These wrappers retain the original writer as an exact A/B reference. The
// enabled flag must not be changed without invalidating the shadows. Rebind
// (even at the same address) invalidates all shadow state on resource change.
struct NativeUploads {
    struct Slot {
        UploadShadow<32> frame;
        UploadShadow<16> date, cursor;
        UploadShadow<NativeLayout::alignment> parameters;
        UploadShadow<32> display;
    };
    using Slots = std::array<Slot, NativeLayout::frameCount>;
    std::unique_ptr<Slots> slots;
    unsigned char* target = nullptr;
    UploadTraffic traffic;

  private:
    bool enabled = false, statistics = false;

  public:
    bool dirty_enabled() const noexcept { return enabled; }
    explicit NativeUploads(bool dirty = false, bool stats = false)
        : slots(dirty ? std::make_unique<Slots>() : nullptr), enabled(dirty), statistics(stats) {}
    void bind(unsigned char* dst) noexcept {
        target = dst;
        if (slots) *slots = {};
    }
    void configure(bool dirty, bool stats = false) {
        if (enabled != dirty) slots = dirty ? std::make_unique<Slots>() : nullptr;
        enabled = dirty;
        statistics = stats;
    }
    void write(unsigned char* dst, std::size_t index, const void* frame, const void* date, const void* parameters,
        std::size_t parameterBytes, const void* cursor, const void* display) {
        if (!enabled) {
            NativeLayout::write(dst, index, frame, date, parameters, parameterBytes, cursor, display);
            if (statistics) {
                for (std::size_t n : {std::size_t(32), std::size_t(16), NativeLayout::alignment + parameterBytes, std::size_t(16), std::size_t(32)}) traffic.add(n, n);
            }
            return;
        }
        if (!dst || index >= NativeLayout::frameCount || parameterBytes > NativeLayout::alignment ||
            (parameterBytes && !parameters) || !frame || !date || !cursor || !display)
            throw std::runtime_error("Invalid native constant upload");
        if (dst != target) bind(dst);
        auto& s = (*slots)[index];
        auto update = [&](auto& shadow, NativeLayout::Block block, const void* data, std::size_t n, std::size_t baseline) {
            const auto actual = shadow.write(dst + NativeLayout::offset(index, block), data, n);
            if (statistics) traffic.add(actual, baseline);
        };
        update(s.frame, NativeLayout::Frame, frame, 32, 32);
        update(s.date, NativeLayout::Date, date, 16, 16);
        update(s.parameters, NativeLayout::Parameters, parameters, parameterBytes, NativeLayout::alignment + parameterBytes);
        update(s.cursor, NativeLayout::Cursor, cursor, 16, 16);
        update(s.display, NativeLayout::Display, display, 32, 32);
    }
};
struct GraphUploads {
    using Block = UploadShadow<GraphLayout::alignment>;
    using Slots = std::array<Block, GraphLayout::frames * GraphLayout::passes * GraphLayout::blocks>;
    std::unique_ptr<Slots> slots;
    unsigned char* target = nullptr;
    UploadTraffic traffic;

  private:
    bool enabled = false, statistics = false;

  public:
    bool dirty_enabled() const noexcept { return enabled; }
    explicit GraphUploads(bool dirty = false, bool stats = false)
        : slots(dirty ? std::make_unique<Slots>() : nullptr), enabled(dirty), statistics(stats) {}
    void bind(unsigned char* dst) noexcept {
        target = dst;
        if (slots) *slots = {};
    }
    void configure(bool dirty, bool stats = false) {
        if (enabled != dirty) slots = dirty ? std::make_unique<Slots>() : nullptr;
        enabled = dirty;
        statistics = stats;
    }
    void write(unsigned char* dst, unsigned frame, unsigned pass, unsigned block, const void* source, std::size_t n) {
        if (!enabled) {
            GraphLayout::write(dst, frame, pass, block, source, n);
            if (statistics) traffic.add(GraphLayout::alignment + n, GraphLayout::alignment + n);
            return;
        }
        if (!dst || frame >= GraphLayout::frames || pass >= GraphLayout::passes || block >= GraphLayout::blocks ||
            n > GraphLayout::alignment || (n && !source)) throw std::runtime_error("Invalid graph constant upload");
        if (dst != target) bind(dst);
        const auto offset = GraphLayout::offset(frame, pass, block);
        const auto actual = (*slots)[offset / GraphLayout::alignment].write(dst + offset, source, n);
        if (statistics) traffic.add(actual, GraphLayout::alignment + n);
    }
};
}
