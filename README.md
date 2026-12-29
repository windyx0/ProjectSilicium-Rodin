# Project Silicium — Xiaomi POCO X7 Pro (`rodin` / MT6899)

Полный открытый набор исходников, патчей, драйверов, графического стека **Mali-G720 (PanVK / panDXVK)**, companion-утилит, аппаратной базы дампов и инженерных отчётов для порта **UEFI (Project Silicium) + Windows 11 ARM64** на **Xiaomi POCO X7 Pro** (`rodin`, MediaTek Dimensity 8400-Ultra / `MT6899`).

> [!IMPORTANT]
> Репозиторий содержит только исходный код, текстовые конфиги, патчи, дампы аппаратной карты и документацию. Приватные ключи подписи (`.pfx`), калибровки/NVRAM, проприетарные firmware-блобы (`mali_csffw.bin`, ConnSys FW), образы разделов (`.img`, `.wim`), скомпилированные бинарники (`.sys`, `.exe`, `.dll`, `.apk`) и сырые приватные логи устройств **исключены**. Подробности — в [docs/SECURITY_AND_BLOBS.md](docs/SECURITY_AND_BLOBS.md).

---

## Статус подсистем (декабрь 2026)

| Подсистема | ACPI / Шина | Статус | Компонент / Примечание |
| :--- | :--- | :---: | :--- |
| **UEFI / Mu-Silicium (SMP 8 ядер)** | `ACPI0007` (`CPU0..CPU7`) | ✅ Работает | `rodinPkg`, `MT6899Pkg`, `APIC.aml`, `PPTT.aml`, PSCI `CPU_ON` |
| **UFS 4.0 (4Kn)** | `MEDT0002` (`CC_010901`) | ✅ Работает | `UfsPlatformDxe` + патч `storufs` ACPI |
| **USB 3.0 xHCI (Host)** | `PNP0D10` в `GDV0` (`<4 GB` DMA) | ✅ Работает | `UsbPlatformDxe` + 32-bit DMA контейнер `GDV0` |
| **Дисплей / OLED-подсветка** | `MEDT0030` (DSI0 + OVLSYS) | ✅ Работает | `SimpleFbDxe` (UEFI) + `mt6899disp` |
| **Тачскрин Goodix GT9916** | `MEDT0010` (SPI1 + GPIO) | ✅ Работает | `mt6899touch` (HID-over-SPI1) |
| **Кнопки / Power** | `MEDT0040`, `PNP0C0C` | ✅ Работает | `mt6899btns` (Keypad + SPMI PMIF) |
| **Wi-Fi 6 (MT6639 / CONNAC2x)** | `MEDT00F0` (WFDMA + ConnInfra) | ✅ Работает | `mt6899wifi` (`MmMapIoSpaceEx` для ConnInfra без конфликта `_CRS`) |
| **Bluetooth 5.x / BLE (MT6639)** | `MEDT0060` (BGFSYS + BEIF) | ✅ Работает | `mt6899bt` **v1.1.0.3** (исправлен cold-boot: `BtBeifReset` до `BtBgfPowerOn`) |
| **Mali-G720 GPU (CSF v3.0)** | `0x13000000` (Valhall 12.8 r0p1) | 🛠️ Активная разработка | `mt6899gpu` KMD + Mesa PanVK Windows (`win_panthor_drm.c`) + panDXVK + Zink |
| **Аудио (AFE + SmartPA)** | `MEDT0070` (I2C6 AW882xx) | ✅ Драйвер готов | `mt6899audio` |
| **Батарея / Зарядка / UltraCharge** | `MEDT0020`, `MEDT0090` | ✅ Работает | `mt6899batt` (BQ28Z610 + MT6375 + SC8581 + Xiaomi PD) + `mt6899chg` |
| **CPUFreq / Термалы** | `MEDT00A0`, `MEDT0050` | ✅ Работает | `mt6899cpufreq`, `mt6899therm` (LVTS0/1 + TIA_NTC) |
| **Виброотклик (Linear Haptics)** | `MEDT0080` (I2C0 AW86927 @ `0x5A`) | ❌ Не работает (WIP) | `mt6899haptic` — исходники есть, в Windows не работает |
| **Сенсоры (SCP SensorHub)** | `MEDT00D0` (MBOX0..4) | ✅ Драйвер готов | `mt6899sens` |
| **IR Blaster / NFC / GNSS** | `MEDT00B0`, `MEDT00C0`, `MEDT00E0` | ❌ Не работает (WIP) | `mt6899ir`, `mt6899nfc`, `mt6899gnss` — исходники/скелеты есть, в Windows не работают |
| **WDB (Windows Debug Bridge)** | `ROOT\MT6899WDB` | ✅ Работает | `mt6899wdb` + `wdb` / `wdb-fm` / `wdbd` |
| **Экосистема утилит** | Android / Windows / OFox | ✅ Готово | `SiCommander`, `SiPart`, `RodinWin11Kit`, `TouchKBToggle` |
| **postmarketOS (Linux 6.6 bringup)** | Slot B | 🧪 Диагностика | Пройдены kernel, display/touch, `/dev/mali0`, `rodin-vendor-display`, `rodin-gis-prepare`, старт `gdm` |

---

## Структура репозитория

