@echo off
setlocal
cd /d "%~dp0"
if not exist "references\Phobos\YRpp\TechnoClass.h" (
    git submodule update --init -- references/Phobos/YRpp
    if errorlevel 1 (
        echo Could not fetch YRpp. Install Git and build from a Git clone.
        exit /b 1
    )
)
call tools\module-sources.cmd
call tools\msvc-x86.cmd || exit /b 1
if not exist build\obj mkdir build\obj || exit /b 1
call tools\build-lua.cmd build\obj\lua || exit /b 1
call tools\build-resources.cmd build\obj build\Starfall.mix || exit /b 1
cl /nologo /std:c++20 /EHsc /O2 /MT /LD /utf-8 /DSYR_VER=2 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /Ireferences\Phobos\YRpp /Fobuild\obj\ /Febuild\Starfall.dll src\Starfall.cpp src\ResearchUI.cpp %starfallModules% build\obj\lua\lua.lib build\obj\research.res /link /IMPLIB:build\obj\Starfall.lib /INCREMENTAL:NO /OPT:REF /OPT:NOICF
if errorlevel 1 exit /b 1
tar.exe -caf build\obj\Starfall-runtime.zip -C build Starfall.dll Starfall.mix || exit /b 1
move /y build\obj\Starfall-runtime.zip build\Starfall-runtime.zip >nul || exit /b 1
