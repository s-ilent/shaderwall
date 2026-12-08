#include "dxc_policy.h"
#include <cassert>
#include <iostream>
int main() {
    using namespace swdxc;
    assert(profile("ps_6_0") && profile("vs_6_0") && profile("cs_6_0"));
    for (auto p : {"ps_5_0", "ps_6_2", "ps_6_9", "lib_6_3", "ps_6_0|"}) assert(!profile(p));
    auto key = cache_identity("ps_6_0", "main_ps");
    assert(key.find(archiveSha) != std::string::npos && key.find(flags) != std::string::npos);
    assert(key != cache_identity("ps_6_0", "main") && key != cache_identity("vs_6_0", "main_ps"));
    try {
        (void)cache_identity("ps_6_0", "bad|name");
        assert(false);
    } catch (const std::runtime_error&) {
    }
    for (unsigned model : {0x51u, 0x60u, 0x61u, 0x62u, 0x69u})
        for (bool wave : {false, true})
            for (bool fp : {false, true}) {
                Capabilities c{model, wave, fp};
                assert(c.sm6() == (model >= 0x60));
                assert(c.waves() == (wave && model >= 0x60));
                assert(c.fp16() == (fp && model >= 0x62));
            }
    std::cout << "DXC profile/cache/capability policy PASS\n";
}
