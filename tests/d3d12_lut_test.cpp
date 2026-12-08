#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "d3d12_lut.h"
#include "d3d12_timing.h"
#include "color_lut_win.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <limits>
#include <cstring>
#include <iostream>
#include <vector>
using sw12::ComPtr;
using sw12::require;
namespace {
constexpr UINT side = swcolor::lutSize;
constexpr size_t rowBytes = side * 4 * sizeof(uint16_t);
constexpr size_t words = size_t(side) * side * side * 4;
void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
std::vector<uint16_t> read12(sw12::Device& gpu, sw12::LutBaker& baker, sw12::Lut& lut) {
    auto desc = lut.texture->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rows = 0;
    UINT64 rowSize = 0, bytes = 0;
    gpu.device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &rows, &rowSize, &bytes);
    expect(rows == side && footprint.Footprint.Depth == side && rowSize == rowBytes, "Unexpected LUT footprint");
    auto out = sw12::buffer(gpu, bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    sw12::Frame frame(gpu);
    expect(frame.begin(gpu), "LUT command slot unavailable");
    auto* list = frame.list.Get();
    if (!lut.baked) baker.record(list, lut);
    sw12::transition(list, lut.texture.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
    src.pResource = lut.texture.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.pResource = out.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint = footprint;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    sw12::transition(list, lut.texture.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    const auto fence = frame.submit(gpu);
    lut.baked = true;
    gpu.wait(fence);
    std::vector<uint16_t> result(words);
    const D3D12_RANGE read{0, static_cast<SIZE_T>(bytes)}, noWrite{0, 0};
    void* data = nullptr;
    require(out->Map(0, &read, &data), "D3D12 LUT readback map");
    const auto* base = static_cast<const unsigned char*>(data) + footprint.Offset;
    for (UINT z = 0; z < side; ++z)
        for (UINT y = 0; y < side; ++y)
            std::memcpy(result.data() + (size_t(z) * side + y) * side * 4,
                base + (size_t(z) * rows + y) * footprint.Footprint.RowPitch, rowBytes);
    out->Unmap(0, &noWrite);
    return result;
}
std::vector<uint16_t> read11(ID3D11Device* dev, ID3D11DeviceContext* ctx, swcolor::LutBaker& baker, const swcolor::DisplayInfo& key) {
    auto lut = swcolor::LutBaker::allocate(dev);
    baker.bake(ctx, key, lut);
    ComPtr<ID3D11Resource> resource;
    lut.srv->GetResource(&resource);
    ComPtr<ID3D11Texture3D> texture, staging;
    require(resource.As(&texture), "D3D11 LUT resource");
    D3D11_TEXTURE3D_DESC desc{};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    require(dev->CreateTexture3D(&desc, nullptr, &staging), "D3D11 LUT staging");
    ctx->CopyResource(staging.Get(), texture.Get());
    std::vector<uint16_t> result(words);
    D3D11_MAPPED_SUBRESOURCE map{};
    require(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "D3D11 LUT readback map");
    const auto* base = static_cast<const unsigned char*>(map.pData);
    for (UINT z = 0; z < side; ++z)
        for (UINT y = 0; y < side; ++y)
            std::memcpy(result.data() + (size_t(z) * side + y) * side * 4,
                base + size_t(z) * map.DepthPitch + size_t(y) * map.RowPitch, rowBytes);
    ctx->Unmap(staging.Get(), 0);
    return result;
}
double half(uint16_t h) {
    const unsigned exponent = (h >> 10) & 31, fraction = h & 1023;
    if (exponent == 31) return std::numeric_limits<double>::quiet_NaN();
    const double magnitude = exponent ? std::ldexp(1. + fraction / 1024., int(exponent) - 15) : std::ldexp(double(fraction), -24);
    return h & 0x8000 ? -magnitude : magnitude;
}
void compare(const std::vector<uint16_t>& a, const std::vector<uint16_t>& b, unsigned slot, const swcolor::DisplayInfo& key) {
    size_t different = 0, over = 0;
    double maxAbsolute = 0, maxRelative = 0;
    for (size_t i = 0; i < words; ++i) {
        const double x = half(a[i]), y = half(b[i]);
        expect(std::isfinite(x) && std::isfinite(y), "Nonfinite LUT component");
        if ((i % 4) == 3) expect(a[i] == 0x3c00 && b[i] == 0x3c00, "LUT alpha must equal one");
        different += a[i] != b[i];
        const double delta = std::abs(x - y), scale = std::max(std::abs(x), std::abs(y));
        maxAbsolute = std::max(maxAbsolute, delta);
        maxRelative = std::max(maxRelative, scale > 0 ? delta / scale : 0.);
        // At normal magnitudes this permits about two FP16 rounding steps.
        // A small absolute floor covers near-zero cancellation, not broad colour error.
        over += delta > 0.000002 + 0.001 * scale;
    }
    std::cout << "LUT slot " << slot << " white=" << key.whiteNits << " peak=" << key.peakNits
              << " differing half words=" << different << '/' << words << " max abs=" << maxAbsolute
              << " max relative=" << maxRelative << " outside tolerance=" << over << '\n';
    expect(!over, "D3D11/D3D12 LUT numerical mismatch");
}
void debug_messages(sw12::Device& gpu) {
    ComPtr<ID3D12InfoQueue> queue;
    require(gpu.device.As(&queue), "D3D12 LUT debug queue");
    for (UINT64 i = 0; i < queue->GetNumStoredMessages(); ++i) {
        SIZE_T n = 0;
        require(queue->GetMessage(i, nullptr, &n), "LUT debug message size");
        std::vector<std::max_align_t> storage((n + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
        auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        require(queue->GetMessage(i, message, &n), "LUT debug message");
        if (message->Severity == D3D12_MESSAGE_SEVERITY_ERROR || message->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION)
            throw std::runtime_error(message->pDescription);
    }
}
}
int main(int argc, char** argv) {
    try {
        bool hardware = false, debug = false;
        for (int i = 1; i < argc; ++i) {
            const std::string arg(argv[i]);
            if (arg == "--hardware")
                hardware = true;
            else if (arg == "--debug")
                debug = true;
            else
                throw std::runtime_error("Expected --hardware or --debug");
        }
        sw12::Device gpu(nullptr, !hardware, debug);
        ComPtr<ID3D11Device> dev;
        ComPtr<ID3D11DeviceContext> ctx;
        require(D3D11CreateDevice(hardware ? gpu.adapter.Get() : nullptr, hardware ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_WARP,
                    nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx),
            "D3D11 comparison device");
        sw12::LutCache cache;
        auto baker = cache.acquire_baker(gpu);
        expect(cache.acquire_baker(gpu) == baker, "Baker cache did not reuse active object");
        swcolor::LutBaker baseline(dev.Get());
        const swcolor::DisplayInfo targets[]{
            {80, 80, 1, 0, 0, swcolor::SurfaceEncoding::SRGB, {0, 0}},
            {200, 1000, 5, 1, 0, swcolor::SurfaceEncoding::AbsoluteScRGB, {0, 0}},
            {200, 600, 3, 1, 0, swcolor::SurfaceEncoding::AbsoluteScRGB, {0, 0}},
        };
        for (const auto& target : targets) {
            auto first = cache.acquire(gpu, target, 8);
            auto changed = target;
            changed.encoding = swcolor::SurfaceEncoding::PQ2020;
            changed.padding[1] = 0x3f800000;
            expect(cache.acquire(gpu, changed, 8) == first, "Exposure or transport changed LUT key");
            auto second = cache.acquire(gpu, target, 9);
            expect(second != first, "Different input domains share a LUT");
            for (const auto& lut : {first, second}) {
                const unsigned slot = lut == first ? 8 : 9;
                const auto reference = read11(dev.Get(), ctx.Get(), baseline, lut->key);
                const auto result = read12(gpu, *baker, *lut);
                compare(reference, result, slot, lut->key);
                expect(read12(gpu, *baker, *lut) == result, "Repeated readback of immutable LUT changed");
            }
        }
        if (debug) debug_messages(gpu);
        std::cout << "PASS: D3D12 LUT bake/readback versus D3D11, cache domains and repeat readback\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "D3D12 LUT: " << e.what() << '\n';
        return 1;
    }
}
