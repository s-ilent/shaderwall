// The static classifier decides whether a shader must redraw every frame.
// Both backends read the same allow-list, so this pins the rule itself rather
// than one backend's spelling of it.
#include <iostream>
#include <stdexcept>
#include <string>
#include "static_policy.h"

namespace {
unsigned checks = 0;
void expect(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string("Static policy: ") + what);
    ++checks;
}
} // namespace

int main() {
    try {
        // The host LUT is bound at exactly these pairs.
        expect(swstatic::host_lut_slot(10), "Rec.709 LUT texture slot rejected");
        expect(swstatic::host_lut_slot(11), "wide-gamut LUT texture slot rejected");
        // The legacy logarithmic LUT slots are no longer bound by the host, so a
        // shader parked there is an artwork dependency.
        expect(!swstatic::host_lut_slot(8), "legacy slot 8 accepted as a host LUT");
        expect(!swstatic::host_lut_slot(9), "legacy slot 9 accepted as a host LUT");
        // Nothing outside the pair is host-owned, including the slots a broad
        // range used to accept.
        for (unsigned slot = 0; slot < 16; ++slot)
            if (slot != 10 && slot != 11) expect(!swstatic::host_lut_slot(slot), "unexpected host LUT slot accepted");

        // A sampler or a 3D texture at the LUT pair is host-owned in a
        // single-pass shader.
        expect(swstatic::host_lut_binding(10, true, false, false), "LUT sampler rejected");
        expect(swstatic::host_lut_binding(10, false, true, false), "LUT 3D texture rejected");
        expect(swstatic::host_lut_binding(11, true, false, false), "wide LUT sampler rejected");
        // A 2D texture at the LUT slot is not the LUT, so it stays a dependency.
        expect(!swstatic::host_lut_binding(10, false, false, false), "2D texture accepted as the LUT");
        // A graph pass owns t3..t6 for channels and does not carry the LUT pair.
        expect(!swstatic::host_lut_binding(10, true, false, true), "graph claimed the LUT sampler");
        expect(!swstatic::host_lut_binding(10, false, true, true), "graph claimed the LUT texture");

        // Constant-buffer immutability is unchanged and still narrow.
        expect(swstatic::immutable_range(0, 0, 12), "frame resolution no longer immutable");
        expect(!swstatic::immutable_range(0, 12, 4), "frame time treated as immutable");
        expect(swstatic::immutable_range(7, 0, 32), "display block no longer immutable");
        expect(!swstatic::immutable_range(3, 0, 16), "parameter slot treated as immutable");
        expect(!swstatic::immutable_range(4, 0, 16), "cursor slot treated as immutable");
        expect(!swstatic::immutable_range(6, 0, 16), "unknown slot treated as immutable");
        expect(!swstatic::immutable_range(7, 0, 0), "zero-size range accepted");

        std::cout << checks << " static policy assertions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
