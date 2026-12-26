@echo off
setlocal
pushd "%~dp0.." || exit /b 1
call tools\setup_msvc.cmd || goto fail
if not exist build\perf mkdir build\perf
cl /nologo /EHsc /O2 /std:c++17 /utf-8 /W4 /DNOMINMAX /MT /Isrc /Ithird_party\moee\src /Fobuild\perf\ /Febuild\perf\frame_perf.exe tests\hex\FramePerfTests.cpp src\hex\world\FactsTracker.cpp || goto fail
build\perf\frame_perf.exe || goto fail
popd
exit /b 0
:fail
popd
exit /b 1
