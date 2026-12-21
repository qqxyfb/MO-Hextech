@echo off
setlocal
rc /nologo /fo "%~1\research.res" assets\research\ui.rc || exit /b 1
cl /nologo /std:c++20 /EHsc /MT /utf-8 /Fo"%~1\pack-resources.obj" /Fe"%~1\pack-resources.exe" tools\pack-resources.cpp || exit /b 1
"%~1\pack-resources.exe" "%~2.tmp" || exit /b 1
move /y "%~2.tmp" "%~2" >nul || exit /b 1
