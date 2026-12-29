@echo off
echo [*] Flashing stock_boot.img (ColorOS 17 + KSUNext/SUSFS) to boot_a and rebooting...
fastboot flash boot_a "%~dp0stock_boot.img"
fastboot --set-active=a
fastboot reboot
echo [*] Done!
