@echo off
rem Usage: build_runtime.cmd [integrated]
rem Builds HEXCore.dll and HEXCore.mix directly from third_party\starfall.
rem Output is always build\release\artifacts\integrated.
setlocal EnableExtensions
for %%i in ("%~dp0..") do set "ROOT=%%~fi"
pushd "%ROOT%" || exit /b 1
if not "%~1"=="" if /i not "%~1"=="integrated" (
    echo [init] usage: build_runtime.cmd [integrated]
    goto fail
)
set "OUT=%ROOT%\build\release"
set "ART=%OUT%\artifacts\integrated"
set "LOGS=%OUT%\logs"
set "VENDOR=%ROOT%\third_party\starfall"

echo [1/6] checking vendored Starfall source
if not exist "%VENDOR%\src\Starfall.cpp" (
    echo [deps] third_party\starfall missing
    goto fail
)
if not exist "%VENDOR%\references\Phobos\YRpp\TechnoClass.h" (
    echo [deps] third_party\starfall\references\Phobos\YRpp missing
    goto fail
)
if not exist "%ROOT%\src\hex\starfall\HexRuntime.cpp" (
    echo [deps] src\hex missing
    goto fail
)

echo [2/6] locating MSVC x86 toolchain
set "LOCATOR=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not defined HEX_VS_ROOT if exist "%LOCATOR%" for /f "usebackq delims=" %%v in (`"%LOCATOR%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "HEX_VS_ROOT=%%v"
if not exist "%HEX_VS_ROOT%\VC\Auxiliary\Build\vcvars32.bat" (
    echo [toolchain] set HEX_VS_ROOT to a Visual Studio installation with x86 tools
    goto fail
)
call "%HEX_VS_ROOT%\VC\Auxiliary\Build\vcvars32.bat" >nul || (echo [toolchain] vcvars32 failed & goto fail)

echo [3/6] preparing clean output tree
if not exist "%LOGS%" mkdir "%LOGS%" || goto fail
if exist "%ART%" rmdir /s /q "%ART%" || goto fail
mkdir "%ART%" || goto fail
if exist "%VENDOR%\build" rmdir /s /q "%VENDOR%\build" || goto fail

echo [4/6] building HEXCore.dll and HEXCore.mix
cl 2>&1 | findstr /i "Version" > "%LOGS%\toolset.txt"
if not exist "%ROOT%\tools\core-sources.txt" (
    echo [deps] tools\core-sources.txt missing
    goto fail
)
set "HEX_INC=/Isrc /I. /I..\..\src"
set "HEX_SRC="
for /f "usebackq delims=" %%f in ("%ROOT%\tools\core-sources.txt") do call set "HEX_SRC=%%HEX_SRC%% ..\..\%%f"
set "HEX_SRC=%HEX_SRC% ..\..\src\hex\starfall\HexRuntime.cpp"
pushd "%VENDOR%" || goto fail
call tools\module-sources.cmd || (popd & goto fail)
if not exist build\obj mkdir build\obj || (popd & goto fail)
call tools\build-lua.cmd build\obj\lua > "%LOGS%\integrated-lua.log" 2>&1 || (popd & goto fail)
call tools\build-resources.cmd build\obj build\HEXCore.mix > "%LOGS%\integrated-resources.log" 2>&1 || (popd & goto fail)
cl /MP4 /nologo /std:c++20 /EHsc /O2 /MT /LD /utf-8 /DSYR_VER=2 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /Ireferences\Phobos\YRpp %HEX_INC% /Fobuild\obj\ /Febuild\HEXCore.dll src\Starfall.cpp src\ResearchUI.cpp %starfallModules% %HEX_SRC% build\obj\lua\lua.lib build\obj\research.res /link /IMPLIB:build\obj\HEXCore.lib /INCREMENTAL:NO /OPT:REF /OPT:NOICF > "%LOGS%\integrated-cl.log" 2>&1 || (popd & goto fail)
copy /y build\HEXCore.dll "%ART%\HEXCore.dll" >nul || (popd & goto fail)
copy /y build\HEXCore.mix "%ART%\HEXCore.mix" >nul || (popd & goto fail)
popd

echo [5/6] copying configuration and audio
copy /y "%ROOT%\config\HEXCore.ini" "%ART%\HEXCore.ini" >nul || goto fail
if not exist "%ART%\MO-Hextech\Audio" mkdir "%ART%\MO-Hextech\Audio" || goto fail
xcopy /I /Y "%ROOT%\assets\audio\*.wav" "%ART%\MO-Hextech\Audio\" >nul || goto fail

echo [6/6] checking PE and collecting artifact manifest
dumpbin /headers "%ART%\HEXCore.dll" > "%LOGS%\integrated-headers.txt" || goto fail
findstr /i "14C machine" "%LOGS%\integrated-headers.txt" >nul || (echo [verify] HEXCore.dll is not x86 & goto fail)
findstr /i "machine subsystem" "%LOGS%\integrated-headers.txt" > "%LOGS%\integrated-pe.txt"
dumpbin /dependents "%ART%\HEXCore.dll" > "%OUT%\artifacts\integrated-dependents.txt" || goto fail
dumpbin /exports "%ART%\HEXCore.dll" > "%OUT%\artifacts\integrated-exports.txt" || goto fail
findstr /m /c:"HX_GetDisplayApiV1" "%OUT%\artifacts\integrated-exports.txt" >nul || (echo [verify] HX_GetDisplayApiV1 export missing & goto fail)
set "MANIFEST=%OUT%\manifest.txt"
> "%MANIFEST%" echo MO-Hextech runtime build manifest
>> "%MANIFEST%" echo starfall_base=661d1847a101a5b42f8a65a8e11c774df09e6afd
>> "%MANIFEST%" echo yrpp_base=8d7e43ef26add6bdf593a2469b64cf75e4a841f8
>> "%MANIFEST%" echo vs_root=%HEX_VS_ROOT%
>> "%MANIFEST%" type "%LOGS%\toolset.txt"
>> "%MANIFEST%" echo --- artifact: integrated ---
>> "%MANIFEST%" type "%LOGS%\integrated-pe.txt"
>> "%MANIFEST%" echo exports_file=artifacts\integrated-exports.txt
>> "%MANIFEST%" echo dependents_file=artifacts\integrated-dependents.txt
for /f "usebackq delims=" %%h in (`certutil -hashfile "%ART%\HEXCore.dll" SHA256 ^| findstr /r "^[0-9a-f][0-9a-f]*$"`) do >> "%MANIFEST%" echo dll_sha256=%%h
for /f "usebackq delims=" %%h in (`certutil -hashfile "%ART%\HEXCore.mix" SHA256 ^| findstr /r "^[0-9a-f][0-9a-f]*$"`) do >> "%MANIFEST%" echo mix_sha256=%%h
echo [ok] HEXCore built: %ART%
popd
exit /b 0

:fail
echo [fail] HEXCore build failed
popd
exit /b 1
