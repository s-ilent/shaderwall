@echo off
rem Experimental comparison using the exact fixtures emitted by the original validators.
rem No build, desktop attachment, timing-sensitive hardware test or installation.
setlocal
cd /d "%~dp0"
if /i "%~1"=="--shared" (
  build\validation\abi_session_test.exe build\validation shaders || exit /b 1
  exit /b 0
)
if /i not "%~1"=="--serial" (
  echo Usage: validate_abi_session --serial ^| --shared
  exit /b 1
)
build\validation\shader_abi_test.exe build\validation\abi-test.dxbc || exit /b 1
build\validation\graph_abi_test.exe build\validation\fixture.swp || exit /b 1
build\validation\graph_inputs_abi_test.exe build\validation\graph-inputs.swp || exit /b 1
build\validation\culture_abi_test.exe build\validation\culture.swp || exit /b 1
build\validation\hdr_abi_test.exe shaders\hdr-abi.hlsl build\validation\hdr-abi.dxbc build\validation\hdr-graph.swp || exit /b 1
exit /b 0
