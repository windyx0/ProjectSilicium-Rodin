@echo off
setlocal
echo === Project Silicium MT6899 Wi-Fi 6 Driver Installer ===
echo.

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo [ERROR] Run this script as Administrator!
    pause
    exit /b 1
)

if exist "C:\SiliciumDrivers\silicium_test.cer" (
    echo [1/3] Installing test signing certificate...
    certutil -addstore -f Root "C:\SiliciumDrivers\silicium_test.cer" >nul
    certutil -addstore -f TrustedPublisher "C:\SiliciumDrivers\silicium_test.cer" >nul
) else (
    echo [WARN] C:\SiliciumDrivers\silicium_test.cer not found.
)

echo [2/3] Ensuring NVRAM calibration file in System32\drivers...
if not exist "C:\Windows\System32\drivers\mt6899wifi_nvram.bin" (
    if exist "C:\SiliciumDrivers\Package\mt6899wifi\mt6899wifi_nvram.bin" (
        copy /y "C:\SiliciumDrivers\Package\mt6899wifi\mt6899wifi_nvram.bin" "C:\Windows\System32\drivers\mt6899wifi_nvram.bin" >nul
    ) else (
        echo [WARN] mt6899wifi_nvram.bin not found!
    )
)

echo [3/3] Installing mt6899wifi.inf via pnputil...
pnputil /add-driver "C:\SiliciumDrivers\Package\mt6899wifi\mt6899wifi.inf" /install
echo pnputil exit code: %errorlevel%
echo.

if exist "C:\Windows\mt6899wifi.log" (
    echo === C:\Windows\mt6899wifi.log ===
    type "C:\Windows\mt6899wifi.log"
) else (
    echo [INFO] C:\Windows\mt6899wifi.log not created yet (check Device Manager / ACPI\MEDT00F0).
)
echo.
pause
