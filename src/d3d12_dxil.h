#pragma once
// The Direct3D 12 submission invariant: every shader stage handed to a pipeline
// state is DXIL, and the pinned validator has accepted it.
//
// This is a classification, not a magic sniff. Both containers begin with the
// bytes "DXBC", so a header check would accept legacy FXC output as if it were
// DXIL. swshader::container walks the chunk table and reports which one it is.
//
// A source-less DXBC asset is a legacy compatibility case for the Direct3D 11
// renderer. It is never submitted here, and the message says so rather than
// failing with an opaque E_INVALIDARG from the driver.
#include "shader_container.h"
#ifdef SW_DXC_EXPERIMENT
#include "dxc_runtime.h"
#endif
#include <stdexcept>
#include <string>
#include <string_view>

namespace sw12 {
// Compile one internal shader stage for this backend. Direct3D 12 accepts DXIL
// only, so every stage - fullscreen vertex, graph mip, HDR LUT compute and the
// native pixel wrapper - is built at Shader Model 6 by the pinned DXC rather
// than by FXC for one of them and DXC for the rest.
inline std::string compile_stage(const std::string& source, const char* stage) {
#ifdef SW_DXC_EXPERIMENT
    return swdxc::runtime().compile(source, std::string(stage) + "_6_0");
#else
    (void)source;
    (void)stage;
    throw std::runtime_error("Direct3D 12 requires the DXC runtime");
#endif
}
inline void require_dxil(std::string_view code, const char* stage) {
    const auto container = swshader::container(code);
    if (container != swshader::Container::Dxil)
        throw std::runtime_error(std::string("Direct3D 12 requires DXIL for the ") + stage + " stage, got " +
            (container == swshader::Container::Dxbc ? "DXBC (legacy compatibility shader; use the Direct3D 11 renderer)"
                                                    : "unrecognised shader bytecode"));
#ifdef SW_DXC_EXPERIMENT
    swdxc::runtime().validate(code);
#endif
}
} // namespace sw12
