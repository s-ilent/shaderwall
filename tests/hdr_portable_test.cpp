#include "package.h"
#include "native_shader.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int argc, char** argv) {
    assert(argc == 2);
    std::ifstream f(argv[1], std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    const auto bytes = ss.str();
    auto hdr = swp::parse(bytes);
    assert(hdr.hdr && hdr.passes.size() == 2);
    assert(swp::plan(hdr)[0].history);
    swp::require_mode(hdr, true);
    auto sdr = swp::parse("SWP1" + bytes.substr(4));
    assert(!sdr.hdr);
    swp::require_mode(sdr, false);
    auto mismatch = [](const swp::Package& p, bool mode) {try{swp::require_mode(p,mode);}catch(const std::runtime_error&){return true;}return false; };
    assert(mismatch(hdr, false));
    assert(mismatch(sdr, true));
    auto invalid = [](const std::string& b) {try{(void)swp::parse(b);}catch(const std::runtime_error&){return true;}return false; };
    assert(invalid("SWP2" + bytes.substr(4)));
    for (size_t n = 0; n < bytes.size(); ++n) assert(invalid(bytes.substr(0, n)));
    const std::string code = "void mainImage(out float4 c,float2 p){c=float4(2.5,-.25,.5,1);}";
    auto a = swnative::wrap(code);
    auto b = swnative::wrap(code, true);
    assert(a == swnative::wrap(code, false));
    assert(a.find("saturate(c.rgb)") != std::string::npos);
    assert(b.find("saturate(c.rgb)") == std::string::npos);
    assert(b.find("return float4(c.rgb,1)") != std::string::npos);
    std::cout << "PASS: HDR package tag, mode rejection, truncation, feedback and native wrappers\n";
}
