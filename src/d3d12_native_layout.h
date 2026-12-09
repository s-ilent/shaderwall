#pragma once
#include <cstddef>
#include <cstring>
#include <stdexcept>

namespace sw12 {
// One upload allocation, with independently fence-protected backbuffer regions.
// CBV addresses must be 256-byte aligned even for a 16-byte HLSL buffer.
struct NativeLayout {
    // b5 is the host animation block. It is bound like every other host block,
    // so a shader that reads it finds a root parameter instead of failing
    // pipeline creation.
    enum Block : std::size_t { Frame,
        Date,
        Parameters,
        Cursor,
        Animation,
        Display,
        Count };
    static constexpr std::size_t alignment = 256, frameCount = 2;
    static constexpr std::size_t stride = alignment * Count, bytes = stride * frameCount;
    static constexpr unsigned registers[Count]{0, 1, 3, 4, 5, 7};
    static constexpr std::size_t offset(std::size_t index, Block block) { return index * stride + std::size_t(block) * alignment; }
    static void write(unsigned char* upload, std::size_t index, const void* frame, const void* date, const void* parameters, std::size_t parameterBytes, const void* cursor, const void* animation, const void* display) {
        if (index >= frameCount || parameterBytes > alignment || (parameterBytes && !parameters)) throw std::runtime_error("Invalid native constant upload");
        std::memcpy(upload + offset(index, Frame), frame, 32);
        std::memcpy(upload + offset(index, Date), date, 16);
        auto* parameterBlock = upload + offset(index, Parameters);
        std::memset(parameterBlock, 0, alignment);
        if (parameterBytes) std::memcpy(parameterBlock, parameters, parameterBytes);
        std::memcpy(upload + offset(index, Cursor), cursor, 16);
        std::memcpy(upload + offset(index, Animation), animation, 16);
        std::memcpy(upload + offset(index, Display), display, 32);
    }
};
}
