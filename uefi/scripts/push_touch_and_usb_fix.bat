@echo off
setlocal EnableExtensions
title POCO X7 Pro (rodin) - Push Touch + UEFI USB Fix (ADB)

echo ============================================================================
echo   Project Silicium - Deploy Fixed Touch Driver + UEFI USB + BootManager
echo ============================================================================
echo.

if not exist "%~dp0BootManager.efi" (
    echo [ERROR] Missing "%~dp0BootManager.efi"
    pause
    exit /b 1
)
if not exist "%~dp0Mu-rodin.img" (
    echo [ERROR] Missing "%~dp0Mu-rodin.img"
    pause
    exit /b 1
)
if not exist "%~dp0Drivers\Package\mt6899touch\mt6899touch.sys" (
    echo [ERROR] Missing "%~dp0Drivers\Package\mt6899touch\mt6899touch.sys"
    pause
    exit /b 1
)

set "ADB="
where adb >nul 2>&1
if not errorlevel 1 set "ADB=adb"
if "%ADB%"=="" if exist "C:\platform-tools\adb.exe" set "ADB=C:\platform-tools\adb.exe"
if "%ADB%"=="" (
    echo [ERROR] adb.exe not found in PATH or C:\platform-tools!
    pause
    exit /b 1
)

echo Make sure the phone is booted into ColorOS 17 (Android) with USB debugging ON.
pause

"%ADB%" wait-for-device
for /f "delims=" %%U in ('"%ADB%" shell "id -u" 2^>nul') do set "UID=%%U"
if not "%UID%"=="0" (
    echo [ERROR] ADB root is required ^(got id=%UID%^). Grant Shell/ADB root in KSUNext and retry.
    pause
    exit /b 1
)

echo.
echo [1/5] Mounting ESP (sdc94) and Windows (sdc95)...
"%ADB%" shell "mkdir -p /mnt/esp /mnt/win; mountpoint -q /mnt/esp || mount -t vfat /dev/block/sdc94 /mnt/esp; mountpoint -q /mnt/win || /system_ext/bin/ntfs-3g /dev/block/sdc95 /mnt/win"
if errorlevel 1 (
    echo [ERROR] Failed to mount /mnt/esp or /mnt/win!
    pause
    exit /b 1
)

echo [2/5] Updating BootManager.efi on ESP...
"%ADB%" shell "if [ ! -f /mnt/esp/BootManager.efi.old ] && [ -f /mnt/esp/BootManager.efi ]; then cp /mnt/esp/BootManager.efi /mnt/esp/BootManager.efi.old; fi"
"%ADB%" push "%~dp0BootManager.efi" /mnt/esp/BootManager.efi
if errorlevel 1 (
    echo [ERROR] Failed to push BootManager.efi!
    pause
    exit /b 1
)

echo [3/5] Flashing new Mu-rodin.img (UEFI USB fix) to boot_b (sdc71)...
"%ADB%" push "%~dp0Mu-rodin.img" /data/local/tmp/Mu-rodin.img
"%ADB%" shell "dd if=/data/local/tmp/Mu-rodin.img of=/dev/block/sdc71 bs=4096 conv=fsync && rm -f /data/local/tmp/Mu-rodin.img"
if errorlevel 1 (
    echo [ERROR] Failed to flash boot_b!
    pause
    exit /b 1
)

echo [4/5] Updating mt6899touch driver on Windows (Package + System32/DriverStore if installed)...
"%ADB%" shell "mkdir -p /mnt/win/SiliciumDrivers/Package/mt6899touch"
"%ADB%" push "%~dp0Drivers\Package\mt6899touch\mt6899touch.inf" /mnt/win/SiliciumDrivers/Package/mt6899touch/mt6899touch.inf
"%ADB%" push "%~dp0Drivers\Package\mt6899touch\mt6899touch.sys" /mnt/win/SiliciumDrivers/Package/mt6899touch/mt6899touch.sys
"%ADB%" push "%~dp0Drivers\Package\mt6899touch\mt6899touch.cat" /mnt/win/SiliciumDrivers/Package/mt6899touch/mt6899touch.cat
"%ADB%" push "%~dp0Drivers\Package\mt6899touch\mt6899touch.sys" /data/local/tmp/mt6899touch.sys
"%ADB%" shell "if [ -f /mnt/win/Windows/System32/drivers/mt6899touch.sys ]; then cp -f /data/local/tmp/mt6899touch.sys /mnt/win/Windows/System32/drivers/mt6899touch.sys && echo 'Updated System32\\drivers\\mt6899touch.sys'; fi; for d in /mnt/win/Windows/System32/DriverStore/FileRepository/mt6899touch*; do if [ -d \"$d\" ]; then cp -f /data/local/tmp/mt6899touch.sys \"$d/mt6899touch.sys\" && cp -f /mnt/win/SiliciumDrivers/Package/mt6899touch/mt6899touch.cat \"$d/mt6899touch.cat\" && echo \"Updated DriverStore: $d\"; fi; done; rm -f /data/local/tmp/mt6899touch.sys"

echo [5/5] Creating to_windows.sh and cleanly unmounting ESP + Windows...
"%ADB%" shell "printf '#!/system/bin/sh\nservice call android.hardware.boot.IBootControl/default 9 i32 1\nreboot\n' > /data/local/tmp/to_windows.sh && chmod 755 /data/local/tmp/to_windows.sh && cp /data/local/tmp/to_windows.sh /sdcard/to_windows.sh && sync && umount /mnt/win && umount /mnt/esp && echo 'ALL UPDATED & UNMOUNTED CLEANLY'"

echo.
choice /C YN /M "Reboot into UEFI / Windows (Slot B) right now?"
if errorlevel 2 (
    echo Done. Whenever ready, run: adb shell sh /data/local/tmp/to_windows.sh
    pause
    exit /b 0
)
"%ADB%" shell sh /data/local/tmp/to_windows.sh
echo Reboot command sent!
pause
