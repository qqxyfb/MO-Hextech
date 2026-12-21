@echo off
setlocal EnableExtensions
pushd "%~dp0.." || exit /b 1
call "%~dp0setup_msvc.cmd" || goto fail
:build
if not exist build\hex mkdir build\hex
if not exist tools\core-sources.txt (
    echo Missing tools\core-sources.txt
    goto fail
)
set "hexCoreSources="
set "hexCoreObjs="
for /f "usebackq delims=" %%f in ("tools\core-sources.txt") do (
    call set "hexCoreSources=%%hexCoreSources%% %%f"
    call set "hexCoreObjs=%%hexCoreObjs%% build\hex\%%~nf.obj"
)
cl /nologo /std:c++17 /EHsc /permissive- /utf-8 /W4 /Isrc /O2 /MT /c /Fobuild\hex\ %hexCoreSources% || goto fail
lib /nologo /OUT:build\hex\hex_core.lib %hexCoreObjs% || goto fail
cl /nologo /std:c++17 /EHsc /permissive- /utf-8 /W4 /Isrc /O2 /MT /Fobuild\hex\ /Febuild\hex\hex_tests.exe ^
 tests\hex\SessionTests.cpp build\hex\hex_core.lib || goto fail
build\hex\hex_tests.exe all config\HEXCore.ini || goto fail
popd
exit /b 0
:fail
popd
exit /b 1
