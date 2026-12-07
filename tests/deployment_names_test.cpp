#include "deployment_names.h"
#include <cassert>
#include <iostream>
#include <string_view>
using namespace std::literals;
int main() {
    static_assert(swdeploy::same_filename(L"ShaderWall.scr", L"shaderwall.SCR"));
    static_assert(!swdeploy::same_filename(L"ShaderWall.scr", L"ShaderWallD3D12.scr"));
    static_assert(!swdeploy::same_filename(L"ShaderWall.scr", L"ShaderWall.scr.exe"));
    for (auto self : {L"ShaderWallSettings.exe", L"SHADERWALLSETTINGS.EXE"}) {
        assert(swdeploy::sibling(self, L"ShaderWallSettings.exe", L"ShaderWall.exe", L"ShaderWallD3D12.exe") == L"ShaderWall.exe"sv);
        assert(swdeploy::sibling(self, L"ShaderWallSettings.exe", L"ShaderWall.scr", L"ShaderWallD3D12DXC.scr") == L"ShaderWall.scr"sv);
    }
    for (auto self : {L"ShaderWallSettingsNative12.exe", L"ShaderWallSettingsNative12DXC.exe"})
        assert(swdeploy::sibling(self, L"ShaderWallSettings.exe", L"ShaderWall.exe", L"ShaderWallD3D12DXC.exe") == L"ShaderWallD3D12DXC.exe"sv);
    assert(swdeploy::sibling(L"ShaderWall.scr", L"ShaderWall.scr", L"ShaderWallSettings.exe", L"ShaderWallSettingsNative12.exe") == L"ShaderWallSettings.exe"sv);
    std::cout << "PASS deployment name policy\n";
}
