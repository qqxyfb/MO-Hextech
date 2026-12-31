@echo off
rem Usage: build_runtime.cmd [integrated|gpucheck] [clean]
rem Builds HEXCore.dll and HEXCore.mix directly from third_party\starfall.
rem gpucheck is isolated in work\gpucheck and third_party\starfall\build\gpucheck, never in release artifacts.
rem Incremental by default (keeps .obj/Lua/resource cache in third_party\starfall\build).
rem Pass "clean" as second argument or set HEX_CLEAN=1 to force a full rebuild.
setlocal EnableExtensions
for %%i in ("%~dp0..") do set "ROOT=%%~fi"
pushd "%ROOT%" || exit /b 1
if not "%~1"=="" if /i not "%~1"=="integrated" if /i not "%~1"=="gpucheck" (
    echo [init] usage: build_runtime.cmd [integrated or gpucheck] [clean]
    goto fail
)
if not "%~2"=="" if /i not "%~2"=="clean" (
    echo [init] usage: build_runtime.cmd [integrated or gpucheck] [clean]
    goto fail
)
set "OUT=%ROOT%\build\release"
set "ART=%OUT%\artifacts\integrated"
set "BIN=build"
set "HEX_RT_MODE=integrated"
set "HEX_RT_CLEAN=0"
if defined HEX_CLEAN if not "%HEX_CLEAN%"=="0" set "HEX_RT_CLEAN=1"
if /i "%~2"=="clean" set "HEX_RT_CLEAN=1"
set "HEX_RUNTIME_FLAGS="
if /i "%~1"=="gpucheck" (
    set "OUT=%ROOT%\work\gpucheck"
    set "ART=%ROOT%\work\builds\gpucheck"
    set "BIN=build\gpucheck"
    set "HEX_RT_MODE=gpucheck"
    set "HEX_RUNTIME_FLAGS=/DHEX_TEST_INPUT /DHEX_GPU_DIAGNOSTIC"
)
if defined HEX_EXTRA_FLAGS set "HEX_RUNTIME_FLAGS=%HEX_RUNTIME_FLAGS% %HEX_EXTRA_FLAGS%"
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
if not exist "%ROOT%\tools\runtime_compile.py" (
    echo [deps] tools\runtime_compile.py missing
    goto fail
)

echo [2/6] locating MSVC x86 toolchain
call "%ROOT%\tools\setup_msvc.cmd" || goto fail

echo [3/6] preparing output tree (object cache kept)
if not exist "%LOGS%" mkdir "%LOGS%" || goto fail
if /i not "%~1"=="gpucheck" if exist "%ART%" rmdir /s /q "%ART%" || goto fail
if not exist "%ART%" mkdir "%ART%" || goto fail
if not exist "%OUT%\artifacts" mkdir "%OUT%\artifacts" || goto fail

echo [4/6] building HEXCore.dll and HEXCore.mix (incremental)
cl 2>&1 | findstr /i "Version" > "%LOGS%\toolset.txt"
if not exist "%ROOT%\tools\core-sources.txt" (
    echo [deps] tools\core-sources.txt missing
    goto fail
)
set "HEX_INC=/Isrc /I. /I..\..\src"
set "HEX_SRC="
for /f "usebackq delims=" %%f in ("%ROOT%\tools\core-sources.txt") do call set "HEX_SRC=%%HEX_SRC%% ..\..\%%f"
set "HEX_SRC=%HEX_SRC% ..\..\src\hex\starfall\HexRuntime.cpp"
set "HEX_RT_ROOT=%ROOT%"
set "HEX_RT_VENDOR=%VENDOR%"
set "HEX_RT_BIN=%BIN%"
set "HEX_RT_LOGS=%LOGS%"
pushd "%VENDOR%" || goto fail
call tools\module-sources.cmd || (popd & goto fail)
python "%ROOT%\tools\runtime_compile.py" || (popd & goto fail)
copy /y %BIN%\HEXCore.dll "%ART%\HEXCore.dll" >nul || (popd & goto fail)
copy /y %BIN%\HEXCore.mix "%ART%\HEXCore.mix" >nul || (popd & goto fail)
popd

echo [5/6] copying configuration and audio
copy /y "%ROOT%\config\HEXCore.ini" "%ART%\HEXCore.ini" >nul || goto fail
if not exist "%ART%\MO-Hextech\Audio" mkdir "%ART%\MO-Hextech\Audio" || goto fail
xcopy /I /Y "%ROOT%\assets\audio\*.wav" "%ART%\MO-Hextech\Audio\" >nul || goto fail

echo [6/6] checking PE and collecting artifact manifest
dumpbin /headers "%ART%\HEXCore.dll" > "%LOGS%\integrated-headers.txt" || goto fail
type "%LOGS%\integrated-headers.txt" | findstr /i "14C machine" >nul || (echo [verify] HEXCore.dll is not x86 & goto fail)
type "%LOGS%\integrated-headers.txt" | findstr /i "machine subsystem" > "%LOGS%\integrated-pe.txt"
dumpbin /dependents "%ART%\HEXCore.dll" > "%OUT%\artifacts\integrated-dependents.txt" || goto fail
dumpbin /exports "%ART%\HEXCore.dll" > "%OUT%\artifacts\integrated-exports.txt" || goto fail
type "%OUT%\artifacts\integrated-exports.txt" | findstr /c:"HX_GetDisplayApiV1" >nul || (echo [verify] HX_GetDisplayApiV1 export missing & goto fail)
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
