@echo off
setlocal
pushd "%~dp0.." || exit /b 1
if "%VSCMD_ARG_TGT_ARCH%"=="x86" goto build
if defined HEX_VS_ROOT goto setup
set "locator=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%locator%" for /f "usebackq delims=" %%v in (`"%locator%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "HEX_VS_ROOT=%%v"
:setup
if not exist "%HEX_VS_ROOT%\VC\Auxiliary\Build\vcvars32.bat" (
    echo Use an x86 Native Tools prompt or set HEX_VS_ROOT to the Visual Studio installation.
    goto fail
)
call "%HEX_VS_ROOT%\VC\Auxiliary\Build\vcvars32.bat" || goto fail
:build
if not exist build\hex mkdir build\hex
cl /nologo /std:c++17 /EHsc /permissive- /utf-8 /W4 /Isrc /O2 /MT /c /Fobuild\hex\ ^
 src\hex\core\CardSession.cpp src\hex\catalog\Catalog.cpp ^
 src\hex\acquisition\Acquisition.cpp src\hex\draft\Draft.cpp ^
 src\hex\effects\Effects.cpp src\hex\save\SaveCodec.cpp src\hex\world\FactsTracker.cpp || goto fail
lib /nologo /OUT:build\hex\hex_core.lib build\hex\CardSession.obj build\hex\Catalog.obj ^
 build\hex\Acquisition.obj build\hex\Draft.obj build\hex\Effects.obj build\hex\SaveCodec.obj build\hex\FactsTracker.obj || goto fail
cl /nologo /std:c++17 /EHsc /permissive- /utf-8 /W4 /Isrc /O2 /MT /Fobuild\hex\ /Febuild\hex\hex_tests.exe ^
 tests\hex\SessionTests.cpp build\hex\hex_core.lib || goto fail
build\hex\hex_tests.exe all config\HEXCore.ini || goto fail
popd
exit /b 0
:fail
popd
exit /b 1
