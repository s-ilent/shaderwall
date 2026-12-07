#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <stdexcept>
namespace swdxc {
inline constexpr char release[] = "v1.9.2602";
inline constexpr char archiveSha[] = "a1e89031421cf3c1fca6627766ab3020ca4f962ac7e2caa7fab2b33a8436151e";
inline constexpr char flags[] = "-HV 2018 -Ges -O3";
inline bool profile(std::string_view p) noexcept { return p == "ps_6_0" || p == "vs_6_0" || p == "cs_6_0"; }
inline std::string cache_identity(std::string_view target, std::string_view entry) {
    if (!profile(target) || entry.empty() || entry.find('|') != std::string_view::npos) throw std::runtime_error("Invalid DXC cache profile");
    return std::string("swg-dxc-1|") + release + "|" + archiveSha + "|" + flags + "|" + std::string(target) + "|" + std::string(entry) + "|";
}
struct Capabilities {
    uint32_t shaderModel = 0x51;
    bool wave = false, native16 = false;
    bool sm6() const noexcept { return shaderModel >= 0x60; }
    bool fp16() const noexcept { return shaderModel >= 0x62 && native16; }
    bool waves() const noexcept { return sm6() && wave; }
};
}
