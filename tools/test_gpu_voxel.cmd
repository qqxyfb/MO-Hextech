@echo off
setlocal
pushd "%~dp0.." || exit /b 1
call tools\setup_msvc.cmd || goto fail
if not exist build\perf mkdir build\perf
cl /nologo /EHsc /O2 /std:c++20 /utf-8 /MT /DNOMINMAX /Fobuild\perf\ /Febuild\perf\GpuVoxel.exe tests\hex\GpuVoxel.cpp d3d11.lib d3dcompiler.lib user32.lib || goto fail
build\perf\GpuVoxel.exe %* || goto fail
popd
exit /b 0
:fail
popd
exit /b 1
