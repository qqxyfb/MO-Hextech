@echo off
rem Usage: build_runtime.cmd [fresh-build-name] [integrated]
setlocal EnableExtensions
for %%i in ("%~dp0..") do set "ROOT=%%~fi"
pushd "%ROOT%" || exit /b 1
set "BUILD_NAME=%~1"
if not defined BUILD_NAME set "BUILD_NAME=runtime-%RANDOM%-%RANDOM%"
powershell.exe -NoProfile -NonInteractive -Command "if ($env:BUILD_NAME -notmatch '^[A-Za-z0-9][A-Za-z0-9_-]{0,60}$') {exit 1}; if ((Test-Path -LiteralPath build) -and ((Get-Item -Force -LiteralPath build).Attributes -band [IO.FileAttributes]::ReparsePoint)) {exit 1}" || (echo [init] unsafe build name or build directory & exit /b 2)
set "OUT=%ROOT%\build\%BUILD_NAME%"
if exist "%OUT%" (echo [init] output exists, choose a fresh name & exit /b 3)
mkdir "%OUT%" || exit /b 4
set "SF_COMMIT=661d1847a101a5b42f8a65a8e11c774df09e6afd"
set "YRPP_COMMIT=8d7e43ef26add6bdf593a2469b64cf75e4a841f8"

echo [1/6] checking dependencies
if not exist "repos\starfall\src\Starfall.cpp" (
    echo [deps] repos\starfall missing. See third_party\README.md
    exit /b 10
)
set "SF_HEAD="
for /f "usebackq delims=" %%i in (`git -C repos\starfall rev-parse HEAD 2^>nul`) do set "SF_HEAD=%%i"
if not "%SF_HEAD%"=="%SF_COMMIT%" (
    echo [deps] Starfall HEAD %SF_HEAD% does not match %SF_COMMIT%
    exit /b 11
)
if not exist "repos\starfall\references\Phobos\YRpp\TechnoClass.h" (
    echo [deps] YRpp submodule missing
    exit /b 12
)
set "YRPP_HEAD="
for /f "usebackq delims=" %%i in (`git -C repos\starfall\references\Phobos\YRpp rev-parse HEAD 2^>nul`) do set "YRPP_HEAD=%%i"
if not "%YRPP_HEAD%"=="%YRPP_COMMIT%" (
    echo [deps] YRpp HEAD %YRPP_HEAD% does not match %YRPP_COMMIT%
    exit /b 13
)
set "DIRTY="
for /f "usebackq delims=" %%i in (`git -C repos\starfall status --porcelain 2^>nul`) do set "DIRTY=1"
if defined DIRTY (
    echo [deps] repos\starfall has local changes
    exit /b 14
)
set "DIRTY="
for /f "usebackq delims=" %%i in (`git -C repos\starfall\references\Phobos\YRpp status --porcelain 2^>nul`) do set "DIRTY=1"
if defined DIRTY (
    echo [deps] YRpp has local changes
    exit /b 15
)

echo [2/6] locating MSVC x86 toolchain
set "LOCATOR=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not defined HEX_VS_ROOT if exist "%LOCATOR%" for /f "usebackq delims=" %%v in (`"%LOCATOR%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "HEX_VS_ROOT=%%v"
if not exist "%HEX_VS_ROOT%\VC\Auxiliary\Build\vcvars32.bat" (
    echo [toolchain] set HEX_VS_ROOT to a Visual Studio installation with x86 tools
    exit /b 20
)
call "%HEX_VS_ROOT%\VC\Auxiliary\Build\vcvars32.bat" >nul || (echo [toolchain] vcvars32 failed & exit /b 21)

echo [3/6] preparing build tree in "%OUT%\src"
if not exist "%OUT%\logs" mkdir "%OUT%\logs" || exit /b 30
if not exist "%OUT%\artifacts\baseline" mkdir "%OUT%\artifacts\baseline" || exit /b 31
mkdir "%OUT%\src\references\Phobos\YRpp" || exit /b 32
git -C repos\starfall archive --format=tar HEAD -o "%OUT%\starfall-src.tar" || exit /b 33
"%SystemRoot%\System32\tar.exe" -xf "build\%BUILD_NAME%\starfall-src.tar" -C "build\%BUILD_NAME%\src" || exit /b 34
del /q "%OUT%\starfall-src.tar" >nul 2>&1
git -C repos\starfall\references\Phobos\YRpp archive --format=tar HEAD -o "%OUT%\yrpp-src.tar" || exit /b 35
"%SystemRoot%\System32\tar.exe" -xf "build\%BUILD_NAME%\yrpp-src.tar" -C "build\%BUILD_NAME%\src\references\Phobos\YRpp" || exit /b 36
del /q "%OUT%\yrpp-src.tar" >nul 2>&1
cl 2>&1 | findstr /i "Version" > "%OUT%\logs\toolset.txt"

