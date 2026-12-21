@echo off
rem One-shot release build: core tests, HEXCore, MOEE, formal and QA bundles.
rem Output is always build\release; this script never installs into a game folder.
setlocal EnableExtensions
for %%i in ("%~dp0..") do set "ROOT=%%~fi"
pushd "%ROOT%" || exit /b 1
set "RELEASE=%ROOT%\build\release"

echo [1/9] checking dependencies
where python >nul 2>nul || (echo [deps] python not found & goto fail)
if not exist "third_party\starfall\src\Starfall.cpp" (echo [deps] third_party\starfall missing & goto fail)
if not exist "third_party\starfall\references\Phobos\YRpp\TechnoClass.h" (echo [deps] YRpp headers missing & goto fail)
if not exist "third_party\moee\build-full.bat" (echo [deps] third_party\moee missing & goto fail)
if not exist "src\hex\starfall\HexRuntime.cpp" (echo [deps] src\hex missing & goto fail)
set "LOCATOR=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not defined HEX_VS_ROOT if exist "%LOCATOR%" for /f "usebackq delims=" %%v in (`"%LOCATOR%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "HEX_VS_ROOT=%%v"
if not exist "%HEX_VS_ROOT%\VC\Auxiliary\Build\vcvars32.bat" (
    echo [deps] MSVC x86 not found; set HEX_VS_ROOT to a Visual Studio installation with x86 tools
    goto fail
)
if not defined MOE_MINGW if exist "%USERPROFILE%\.h3caiwork\binaries\mingw-i686\mingw32\bin\g++.exe" set "MOE_MINGW=%USERPROFILE%\.h3caiwork\binaries\mingw-i686\mingw32\bin"
if not defined MOE_MINGW if exist "C:\Tools\msys64\mingw32\bin\g++.exe" set "MOE_MINGW=C:\Tools\msys64\mingw32\bin"
if not defined MOE_MINGW (
    echo [deps] MinGW i686 not found; set MOE_MINGW to its bin directory
    goto fail
)
if not exist "%MOE_MINGW%\g++.exe" (echo [deps] MOE_MINGW has no g++.exe & goto fail)
set "MINGW_MACHINE="
for /f "usebackq delims=" %%m in (`"%MOE_MINGW%\g++.exe" -dumpmachine`) do set "MINGW_MACHINE=%%m"
if not "%MINGW_MACHINE%"=="i686-w64-mingw32" (
    echo [deps] MOE_MINGW must be a 32-bit MinGW bin directory, got %MINGW_MACHINE%
    goto fail
)

echo [2/9] cleaning build\release
if exist "%RELEASE%" rmdir /s /q "%RELEASE%" || goto fail
mkdir "%RELEASE%\logs" || goto fail

echo [3/9] generating formal and QA card tables
python tools\foehn_catalog.py || goto fail
python tools\foehn_catalog.py --test-output "%RELEASE%\HEXCore-qa.ini" || goto fail

echo [4/9] building core and running tests
call tools\build_core.cmd || goto fail

echo [5/9] building HEXCore
call tools\build_runtime.cmd integrated || goto fail

echo [6/9] building MOEE
python tools\build_moee.py || goto fail

echo [7/9] packaging formal and QA bundles
python tools\build_moee.py --package-only release --ini config\HEXCore.ini || goto fail
python tools\build_moee.py --package-only release-qa --ini "%RELEASE%\HEXCore-qa.ini" || goto fail

echo [8/9] verifying packages and writing manifest
python tools\build_moee.py --verify-release || goto fail

echo [9/9] release bundles
for %%z in ("%RELEASE%\MO-Hextech-release.zip" "%RELEASE%\MO-Hextech-release-qa.zip") do (
    if not exist "%%~fz" (echo [verify] missing %%~nxz & goto fail)
    echo   %%~fz
)
type "%RELEASE%\SHA256SUMS.txt"
echo [ok] release output: %RELEASE%
popd
exit /b 0

:fail
echo [fail] release build failed
popd
exit /b 1