```text
ProjectSilicium-Rodin-GitHub/
├── README.md
├── LICENSE
├── .gitignore
├── uefi/
│   ├── README.md
│   ├── Mu-Silicium/
│   │   ├── Platforms/Xiaomi/rodinPkg/
│   │   └── Silicon/MediaTek/{MT6899Pkg,MediaTekPkg}/
│   ├── Silicium-ACPI/Silicon/MediaTek/MT6899/
│   ├── patches/
│   │   ├── mu-silicium-rodin.patch
│   │   ├── mu-basecore-rodin.patch
│   │   ├── overlay-mu-silicium/
│   │   └── overlay-mu-basecore/
│   └── scripts/                      # dual-boot, USB/storufs патчи, BCD/UFS утилиты
├── drivers/
│   ├── README.md
│   ├── common/                       # mt6899_hw.h, mt6899_chg_iface.h
│   ├── mt6899{audio,batt,bt,btns,chg,cpufreq,disp,gnss,gpu,haptic,ir,nfc,sens,therm,touch,wdb,wifi}/
│   └── scripts/                      # build_*.ps1 (без ключей и паролей) и install_*.{ps1,bat}
├── mali-gpu/
│   ├── README.md
│   ├── mesa-panvk-win/               # patch + overlay + win_compat/ + tools_win/
│   ├── pandxvk/                      # patch + overlay + build-arm64ec.txt + tools/
│   ├── vulkan-loader-arm64/          # CMake toolchains + инструкции сборки
│   └── benchmarks/                   # vk_bench.c, glcheck.c, GameHub-SHA256SUMS.txt
├── apps-and-tools/
│   ├── wdb/                          # Windows Debug Bridge (CLI + FM + Daemon)
│   ├── SiCommander/                  # Android companion app (Kotlin/Gradle)
│   ├── SiPart/                       # OFox/ARM64 partition manager
│   ├── TouchKBToggle/                # Touch keyboard toggle utility
│   └── RodinWin11Kit/                # Arch/Linux Win11 install & WIM capture kit
├── hardware-db/
│   ├── README.md
│   ├── fdt.dts                       # Device Tree MT6899 (rodin)
│   ├── iomem.txt                     # Карта /proc/iomem
│   ├── cpuinfo.txt                   # Топология и ISA-фичи ядер
│   ├── cmdline.txt                   # Kernel cmdline (калибровки OLED отредактированы)
│   ├── partitions.txt                # Имена и номера разделов UFS
│   ├── extracted_modules_list.txt    # Список vendor/system модулей ядра
│   └── android_gpu_ref.txt           # Референсные параметры Mali-G720 из Android
└── docs/
    ├── PORTING_REPORT_2026_12.md     # Актуальный сводный отчёт (декабрь 2026)
    ├── HARDWARE_DATABASE_MT6899.md   # База адресов, прерываний и шин для будущих портов
    ├── MALI_G720_WINDOWS_PORT.md     # Архитектура и сборка Mali-G720 / PanVK / panDXVK
    ├── SECURITY_AND_BLOBS.md         # Ключи, тестовая подпись, проприетарные блобы
    ├── MEDIATEK_UEFI_FULL_GUIDE.md   # Полное руководство по портированию UEFI на MediaTek
    ├── PROJECT_CHRONOLOGY.md         # Хронология разработки
    ├── rodin_hardware_map.md         # Подробная карта регистров периферии
    └── project_overview_legacy.md    # Ранний обзор проекта
```

---

## Быстрый старт сборки

1. **UEFI (`Mu-Silicium`)**: см. [uefi/README.md](uefi/README.md) — применить `mu-silicium-rodin.patch` и `mu-basecore-rodin.patch`, скопировать `rodinPkg`, `MT6899Pkg`, `Silicium-ACPI/Silicon/MediaTek/MT6899`.
2. **Драйверы Windows 11 ARM64**: см. [drivers/README.md](drivers/README.md) — задать переменные окружения `$env:RODIN_DRIVER_PFX`, `$env:RODIN_DRIVER_PFX_PASS` (и при необходимости `$env:RODIN_DRIVER_ROOT_CER` / `$env:RODIN_DRIVER_THUMBPRINT`) и запустить скрипты из `drivers/scripts/`.
3. **Mali-G720 / PanVK / panDXVK**: см. [mali-gpu/README.md](mali-gpu/README.md) и [docs/MALI_G720_WINDOWS_PORT.md](docs/MALI_G720_WINDOWS_PORT.md).

## Что выкладывать отдельно в GitHub Releases

Следующие бинарные артефакты **намеренно не хранятся в Git** — при желании загружайте их как ассеты к Release:
- Готовые архивы `PanVK-MT6899-G720-*.zip`, `DXVK-1.10-Sarek-MaliG720-async.{zip,wcp}`, `VKD3D-Proton-v3.2-MaliG720-Silicium.zip` (контрольные суммы — в [mali-gpu/benchmarks/GameHub-SHA256SUMS.txt](mali-gpu/benchmarks/GameHub-SHA256SUMS.txt)).
- Скомпилированные бинарники `wdb.exe` / `wdb-fm.exe`, `SiCommander-debug.apk`, `SiPart_OFOX.zip`.
- Непосредственно UEFI-образ `Mu-rodin.img` (для пользователей, не собирающих EDK2 локально).

## Благодарности и лицензии

Оригинальные драйверы `mt6899*`, скрипты, companion-утилиты и документация распространяются под лицензией **MIT** ([LICENSE](LICENSE)). Сторонние патчи и оверлеи наследуют лицензии соответствующих upstream-проектов:
- [Project Silicium / Mu-Silicium](https://github.com/Project-Silicium/Mu-Silicium) (BSD-2-Clause-Patent / MIT)
- [Mesa / Panfrost / PanVK](https://gitlab.freedesktop.org/mesa/mesa) (MIT)
- [panDXVK](https://github.com/isygold/panDXVK) / DXVK (zlib)
- [Khronos Vulkan-Loader & Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Loader) (Apache-2.0)
