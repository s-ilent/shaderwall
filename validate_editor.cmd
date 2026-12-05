@echo off
setlocal
cd /d "%~dp0"
if not exist build\obj mkdir build\obj
if not exist build\validation mkdir build\validation
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src /Fo:build\obj\ tests\editor_test.cpp /Fe:build\validation\editor_test.exe || exit /b 1
build\validation\editor_test.exe "build\validation\editor-model-%RANDOM%-%RANDOM%.tmp" || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src /Fo:build\obj\ tests\library_test.cpp /Fe:build\validation\library_test.exe || exit /b 1
build\validation\library_test.exe "build\validation\library-model-%RANDOM%-%RANDOM%.tmp" || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src /Fo:build\obj\ tests\theme_test.cpp /Fe:build\validation\theme_test.exe || exit /b 1
build\validation\theme_test.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src /Fo:build\obj\ tests\gallery_test.cpp /Fe:build\validation\gallery_test.exe || exit /b 1
build\validation\gallery_test.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src /Fo:build\obj\ tests\diagnostic_test.cpp /Fe:build\validation\diagnostic_test.exe || exit /b 1
build\validation\diagnostic_test.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src /Fo:build\obj\ tests\editor_layout_test.cpp /Fe:build\validation\editor_layout_test.exe || exit /b 1
build\validation\editor_layout_test.exe || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /I src /Fo:build\obj\ tests\ui_layout_test.cpp /Fe:build\validation\ui_layout_test.exe || exit /b 1
build\validation\ui_layout_test.exe || exit /b 1
set "IMGUI=third_party\imgui"
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /I src /I "%IMGUI%" /Fo:build\obj\ tests\ui_imgui_test.cpp "%IMGUI%\imgui.cpp" "%IMGUI%\imgui_draw.cpp" "%IMGUI%\imgui_tables.cpp" "%IMGUI%\imgui_widgets.cpp" "%IMGUI%\misc\cpp\imgui_stdlib.cpp" /Fe:build\validation\ui_imgui_test.exe || exit /b 1
build\validation\ui_imgui_test.exe || exit /b 1
if not exist build\bin\ShaderWallSettings.exe (
 echo Build the settings editor with build.cmd or build_settings.cmd first.
 exit /b 1
)
if not exist build\bin\shaders\static-gradient.glsl (
 echo build\bin is missing the bundled shaders. Run build.cmd.
 exit /b 1
)
if not exist build\bin\fixtures\graph.json (
 echo build\bin is missing the test fixtures. Run build.cmd.
 exit /b 1
)
start "" /wait build\bin\ShaderWallSettings.exe --self-test-import || exit /b 1
echo PASS: hidden ImGui WARP draw, preview pixels, shader replacement, diagnostics mapping, library, offline imports, appearance presets and gallery cache. No desktop capture or settings changes.
exit /b 0
