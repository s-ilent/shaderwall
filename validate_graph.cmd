@echo off
setlocal
cd /d "%~dp0"
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
set "SW_VERIFY_CACHE=--no-cache"
if "%SHADERWALL_VERIFY_IMPORT_CACHE_MODE%"=="run-local" set "SW_VERIFY_CACHE="
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
if /i not "%~2"=="--discovery-owned" (
  "%SHADERWALL_PYTHON%" tools\test_package.py || exit /b 1
)
"%SHADERWALL_PYTHON%" tools\make_graph_fixture.py build\validation\fixture || exit /b 1
"%SHADERWALL_PYTHON%" tools\pack_wallpaper.py build\validation\fixture\graph.json --assets build\validation\fixture\assets.json --scale "Buffer A=0.5" -o build\validation\fixture.swp %SW_VERIFY_CACHE% || exit /b 1
build\validation\package_test.exe build\validation\fixture.swp || exit /b 1
echo SW_VERIFY_EXECUTED graph:package_test:1
build\validation\graph_abi_test.exe build\validation\fixture.swp || exit /b 1
echo SW_VERIFY_EXECUTED graph:graph_abi_test:1
build\validation\graph_inputs_policy_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED graph:graph_inputs_policy_test:1
if /i not "%~2"=="--discovery-owned" (
  "%SHADERWALL_PYTHON%" tools\test_graph_inputs.py || exit /b 1
)
"%SHADERWALL_PYTHON%" tools\pack_wallpaper.py fixtures\graph-inputs.json -o build\validation\graph-inputs.swp %SW_VERIFY_CACHE% || exit /b 1
build\validation\graph_inputs_abi_test.exe build\validation\graph-inputs.swp || exit /b 1
echo SW_VERIFY_EXECUTED graph:graph_inputs_abi_test:1
if /i not "%~2"=="--discovery-owned" (
  "%SHADERWALL_PYTHON%" tools\test_culture.py || exit /b 1
)
"%SHADERWALL_PYTHON%" tools\pack_wallpaper.py shaders\culture.json -o build\validation\culture.swp %SW_VERIFY_CACHE% || exit /b 1
build\validation\culture_abi_test.exe build\validation\culture.swp || exit /b 1
echo SW_VERIFY_EXECUTED graph:culture_abi_test:1
echo Graph validation complete. No desktop capture or foreground interaction.
