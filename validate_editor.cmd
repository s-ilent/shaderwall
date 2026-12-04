@echo off
setlocal
cd /d "%~dp0"
if not exist validation mkdir validation
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src tests\editor_test.cpp /Fe:validation\editor_test.exe || exit /b 1
validation\editor_test.exe "validation\editor-model-%RANDOM%-%RANDOM%.tmp" || exit /b 1
if not exist ShaderWallSettings.exe (
 echo Build ShaderWallSettings.exe with build_settings.cmd first.
 exit /b 1
)
start "" /wait ShaderWallSettings.exe --self-test || exit /b 1
echo PASS: hidden ImGui WARP draw, preview pixels, shader replacement and diagnostics mapping. No desktop capture or settings changes.
exit /b 0
