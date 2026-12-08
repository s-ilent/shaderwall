// The animation opt-in is a declaration, so these checks are about what the
// host accepts and what it refuses. A shader that declares nothing must keep
// exactly the behaviour and ABI it had before.
#include <iostream>
#include <stdexcept>
#include <string>
#include "authored_color.h"

namespace {
unsigned checks = 0;
void expect(bool ok, const std::string& what) {
    if (!ok) throw std::runtime_error("Animation metadata: " + what);
    ++checks;
}
bool rejects(const std::string& source) {
    try {
        (void)swcolor::authored_metadata(source);
        return false;
    } catch (const std::exception&) {
        return true;
    }
}
} // namespace

int main() {
    try {
        const std::string body = "void mainImage(out float4 c,float2 p){c=1;}\n";

        // Nothing declared: no opt-in, and the wrapper must not gain a block.
        {
            const auto m = swcolor::authored_metadata(body);
            expect(!m.animation.any(), "plain shader reported an animation opt-in");
            expect(!swanim::declares_time(m.animation), "plain shader requested a time block");
        }

        // Each clause is independent and additive.
        {
            const std::string rate = "// @shaderwall param float drift_rate .5 0 2 \"Drift\"\n";
            auto m = swcolor::authored_metadata(std::string("// @shaderwall animate integrated-time\n") + rate + body);
            expect(m.animation.integratedTime, "integrated time not accepted");
            expect(!m.animation.independentTime && !m.animation.smoothedCursor, "clauses are not independent");
            expect(swanim::declares_time(m.animation), "integrated time did not request the block");

            m = swcolor::authored_metadata(std::string("// @shaderwall animate independent-time\n") + rate + body);
            expect(m.animation.independentTime, "independent time not accepted");
            expect(swanim::declares_time(m.animation), "independent time did not request the block");

            m = swcolor::authored_metadata(std::string("// @shaderwall cursor\n// @shaderwall animate smoothed-cursor\n") + rate +
                "void mainImage(out float4 c,float2 p){c=iCursor.x;}\n");
            expect(m.animation.smoothedCursor, "smoothed cursor not accepted");

            const std::string ref = "// @shaderwall param float reference_size 1080 0 4320 \"Reference\"\n";
            m = swcolor::authored_metadata(std::string("// @shaderwall animate reference-size\n") + rate + ref + body);
            expect(m.animation.referenceSize, "reference size not accepted");
        }

        // Several clauses on one line are accepted together.
        {
            const auto m = swcolor::authored_metadata(
                "// @shaderwall param float drift_rate .5 0 2 \"Drift\"\n"
                "// @shaderwall animate integrated-time independent-time\n" +
                body);
            expect(m.animation.integratedTime && m.animation.independentTime, "combined clauses not accepted");
        }

        // An unknown clause, an empty clause and a duplicate declaration are
        // refused rather than silently ignored.
        expect(rejects("// @shaderwall animate nonsense\n" + body), "unknown animation clause accepted");
        expect(rejects("// @shaderwall animate\n" + body), "empty animation clause accepted");
        expect(rejects("// @shaderwall animate independent-time\n// @shaderwall animate reference-size\n" + body),
            "duplicate animation declaration accepted");

        // Each opt-in is refused without the input it needs, because the host
        // would otherwise bind a uniform the shader never reads or read one the
        // shader never declared.
        expect(rejects("// @shaderwall animate integrated-time\n" + body), "integrated time accepted without a rate parameter");
        expect(rejects("// @shaderwall animate reference-size\n" + body), "reference size accepted without a size parameter");
        expect(rejects("// @shaderwall animate smoothed-cursor\n" + body), "smoothed cursor accepted without cursor input");
        // Declarations must still precede code.
        expect(rejects(body + "// @shaderwall animate independent-time\n"), "declaration after code accepted");

        std::cout << checks << " animation metadata assertions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