if /i "%~2"=="integrated" goto integrated
echo [4/6] building unmodified upstream baseline
call :build_tree "%OUT%\src" "%OUT%\artifacts\baseline" baseline Starfall.dll Starfall.mix
if errorlevel 1 exit /b %errorlevel%

:integrated
echo [5/6] patches / integrated build
if exist "patches\*.patch" goto have_patches
echo no patch files present; integrated build skipped > "%OUT%\logs\patches.txt"
goto after_patches

:have_patches
mkdir "%OUT%\src-integrated\references\Phobos\YRpp" || exit /b 40
git -C repos\starfall archive --format=tar HEAD -o "%OUT%\starfall-src.tar" || exit /b 41
"%SystemRoot%\System32\tar.exe" -xf "build\%BUILD_NAME%\starfall-src.tar" -C "build\%BUILD_NAME%\src-integrated" || exit /b 42
del /q "%OUT%\starfall-src.tar" >nul 2>&1
git -C repos\starfall\references\Phobos\YRpp archive --format=tar HEAD -o "%OUT%\yrpp-src.tar" || exit /b 43
"%SystemRoot%\System32\tar.exe" -xf "build\%BUILD_NAME%\yrpp-src.tar" -C "build\%BUILD_NAME%\src-integrated\references\Phobos\YRpp" || exit /b 44
del /q "%OUT%\yrpp-src.tar" >nul 2>&1
echo patch list:> "%OUT%\logs\patches.txt"
set "GIT_CEILING_DIRECTORIES=%OUT%"
pushd "%OUT%\src-integrated" || exit /b 45
for %%p in ("%ROOT%\patches\*.patch") do (
    git apply --check "%%p" || (echo [patches] cannot apply %%~nxp & popd & exit /b 46)
    git apply "%%p" || (echo [patches] apply failed %%~nxp & popd & exit /b 47)
    echo   %%~nxp>> "%OUT%\logs\patches.txt"
)
popd
set "GIT_CEILING_DIRECTORIES="
findstr /m /c:"HEXCore_OnTAction" "build\%BUILD_NAME%\src-integrated\src\Starfall.cpp" >nul || (echo [patches] patch marker missing & exit /b 49)
findstr /m /c:"HexRuntime::onFrame" "build\%BUILD_NAME%\src-integrated\src\Starfall.cpp" >nul || (echo [patches] adapter marker missing & exit /b 49)
xcopy /E /I /Q /Y "src\hex" "build\%BUILD_NAME%\src-integrated\src\hex" >nul || (echo [stage] failed to copy src\hex & exit /b 50)
if not exist "%OUT%\artifacts\integrated" mkdir "%OUT%\artifacts\integrated" || exit /b 48
call :build_tree "%OUT%\src-integrated" "%OUT%\artifacts\integrated" integrated HEXCore.dll HEXCore.mix
if errorlevel 1 exit /b %errorlevel%
copy /y "%ROOT%\config\HEXCore.ini" "%OUT%\artifacts\integrated\HEXCore.ini" >nul || exit /b 51
xcopy /I /Y "%ROOT%\assets\audio\*.wav" "%OUT%\artifacts\integrated\MO-Hextech\Audio\" >nul || exit /b 52

:after_patches
echo [6/6] collecting artifact manifest
set "MANIFEST=%OUT%\manifest.txt"
> "%MANIFEST%" echo MO-Hextech runtime build manifest
>> "%MANIFEST%" echo starfall_commit=%SF_COMMIT%
>> "%MANIFEST%" echo yrpp_commit=%YRPP_COMMIT%
>> "%MANIFEST%" echo vs_root=%HEX_VS_ROOT%
>> "%MANIFEST%" type "%OUT%\logs\toolset.txt"
>> "%MANIFEST%" type "%OUT%\logs\patches.txt"
if exist "%OUT%\artifacts\baseline\Starfall.dll" call :artifact_info baseline Starfall.dll Starfall.mix
if exist "%OUT%\artifacts\integrated\HEXCore.dll" call :artifact_info integrated HEXCore.dll HEXCore.mix

