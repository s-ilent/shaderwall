@echo off
rem Remove generated build and staging trees. Never touches source directories.
setlocal
cd /d "%~dp0"
for %%D in (build dist validation) do (
  if exist "%%D" (
    rmdir /s /q "%%D"
    if exist "%%D" (
      echo Could not remove %%D
      exit /b 1
    )
  )
)
exit /b 0
