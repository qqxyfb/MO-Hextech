@echo off
setlocal
pushd "%~dp0" || exit /b 1
"%~dp0MO-Hextech\Bridge\HEX.LauncherInjector.exe" %*
set "RC=%ERRORLEVEL%"
if "%RC%"=="0" echo OK: Bridge injector finished. You can start a skirmish game in the client now.
if not "%RC%"=="0" echo Injection failed with code %RC%.
pause
popd
exit /b %RC%