set "DIRTY="
for /f "usebackq delims=" %%i in (`git -C repos\starfall status --porcelain 2^>nul`) do set "DIRTY=1"
if defined DIRTY (echo [verify] repos\starfall changed during build & exit /b 60)
set "DIRTY="
for /f "usebackq delims=" %%i in (`git -C repos\starfall\references\Phobos\YRpp status --porcelain 2^>nul`) do set "DIRTY=1"
if defined DIRTY (echo [verify] YRpp changed during build & exit /b 61)
>> "%MANIFEST%" echo original_checkout=clean
echo [ok] manifest: %MANIFEST%
popd
exit /b 0

:build_tree
set "SRC=%~1"
set "ART=%~2"
set "LABEL=%~3"
set "DLLNAME=%~4"
set "MIXNAME=%~5"
set "HEX_INC="
set "HEX_SRC="
if /i "%LABEL%"=="integrated" (
    set "HEX_INC=/Isrc"
    set "HEX_SRC=src\hex\core\CardSession.cpp src\hex\catalog\Catalog.cpp src\hex\acquisition\Acquisition.cpp src\hex\draft\Draft.cpp src\hex\effects\Effects.cpp src\hex\save\SaveCodec.cpp src\hex\world\FactsTracker.cpp src\hex\starfall\HexRuntime.cpp"
)
pushd "%SRC%" || exit /b 70
call tools\module-sources.cmd || (popd & exit /b 71)
if not exist build\obj mkdir build\obj
call tools\build-lua.cmd build\obj\lua > "%OUT%\logs\%LABEL%-lua.log" 2>&1 || (popd & exit /b 72)
call tools\build-resources.cmd build\obj build\%MIXNAME% > "%OUT%\logs\%LABEL%-resources.log" 2>&1 || (popd & exit /b 73)
cl /MP4 /nologo /std:c++20 /EHsc /O2 /MT /LD /utf-8 /DSYR_VER=2 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /Ireferences\Phobos\YRpp %HEX_INC% /Fobuild\obj\ /Febuild\%DLLNAME% src\Starfall.cpp src\ResearchUI.cpp %starfallModules% %HEX_SRC% build\obj\lua\lua.lib build\obj\research.res /link /IMPLIB:build\obj\%DLLNAME:.dll=.lib% /INCREMENTAL:NO /OPT:REF /OPT:NOICF > "%OUT%\logs\%LABEL%-cl.log" 2>&1 || (popd & exit /b 74)
copy /y build\%DLLNAME% "%ART%\%DLLNAME%" >nul || (popd & exit /b 75)
copy /y build\%MIXNAME% "%ART%\%MIXNAME%" >nul || (popd & exit /b 76)
popd
exit /b 0

:artifact_info
set "LABEL=%~1"
set "DLLNAME=%~2"
set "MIXNAME=%~3"
set "DLL=build\%BUILD_NAME%\artifacts\%LABEL%\%DLLNAME%"
set "MIX=build\%BUILD_NAME%\artifacts\%LABEL%\%MIXNAME%"
dumpbin /headers "%DLL%" > "%OUT%\logs\%LABEL%-headers.txt"
findstr /i "machine subsystem" "build\%BUILD_NAME%\logs\%LABEL%-headers.txt" > "build\%BUILD_NAME%\logs\%LABEL%-pe.txt"
dumpbin /dependents "%DLL%" > "%OUT%\artifacts\%LABEL%-dependents.txt"
dumpbin /exports "%DLL%" > "%OUT%\artifacts\%LABEL%-exports.txt"
>> "%MANIFEST%" echo --- artifact: %LABEL% ---
>> "%MANIFEST%" type "%OUT%\logs\%LABEL%-pe.txt"
>> "%MANIFEST%" echo exports_file=artifacts\%LABEL%-exports.txt
>> "%MANIFEST%" echo dependents_file=artifacts\%LABEL%-dependents.txt
for /f "usebackq delims=" %%h in (`certutil -hashfile "%DLL%" SHA256 ^| findstr /r "^[0-9a-f][0-9a-f]*$"`) do >> "%MANIFEST%" echo dll_sha256=%%h
for /f "usebackq delims=" %%h in (`certutil -hashfile "%MIX%" SHA256 ^| findstr /r "^[0-9a-f][0-9a-f]*$"`) do >> "%MANIFEST%" echo mix_sha256=%%h
exit /b 0

