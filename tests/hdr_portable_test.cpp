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
    swp::require_authored_mode(hdr, true);
    auto sdrBytes = bytes;
    sdrBytes[12] = 0;
    auto sdr = swp::parse(sdrBytes);
    assert(!sdr.hdr);
    swp::require_authored_mode(sdr, false);
    auto mismatch = [](const swp::Package& p, bool mode) {try{swp::require_authored_mode(p,mode);}catch(const std::runtime_error&){return true;}return false; };
    assert(mismatch(hdr, false));
    assert(mismatch(sdr, true));
    auto invalid = [](const std::string& b) {try{(void)swp::parse(b);}catch(const std::runtime_error&){return true;}return false; };
    assert(invalid("SWP1" + bytes.substr(4)));
    assert(invalid("SWP2" + bytes.substr(4)));
    assert(invalid("SWP3" + bytes.substr(4)));
    assert(invalid("SWP4" + bytes.substr(4)));
    assert(invalid("SWP5" + bytes.substr(4)));
    assert(invalid("SWP6" + bytes.substr(4)));
    assert(invalid("SWPH" + bytes.substr(4)));
    auto bad = bytes;
    bad[12] = 2;
    assert(invalid(bad));
    // No assets in the HDR fixture; first pass record starts at byte 16.
    bad = bytes;
    bad[24] = 99;
    assert(invalid(bad));
    bad = bytes;
    bad[28] = 1; // partial fixed size
    assert(invalid(bad));
    bad = bytes;
    bad[28] = 1;
    bad[32] = 1;
    bad[20] = 100;
    bad[21] = 0;
    assert(invalid(bad));
    for (size_t n = 0; n < bytes.size(); ++n) assert(invalid(bytes.substr(0, n)));
    const std::string code = "void mainImage(out float4 c,float2 p){c=float4(2.5,-.25,.5,1);}";
    auto a = swnative::wrap(code);
    auto b = swnative::wrap("// @shaderwall hdr\n" + code);
    assert(a.find("saturate(c.rgb)") != std::string::npos);
    assert(b.find("saturate(c.rgb)") == std::string::npos);
    assert(b.find("swPresentHDR(c.rgb)") != std::string::npos);
    assert(a.find("swSRGBToLinear(c.rgb)") != std::string::npos);
    assert(a.find("swPresentPQ(swSRGBToLinear(c.rgb))") != std::string::npos);
    assert(b.find("swPresentPQ(mapped)") != std::string::npos);
    assert(b.find("swColorLut.SampleLevel") != std::string::npos);
    assert(b.find("swGT7ToICtCp") == std::string::npos);
    assert(a.find("swColorLut") == std::string::npos);
    assert(a.find("swGT7ToICtCp") == std::string::npos);
    using swcolor::Gamut;
    const auto wide = std::string("// @shaderwall hdr\n// @shaderwall gamut rec2020\n") + code;
    assert(swcolor::authored_description(wide).gamut == Gamut::Rec2020);
    assert(swnative::wrap(wide).find("#define SW_LUT_TEXTURE t9") != std::string::npos);
    const auto p3 = std::string("// @shaderwall gamut display-p3\n// @shaderwall hdr\n") + code;
    assert(swcolor::authored_description(p3).gamut == Gamut::DisplayP3);
    assert(swnative::wrap(p3).find("#define SW_LUT_INPUT(c,w) swP3LutInput") != std::string::npos);
    const auto linear = std::string("// @shaderwall encoding linear\n") + code;
    assert(swnative::wrap(linear).find("swLinearToSRGB(saturate(c.rgb))") != std::string::npos);
    assert(swnative::wrap(linear).find("swColorLut") == std::string::npos);
    using swcolor::AuthoredColor;
    assert(swcolor::authored_color(linear) == AuthoredColor::SDR_linear);
    assert(swcolor::authored_color("/* // @shaderwall hdr */\n" + code) == AuthoredColor::SDR_sRGB);
    assert(swcolor::authored_color("\xef\xbb\xbf// @shaderwall hdr\r\n" + code) == AuthoredColor::HDR_linear);
    for (const std::string& invalid : {std::string("// @shaderwall hdr yes"), std::string("// @shaderwall unknown"), std::string("// @shaderwall hdr\n// @shaderwall hdr"), code + "\n// @shaderwall hdr", std::string("/* note */ // @shaderwall hdr"), std::string("// @shaderwall gamut rec2020"), std::string("// @shaderwall hdr\n// @shaderwall gamut xyz"), std::string("// @shaderwall encoding linear\n// @shaderwall encoding linear")}) {
        bool rejected = false;
        try {
            (void)swcolor::authored_color(invalid);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        assert(rejected);
    }
    std::cout << "PASS: HDR package tag, mode rejection, truncation, feedback and native wrappers\n";
}
