@echo off
setlocal
cd /d "%~dp0"
if not exist validation mkdir validation
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src tests\editor_test.cpp /Fe:validation\editor_test.exe || exit /b 1
validation\editor_test.exe "validation\editor-model-%RANDOM%-%RANDOM%.tmp" || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src tests\library_test.cpp /Fe:validation\library_test.exe || exit /b 1
validation\library_test.exe "validation\library-model-%RANDOM%-%RANDOM%.tmp" || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src tests\theme_test.cpp /Fe:validation\theme_test.exe || exit /b 1
validation\theme_test.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src tests\gallery_test.cpp /Fe:validation\gallery_test.exe || exit /b 1
validation\gallery_test.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src tests\diagnostic_test.cpp /Fe:validation\diagnostic_test.exe || exit /b 1
validation\diagnostic_test.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src tests\editor_layout_test.cpp /Fe:validation\editor_layout_test.exe || exit /b 1
validation\editor_layout_test.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src tests\ui_layout_test.cpp /Fe:validation\ui_layout_test.exe || exit /b 1
validation\ui_layout_test.exe || exit /b 1
set "IMGUI=third_party\imgui"
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src /I "%IMGUI%" tests\ui_imgui_test.cpp "%IMGUI%\imgui.cpp" "%IMGUI%\imgui_draw.cpp" "%IMGUI%\imgui_tables.cpp" "%IMGUI%\imgui_widgets.cpp" "%IMGUI%\misc\cpp\imgui_stdlib.cpp" /Fe:validation\ui_imgui_test.exe || exit /b 1
validation\ui_imgui_test.exe || exit /b 1
if not exist ShaderWallSettings.exe (
 echo Build ShaderWallSettings.exe with build_settings.cmd first.
 exit /b 1
)
start "" /wait ShaderWallSettings.exe --self-test-import || exit /b 1
echo PASS: hidden ImGui WARP draw, preview pixels, shader replacement, diagnostics mapping, library, offline imports, appearance presets and gallery cache. No desktop capture or settings changes.
exit /b 0
