@echo off
setlocal
title Create Local Desk AI Voice Server Shortcut
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0server\create_desktop_shortcut.ps1"
set "SHORTCUT_EXIT_CODE=%ERRORLEVEL%"
echo.
if not "%SHORTCUT_EXIT_CODE%"=="0" echo Shortcut creation failed with exit code %SHORTCUT_EXIT_CODE%.
echo Press any key to close this window.
pause >nul
exit /b %SHORTCUT_EXIT_CODE%
