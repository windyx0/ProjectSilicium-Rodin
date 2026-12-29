@echo off
setlocal EnableExtensions
title Switch rodin to Slot B (UEFI / Windows 11)

set "TARGET=%~1"
if "%TARGET%"=="" set "TARGET=100.83.49.17:5555"

if "%TARGET%"=="<LOCAL_LAN_IP>:5555" (
    echo [ERROR] Refusing to touch uke ^(<LOCAL_LAN_IP>:5555^)!
    exit /b 1
)

echo [*] Connecting to %TARGET%...
adb connect %TARGET% >nul 2>&1

set "DEV="
for /f "usebackq delims=" %%i in (`adb -s %TARGET% shell getprop ro.product.device 2^>nul`) do set "DEV=%%i"
set "DEV=%DEV: =%"

if /i "%DEV%"=="rodin" (
    echo [*] Device %TARGET% verified as rodin. Switching active slot to B ^(1^) and rebooting...
    adb -s %TARGET% shell "su -c 'service call android.hardware.boot.IBootControl/default 9 i32 1 && reboot'"
    if errorlevel 1 (
        echo [ERROR] Failed to switch slot via ADB!
        pause
        exit /b 1
    )
    echo [*] Done!
    exit /b 0
)

for /f "tokens=1" %%f in ('fastboot devices 2^>nul') do (
    echo [*] No ADB rodin found; switching active slot to B via fastboot...
    fastboot set_active b
    if errorlevel 1 (
        echo [ERROR] fastboot set_active b failed!
        pause
        exit /b 1
    )
    fastboot reboot
    echo [*] Done!
    exit /b 0
)

echo [ERROR] rodin not found on ADB ^(%TARGET%^) or Fastboot.
pause
exit /b 1
