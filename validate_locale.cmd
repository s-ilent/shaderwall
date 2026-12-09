@echo off
setlocal
cd /d "%~dp0"
if /i not "%~1"=="--already-built" (
  call build.cmd --build-only || exit /b 1
)
if not defined SHADERWALL_PYTHON set "SHADERWALL_PYTHON=python.exe"
rem Catalogue fixtures are compiled .mo assets, so this gate needs no GNU
rem gettext on the build machine. locale_test copies them into scratch space
rem because it also writes a Unicode-named catalogue beside them.
set "SCRATCH=build\validation\locale-catalogues"
if exist "%SCRATCH%" rmdir /s /q "%SCRATCH%"
mkdir "%SCRATCH%" || exit /b 1
copy /y tests\locale\*.mo "%SCRATCH%" >nul || exit /b 1
copy /y nul "%SCRATCH%\bad.mo" >nul
build\validation\locale_label_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED locale:locale_label_test:1
build\validation\locale_test.exe "%SCRATCH%" || exit /b 1
echo SW_VERIFY_EXECUTED locale:locale_test:1
rem Preference persistence, manifest discovery and resolution rules. No window,
rem no desktop interaction and no global locale change.
build\validation\language_model_test.exe "%SCRATCH%\work" tests\locale || exit /b 1
echo SW_VERIFY_EXECUTED locale:language_model_test:1
rem The native string table is a compiled resource, not source: this renders the
rem tray and dialog text and proves English is always present in a binary.
build\validation\native_strings_test.exe || exit /b 1
echo SW_VERIFY_EXECUTED locale:native_strings_test:1
rem Every catalogue must load through the runtime that will read it, and must
rem keep its .po source so a reviewer can reproduce and diff it. The fixtures
rem always run; locales\ is checked only once product translations exist, so
rem packaging cannot ship a catalogue nobody validated.
build\validation\locale_catalog_check.exe tests\locale || exit /b 1
echo SW_VERIFY_EXECUTED locale:locale_catalog_check:1
if exist locales (
  build\validation\locale_catalog_check.exe locales --allow-empty || exit /b 1
  echo SW_VERIFY_EXECUTED locale:locale_catalog_check:2
)
rem A release that ships translations must not pass by being unable to check
rem them, so product catalogues are compiled and validated here as well.
"%SHADERWALL_PYTHON%" tools\locale_catalogs.py verify || exit /b 1
rem A committed fixture that no longer matches its .po source is drift.
"%SHADERWALL_PYTHON%" tools\locale_fixtures.py check || exit /b 1
if /i not "%~2"=="--discovery-owned" (
  "%SHADERWALL_PYTHON%" tools\test_locale_fixtures.py || exit /b 1
  rem The catalogue gate must reject location comments and must not depend on
  rem GNU gettext being installed.
  "%SHADERWALL_PYTHON%" tools\test_locale_catalogs.py || exit /b 1
  rem Display text that bypasses the localisation helpers must not grow.
  "%SHADERWALL_PYTHON%" tools\locale_audit.py --check tools\locale_literals.txt || exit /b 1
  "%SHADERWALL_PYTHON%" tools\test_locale_audit.py || exit /b 1
  rem The whole extract, merge, verify and compile pipeline. It skips itself
  rem when GNU gettext is not installed.
  "%SHADERWALL_PYTHON%" tools\test_locale_pipeline.py || exit /b 1
)
rmdir /s /q "%SCRATCH%"
echo Localisation validation complete. Catalogue identity, English fallback and language preference. This is not a complete product localisation.
exit /b 0
