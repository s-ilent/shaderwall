@echo off
rem Launch the installed build. It keeps its own copy, so rebuilds do not need
rem the running instance to be closed.
setlocal
set "APP=%LOCALAPPDATA%\ShaderWall\app"
if not exist "%APP%\ShaderWall.exe" (
  echo ShaderWall is not installed. Run build.cmd first.
  exit /b 1
)
start "" "%APP%\ShaderWall.exe" %*
exit /b 0
