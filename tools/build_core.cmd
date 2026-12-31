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
rem Core library stays /O2; compile its independent sources in parallel with /MP.
cl /MP /nologo /std:c++17 /EHsc /permissive- /utf-8 /W4 /Isrc /O2 /MT /c /Fobuild\hex\ %hexCoreSources% || goto fail
lib /nologo /OUT:build\hex\hex_core.lib %hexCoreObjs% || goto fail
rem SessionTests.cpp is a single 6.8k-line TU where /O2 backend codegen dominates.
rem Default to /Od for the test harness only; override with HEX_TEST_OPT=/O1 or /O2.
if not defined HEX_TEST_OPT set "HEX_TEST_OPT=/Od"
cl /nologo /std:c++17 /EHsc /permissive- /utf-8 /W4 /Isrc %HEX_TEST_OPT% /MT /Fobuild\hex\ /Febuild\hex\hex_tests.exe ^
 tests\hex\SessionTests.cpp build\hex\hex_core.lib || goto fail
build\hex\hex_tests.exe all config\HEXCore.ini || goto fail
popd
exit /b 0
:fail
popd
exit /b 1
