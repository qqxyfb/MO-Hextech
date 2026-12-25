@echo off
setlocal
pushd "%~dp0" || exit /b 1
"%~dp0MO-Hextech\Bridge\HEX.LauncherInjector.exe" %*
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" pause
popd
exit /b %RC%
