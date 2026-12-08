#pragma once
#include <cstdint>
#include <cstddef>
#include <string_view>

namespace swshader {
// Classification only: reflection and the driver must still validate the program.
enum class Container { Invalid,
    Dxbc,
    Dxil };
inline Container container(std::string_view bytes) {
    if (bytes.size() < 32 || bytes.substr(0, 4) != "DXBC") return Container::Invalid;
    auto word = [&](std::size_t offset) {
        uint32_t v = 0;
        for (unsigned i = 0; i < 4; ++i) v |= uint32_t(static_cast<unsigned char>(bytes[offset + i])) << (8 * i);
        return v;
    };
    // The header length is authoritative and every read is bounded by it: a container may be
    // padded past its declared size or sliced out of a package buffer, so an exact-length
    // demand would reject valid bytecode.
    const std::size_t declared = word(24);
    if (declared < 32 || declared > bytes.size()) return Container::Invalid;
    const std::size_t count = word(28);
    if (!count || count > (declared - 32) / 4) return Container::Invalid;
    const std::size_t start = 32 + count * 4;
    bool dxbc = false, dxil = false;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t offset = word(32 + i * 4);
        if (offset < start || offset > declared - 8 || offset % 4) return Container::Invalid;
        if (word(offset + 4) > declared - offset - 8) return Container::Invalid;
        const auto tag = bytes.substr(offset, 4);
        if (tag == "SHDR" || tag == "SHEX") {
            if (dxbc) return Container::Invalid;
            dxbc = true;
        }
        if (tag == "DXIL") {
            if (dxil) return Container::Invalid;
            dxil = true;
        }
    }
    if (dxbc == dxil) return Container::Invalid;
    return dxil ? Container::Dxil : Container::Dxbc;
}
}
