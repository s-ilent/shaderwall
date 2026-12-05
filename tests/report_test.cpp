#include "report.h"
#include <cassert>
int main(int argc, char** argv) {
    assert(argc >= 2 && argc <= 4);
    Report r(true, argv[1]);
    r.surface = argc == 4 ? swcolor::SurfaceFormat::PQ10 : argc >= 3 ? swcolor::SurfaceFormat::ScRGB16
                                                                     : swcolor::SurfaceFormat::SDR8;
    r.outputWidth = 3840;
    r.outputHeight = 2160;
    r.shaderPath = "a\\b\".hlsl";
    for (auto p : plan(20, .5, false, 1)) {
        int i = r.add(p);
        auto& a = r.phases.at(i);
        a.complete = true;
        a.duration = 10;
        if (p.kind != "idle") {
            r.frame(i, 0, 0, .1, .2, na(), 0);
            r.gpu(i, 0, .04);
        }
        BoardSample b;
        b.watts = p.kind == "idle" ? 50 : 53;
        for (int j = 0; j < 3; ++j) r.sample(i, j, b, 1, 45, na());
    }
    r.save("test", "fake-pci", true, 2, 12);
    assert(r.phases.size() == 5);
}
