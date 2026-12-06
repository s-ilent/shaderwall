#pragma once
#include "shader_parameters.h"
#include <string_view>
namespace swparam {
// Cursor coordinates use the Image's logical bottom-left pixel space. Buffer
// row zero already corresponds to logical row zero in the graph wrapper.
inline Cursor pass_cursor(Cursor input, uint32_t imageW, uint32_t imageH, uint32_t passW, uint32_t passH) noexcept {
    if (input.valid != 1 || !imageW || !imageH || !passW || !passH || !std::isfinite(input.x) || !std::isfinite(input.y) || input.x < 0 || input.y < 0 || double(input.x) >= imageW || double(input.y) >= imageH) return {};
    auto scale = [](float v, uint32_t from, uint32_t to) {
        const float limit = static_cast<float>(to);
        const auto mapped = static_cast<float>(double(v) * to / from);
        return mapped < limit ? mapped : std::nextafter(limit, 0.f);
    };
    return {scale(input.x, imageW, passW), scale(input.y, imageH, passH), 1, input.buttons & 7u};
}
// SPIRV-Cross normally prefixes block members with the instance name. Accept
// either exact generated spelling, never arbitrary names or offsets.
inline bool packed_field(const Schema& s, unsigned slot, std::string_view name, unsigned offset) {
    if (offset % 16) return false;
    if (slot == cursorSlot) return s.cursor && offset == 0 && (name == "sw_cursor_swCursorSlot" || name == "swCursorSlot");
    if (slot != parameterSlot || offset / 16 >= s.parameters.size()) return false;
    const auto suffix = "swSlot" + std::to_string(offset / 16);
    return name == suffix || name == "sw_parameters_" + suffix;
}
}
