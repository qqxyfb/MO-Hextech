@echo off
setlocal
pwsh.exe -NoProfile -File "%~dp0playtest.ps1" %*
if errorlevel 1 (
    pause
    exit /b 1
)
