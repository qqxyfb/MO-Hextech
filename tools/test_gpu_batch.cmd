@echo off
setlocal
pushd "%~dp0.." || exit /b 1
call tools\setup_msvc.cmd || goto fail
if not exist build\perf mkdir build\perf
cl /nologo /EHsc /O2 /std:c++20 /utf-8 /MT /DNOMINMAX /DSYR_VER=2 /D_CRT_SECURE_NO_WARNINGS /Ithird_party\starfall\references\Phobos\YRpp /Ithird_party\starfall\src /Fobuild\perf\ /Febuild\perf\GpuBatch.exe tests\hex\GpuBatch.cpp d3d11.lib d3dcompiler.lib || goto fail
build\perf\GpuBatch.exe %* || goto fail
popd
exit /b 0
:fail
popd
exit /b 1
