@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0install_rodin_drivers.ps1" %*
set ERR=%ERRORLEVEL%
echo.
if %ERR% neq 0 (
    echo [FAILED] Installer exited with code %ERR%.
) else (
    echo [DONE] You can safely eject the phone and boot UEFI.
)
pause
exit /b %ERR%
