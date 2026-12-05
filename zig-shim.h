#pragma once
// mingw-w64's d3d11shader.h omits the shader-version helpers present in the Windows SDK.
#ifndef D3D11_SHVER_GET_TYPE
#define D3D11_SHVER_GET_TYPE(v) (((v) >> 16) & 0xffff)
#define D3D11_SHVER_PIXEL_SHADER 0
#define D3D11_SHVER_VERTEX_SHADER 1
#define D3D11_SHVER_GEOMETRY_SHADER 2
#define D3D11_SHVER_HULL_SHADER 3
#define D3D11_SHVER_DOMAIN_SHADER 4
#define D3D11_SHVER_COMPUTE_SHADER 5
#endif
