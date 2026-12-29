@echo off
echo [*] Flashing Mu-rodin.img to boot_a and rebooting...
fastboot flash boot_a "%~dp0Mu-rodin.img"
fastboot reboot
echo [*] Done!
