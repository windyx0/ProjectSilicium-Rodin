# Windows 11 ARM64 Kernel Drivers (`mt6899*`)

17 нативных драйверов ядра для **Xiaomi POCO X7 Pro (`rodin` / MT6899)**, собранных под `ARM64` (`0xAA64`, WDK/MSVC):

| Драйвер | ACPI / HWID | Статус | Назначение |
| :--- | :--- | :---: | :--- |
| `mt6899audio` | `MEDT0070` | ✅ | AFE + SmartPA AW882xx (I2C6) |
| `mt6899batt` | `MEDT0020` | ✅ | Fuel gauge BQ28Z610 (I2C10) + зарядник MT6375 (I2C5) + SC8581 + Xiaomi PD / UltraCharge |
| `mt6899bt` | `MEDT0060` | ✅ | ConnSys Bluetooth 5.x / BLE (v1.1.0.3 с фиксом cold-boot `BtBeifReset` до `BtBgfPowerOn`) |
| `mt6899btns` | `MEDT0040` | ✅ | Аппаратные кнопки громкости/питания (Keypad + SPMI PMIF) |
| `mt6899chg` | `MEDT0090` | ✅ | USB-C PD / Fast Charger UCSI (делит I2C5/I2C10 через `MmMapIoSpaceEx`) |
| `mt6899cpufreq` | `MEDT00A0` | ✅ | CPUFreq HW + FDVFS + CSRAM_SYS |
| `mt6899disp` | `MEDT0030` | ✅ | DSI0 + OVLSYS управление яркостью/подсветкой OLED |
| `mt6899gnss` | `MEDT00E0` | ❌ Не работает (WIP) | ConnSys GNSS (спутниковая навигация GPS/ГЛОНАСС/Galileo) |
| `mt6899gpu` | `0x13000000` | 🛠️ WIP | KMD для Mali-G720 CSF v3.0 (`IOCTL_MT6899GPU_*`, BO/VM/Group API для `win_panthor_drm.c`) |
| `mt6899haptic` | `MEDT0080` | ❌ Не работает (WIP) | Линейный вибромотор AW86927 (I2C0 `0x5A`) |
| `mt6899ir` | `MEDT00B0` | ❌ Не работает (WIP) | PWM IR-передатчик (ИК-пульт, GPIO119) |
| `mt6899nfc` | `MEDT00C0` | ❌ Не работает (WIP) | NXP NCI NFC (I2C3 `0x28`) |
| `mt6899sens` | `MEDT00D0` | ✅ | SCP SensorHub (CFGREG + MBOX0..4) |
| `mt6899therm` | `MEDT0050` | ✅ | Датчики температуры LVTS0/LVTS1 + TIA_NTC |
| `mt6899touch` | `MEDT0010` | ✅ | Goodix GT9916 HID-over-SPI1 |
| `mt6899wdb` | `ROOT\MT6899WDB` | ✅ | Транспортный драйвер для **WDB** (Windows Debug Bridge) |
| `mt6899wifi` | `MEDT00F0` | ✅ | ConnSys Wi-Fi 6 MT6639 WDI/WFDMA (ConnInfra через `MmMapIoSpaceEx`) |

## Сборка и тестовая подпись

Скрипты в `drivers/scripts/` очищены от локальных путей, сертификатов и паролей. Перед сборкой создайте собственный тестовый сертификат (см. [../docs/SECURITY_AND_BLOBS.md](../docs/SECURITY_AND_BLOBS.md)) и задайте переменные окружения:

```powershell
$env:RODIN_DRIVER_PFX = "C:\path\to\your_test_cert.pfx"
$env:RODIN_DRIVER_PFX_PASS = "your_password"
$env:RODIN_DRIVER_THUMBPRINT = "<CERT_SHA1_THUMBPRINT>"
$env:RODIN_DRIVER_ROOT_CER = "C:\path\to\your_root.cer"  # для скриптов с /ac
```

После этого запускайте `drivers\scripts\build_all_drivers.ps1`, `build_bt.ps1`, `build_gpu.ps1`, `build_wifi.ps1`, `build_wdb_driver.ps1` и т. д.
> Проприетарные бинарные файлы `mali_csffw.bin` и `mt6899wifi_nvram.bin` не включены в репозиторий — извлеките их со своего устройства.
