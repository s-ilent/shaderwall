@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
"%SHADERWALL_PYTHON%" tools\test_hdr.py || exit /b 1
"%SHADERWALL_PYTHON%" tools\test_gt7.py || exit /b 1
build\validation\display_color_test.exe || exit /b 1
build\validation\shader_parameters_test.exe || exit /b 1
build\validation\shader_presets_test.exe shaders || exit /b 1
build\validation\package_metadata_test.exe fixtures\swp8-metadata || exit /b 1
"%SHADERWALL_PYTHON%" tools\test_shader_metadata.py --native build\validation\package_metadata_test.exe || exit /b 1
build\validation\cursor_policy_test.exe || exit /b 1
build\validation\parameter_profile_test.exe || exit /b 1
"%SHADERWALL_PYTHON%" tools\compile_shader.py shaders\hdr-abi.glsl -o build\validation\hdr-abi.dxbc --no-cache || exit /b 1
"%SHADERWALL_PYTHON%" tools\pack_wallpaper.py fixtures\hdr-graph.json -o build\validation\hdr-graph.swp --no-cache || exit /b 1
build\validation\hdr_portable_test.exe build\validation\hdr-graph.swp || exit /b 1
build\validation\hdr_abi_test.exe shaders\hdr-abi.hlsl build\validation\hdr-abi.dxbc build\validation\hdr-graph.swp || exit /b 1
build\validation\hdr_swapchain_test.exe || exit /b 1
"%SHADERWALL_PYTHON%" tools\test_shader_output.py build\validation\shader_output_test.exe shaders || exit /b 1
echo HDR shader ABI and swapchain construction validation complete. No desktop capture or foreground interaction.
