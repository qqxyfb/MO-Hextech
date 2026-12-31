@echo off
setlocal
pushd "%~dp0.." || exit /b 1
call tools\setup_msvc.cmd || goto fail
if not exist build\hex\hex_core.lib (
    echo Run tools\build_core.cmd first.
    goto fail
)
if not exist build\campaign-storage mkdir build\campaign-storage
cl /nologo /EHsc /O2 /std:c++20 /utf-8 /W4 /DNOMINMAX /MT /Itests\hex\campaign /Isrc /Ithird_party\starfall\src /Fobuild\campaign-storage\ /Febuild\campaign-storage\health_tests.exe tests\hex\MissionHealthTests.cpp build\hex\hex_core.lib || goto fail
build\campaign-storage\health_tests.exe || goto fail
popd
exit /b 0
:fail
popd
exit /b 1
