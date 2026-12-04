#include "package.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int argc, char** argv) {
    assert(argc == 2);
    std::ifstream f(argv[1], std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    auto bytes = s.str();
    auto p = swp::parse(bytes);
    assert(p.passes.size() == 5 && p.assets.size() == 3);
    assert(p.passes[0].id == 0 && p.passes[0].scale == 500 && p.passes[4].id == 4);
    auto plan = swp::plan(p);
    assert(plan[0].history && plan[2].history && !plan[1].history && plan[3].used && !plan[3].history);
    assert(plan[0].mips);
    for (unsigned parity = 0; parity < 2; ++parity) {
        assert(swp::read_index(parity, true, 0, 0) == 1 - parity);
        assert(swp::read_index(parity, true, 0, 1) == parity);
        assert(swp::read_index(parity, true, 2, 1) == 1 - parity);
        assert(swp::read_index(0, false, 1, 4) == 0);
    }
    auto reject = [](const std::string& b) {try{(void)swp::parse(b);}catch(const std::runtime_error&){return true;}return false; };
    assert(reject(bytes + "x"));
    assert(reject("XXXX" + bytes.substr(4)));
    assert(reject(bytes.substr(0, 11)));
    auto bad = bytes;
    bad[4] = static_cast<char>(static_cast<unsigned char>(255));
    assert(reject(bad));
    bad = bytes;
    bad[8] = char(0);
    assert(reject(bad));
    bad = bytes;
    bad[12] = char(0);
    assert(reject(bad));
    for (size_t n = 0; n < bytes.size(); ++n) assert(reject(bytes.substr(0, n)));
    std::cout << "PASS: package structure, truncation at every offset, graph history and scheduling\n";
}
