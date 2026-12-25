@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0MO-Hextech\tools\uninstall_bundle.ps1" %*
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    pause
    exit /b %RC%
)
(goto) 2>nul & del "%~f0"
