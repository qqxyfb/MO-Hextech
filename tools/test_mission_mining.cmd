@echo off
setlocal
pushd "%~dp0.." || exit /b 1
call tools\setup_msvc.cmd || goto fail
if not exist build\campaign-mining mkdir build\campaign-mining
set "hexCoreSources="
for /f "usebackq delims=" %%f in ("tools\core-sources.txt") do call set "hexCoreSources=%%hexCoreSources%% %%f"
if not defined hexCoreSources goto fail
cl /nologo /MP /EHsc /Od /std:c++20 /utf-8 /W4 /DNOMINMAX /MT /Isrc /Fobuild\campaign-mining\ /Febuild\campaign-mining\mining_tests.exe tests\hex\MissionMiningTests.cpp %hexCoreSources% || goto fail
build\campaign-mining\mining_tests.exe || goto fail
popd
exit /b 0
:fail
popd
exit /b 1
