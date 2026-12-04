#include "report.h"
#include <cassert>
int main(int argc, char** argv) {
    assert(argc == 2);
    Report r(true, argv[1]);
    int i = r.add({"shader", 20, .5, 0, 0});
    r.phases[i].duration = 1;
    r.phases[i].complete = true;
    r.frame(i, 0, 0, .1, .2, na(), 0);
    r.gpu(i, 0, .11);
    r.pass_gpu(i, 0, 0, .04);
    r.pass_gpu(i, 0, 4, .05);
    r.save("test", "", true, 0, 1);
    assert(r.phases[i].gpu.v.size() == 1);
    assert(r.phases[i].passGpu[0].v.size() == 1);
    assert(r.phases[i].passGpu[1].v.empty());
}
