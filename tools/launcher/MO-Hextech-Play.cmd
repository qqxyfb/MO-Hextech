@echo off
setlocal DisableDelayedExpansion
"%~dp0MO-Hextech-Play.exe" --console %*
exit /b %errorlevel%
