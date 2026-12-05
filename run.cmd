@echo off
rem Launch the newest installed build. Anything started this way keeps its own
rem copy, so rebuilds do not need the instance to be closed.
setlocal
set "CURRENT=%LOCALAPPDATA%\ShaderWall\app\current.txt"
if not exist "%CURRENT%" (
  echo No install found. Run build.cmd first.
  exit /b 1
)
set /p TARGET=<"%CURRENT%"
if not exist "%TARGET%\ShaderWall.exe" (
  echo Install %TARGET% is missing; run build.cmd.
  exit /b 1
)
start "" "%TARGET%\ShaderWall.exe" %*
exit /b 0
