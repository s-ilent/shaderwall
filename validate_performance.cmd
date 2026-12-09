@echo off
setlocal
cd /d "%~dp0"
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
if /i not "%~3"=="--cpu-owned" (
  build\validation\performance_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED performance:performance_test:1
)
if /i not "%~3"=="--cpu-owned" (
  build\validation\visibility_test.exe || exit /b 1
  echo SW_VERIFY_EXECUTED performance:visibility_test:1
)
build\validation\visibility_win_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED performance:visibility_win_test:1
build\validation\performance_win_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED performance:performance_win_test:1
rem Build the fixture if needed, and never rely on an older test executable.
if not exist build\validation\fixture.swp (
  call validate_graph.cmd --already-built || exit /b 1
)
build\validation\graph_abi_test.exe build\validation\fixture.swp --aggregate-timing || exit /b 1
echo SW_VERIFY_EXECUTED performance:graph_abi_test:1
echo Performance policy validation complete. No desktop changes.
