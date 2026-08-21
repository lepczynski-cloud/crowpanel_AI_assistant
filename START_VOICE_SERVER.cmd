@echo off
setlocal
title Local Desk AI Voice Server

powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0server\start_voice_server.ps1"
set "VOICE_EXIT_CODE=%ERRORLEVEL%"

echo.
if not "%VOICE_EXIT_CODE%"=="0" (
  echo Voice setup or startup failed with exit code %VOICE_EXIT_CODE%.
  echo Review the first failed check above. For a clean rebuild, run:
  echo powershell.exe -NoProfile -ExecutionPolicy Bypass -File server\start_voice_server.ps1 -Rebuild
) else (
  echo Voice launcher finished normally.
)
echo.
echo Press any key to close this window.
pause >nul
exit /b %VOICE_EXIT_CODE%
