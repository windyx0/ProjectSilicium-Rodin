@echo off
setlocal EnableExtensions
title POCO X7 Pro (rodin) - A/B Dual-Boot Setup (Fenrir LK Safe)

echo ============================================================================
echo   Project Silicium - True A/B Dual-Boot Setup for POCO X7 Pro (rodin)
echo ============================================================================
echo.
echo   boot_a ^<- stock_boot.img (ColorOS 17 / Android - Slot A dynamic parts)
echo   boot_b ^<- Mu-rodin.img   (Project Silicium UEFI / Windows 11 ARM64)
echo   Active ^<- Slot B
echo.
echo Why A/B? Fenrir LK hardcodes GREEN boot state and hardware write-protects
echo the active slot's boot partition via UFS RPMB SWPCB. Running UEFI on Slot B
echo keeps boot_a (ColorOS) and misc writable from UEFI while preserving Fenrir LK!
echo.

if not exist "%~dp0stock_boot.img" (
    echo [ERROR] Missing "%~dp0stock_boot.img"
    pause
    exit /b 1
)
if not exist "%~dp0Mu-rodin.img" (
    echo [ERROR] Missing "%~dp0Mu-rodin.img"
    pause
    exit /b 1
)

set "FASTBOOT="
where fastboot >nul 2>&1
if not errorlevel 1 set "FASTBOOT=fastboot"
if "%FASTBOOT%"=="" if exist "C:\platform-tools\fastboot.exe" set "FASTBOOT=C:\platform-tools\fastboot.exe"
if "%FASTBOOT%"=="" if exist "D:\Xiaomi\Poco\X7_PRO\ColorOS-17-Rodin\bin\fastboot.exe" set "FASTBOOT=D:\Xiaomi\Poco\X7_PRO\ColorOS-17-Rodin\bin\fastboot.exe"
if "%FASTBOOT%"=="" (
    echo [ERROR] fastboot.exe not found in PATH, C:\platform-tools, or ColorOS bin folder!
    pause
    exit /b 1
)

echo [IMPORTANT] Also copy the updated BootManager.efi to your ESP partition
echo             ^(EFI\Boot\BOOTAA64.EFI / BootManager.efi^) so A/B switching works!
echo.
echo Connect your POCO X7 Pro in Fastboot mode now.
pause

echo.
echo [1/4] Checking Fastboot device...
"%FASTBOOT%" devices
echo.
echo [2/4] Flashing ColorOS stock_boot.img to boot_a...
"%FASTBOOT%" flash boot_a "%~dp0stock_boot.img"
if errorlevel 1 (
    echo [ERROR] Failed to flash boot_a!
    pause
    exit /b 1
)

echo.
echo [3/4] Flashing Project Silicium Mu-rodin.img to boot_b...
"%FASTBOOT%" flash boot_b "%~dp0Mu-rodin.img"
if errorlevel 1 (
    echo [ERROR] Failed to flash boot_b!
    pause
    exit /b 1
)

echo.
echo [4/4] Setting active boot slot to b (UEFI / Windows 11)...
"%FASTBOOT%" set_active b
if errorlevel 1 (
    echo [ERROR] Failed to set_active b!
    pause
    exit /b 1
)

echo.
echo Rebooting phone into UEFI (Slot B)...
"%FASTBOOT%" reboot

echo.
echo ============================================================================
echo  Done!
echo  - In BootManager.efi: choose "Android System" or "Android Recovery" to
echo    switch cleanly to Slot A ^(zero flash wear^).
echo  - From Android ^(root^), switch back to Windows/UEFI with:
echo      su -c "bootctl set-active-boot-slot 1 && reboot"
echo ============================================================================
pause
