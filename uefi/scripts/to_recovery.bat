@echo off
echo [*] Flashing stock_boot.img to boot_a and rebooting to recovery...
fastboot flash boot_a "%~dp0stock_boot.img"
fastboot reboot recovery
echo [*] Done!
