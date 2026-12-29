# Сводный инженерный отчёт порта (`rodin` / MT6899) — декабрь 2026

Этот документ подытоживает актуальное состояние порта **Project Silicium (UEFI + Windows 11 ARM64)** и диагностики **postmarketOS** на **Xiaomi POCO X7 Pro (`rodin`, Dimensity 8400-Ultra / `MT6899`)** по состоянию на **27 декабря 2026 года**.

---

## 1. Ключевые достижения UEFI и ACPI (`Mu-Silicium`)

- **Полноценное SMP (8 ядер)**: настроены `APIC.aml`, `PPTT.aml`, `FACP.aml` и запуск `CPU1..CPU7` через PSCI `CPU_ON` (`MPIDR 0x100..0x700`).
- **UFS 4.0 (4Kn)**: разработан `UfsPlatformDxe`, привязано устройство `MEDT0002` (`CC_010901`, `0x112B0000`, IRQ `0x2E3`) к штатному Windows `storufs.sys` (включая скрипт патча `storufs` ACPI).
- **USB 3.0 xHCI**: контроллер `PNP0D10` (`0x11200000`, IRQ `0x2DA`) помещён внутрь DMA-контейнера `GDV0` (`ACPI0004`, окно `0x00000000..0xFFFFFFFF`) для жёсткого ограничения DMA диапазоном `< 4 GB`.
- **Дисплей**: `SimpleFbDxe` в UEFI и `mt6899disp` (`MEDT0030`, DSI0 + OVLSYS) для управления яркостью/подсветкой OLED.
- **Патчи upstream**: все изменения вынесены в воспроизводимые unified diff:
  - `uefi/patches/mu-silicium-rodin.patch` (15 файлов относительно `73daadd`)
  - `uefi/patches/mu-basecore-rodin.patch` (33 файла относительно `64f4789`)

---

## 2. Нативные драйверы Windows 11 ARM64 (17 модулей)

Все актуальные исходники объединены в `drivers/`:
- **Связь ConnSys (Wi-Fi + Bluetooth)**:
  - **`mt6899wifi` (`MEDT00F0`)**: нативный WDI/WFDMA драйвер Wi-Fi 6 (`0x18080000`, IRQ `0x1D5`/`0x1CE`). Регион ConnInfra (`0x18000000..0x1807FFFF`) мапится через `MmMapIoSpaceEx`, чтобы избежать конфликта `_CRS` с Bluetooth (`MEDT0060`).
  - **`mt6899bt` (`MEDT0060`, v1.1.0.3)**: критический фикс холодного старта! На холодных загрузках ранее происходил assert прошивки `<ASSERT> driver/uart_emi.c #962` (`btPC=0xF000245C`) и сбой `BGF_CFG+0x16C` (`0xC00000A3`). Причина — `BtBeifReset(ctx)` вызывался **после** `BtBgfPowerOn(ctx)`. В версии `1.1.0.3` порядок приведён к стоковому `bt_drv_6899.ko` (`BtBeifReset` **до** `BtBgfPowerOn`), после чего `BGFSYS ready! 0x1D1E`, `WMT_POWER_ON status=0x00`, `BTH\MS_BTHBRB`/`MS_BTHLE`/`MS_RFCOMM` и служба `bthserv` стабильно работают.
- **Питание и термоконтроль**:
  - **`mt6899batt` (`MEDT0020`) + `mt6899chg` (`MEDT0090`)**: связка `BQ28Z610` (I2C10) + `MT6375` (I2C5) + `SC8581` + Xiaomi PD / UltraCharge. `mt6899chg` разделяет доступ к I2C5/I2C10 через `MmMapIoSpaceEx` без конфликта `_CRS`.
  - **`mt6899therm` (`MEDT0050`)**: LVTS0 (`0x10315000`), LVTS1 (`0x10316000`), TIA_NTC (`0x1CC00000`).
  - **`mt6899cpufreq` (`MEDT00A0`)**: CPUFreq HW (`0x0C0DD000`), FDVFS (`0x0C068000`), CSRAM_SYS (`0x0011B000`).
- **Ввод, мультимедиа и сенсоры (работающие)**:
  - `mt6899touch` (`MEDT0010`, Goodix GT9916 по SPI1 + GPIO), `mt6899btns` (`MEDT0040`, Keypad + SPMI PMIF), `mt6899audio` (`MEDT0070`, AFE + I2C6 AW882xx SmartPA), `mt6899sens` (`MEDT00D0`, SCP SensorHub MBOX0..4).
- **Не работающие / WIP драйверы (4 модуля — исходники/скелеты выложены, в Windows не работают)**:
  - `mt6899haptic` (`MEDT0080`, I2C0 Awinic AW86927 @ `0x5A`) — линейный вибромотор.
  - `mt6899ir` (`MEDT00B0`, PWM GPIO119) — ИК-передатчик (IR Blaster).
  - `mt6899gnss` (`MEDT00E0`, ConnSys `0x18C00000`) — спутниковая навигация (GPS/ГЛОНАСС/Galileo).
  - `mt6899nfc` (`MEDT00C0`, I2C3 NXP NCI @ `0x28`) — NFC.
- **Отладка**:
  - **`mt6899wdb` (`ROOT\MT6899WDB`)**: ядерный транспорт для **WDB** (Windows Debug Bridge) — аналог ADB + файлового менеджера поверх USB.

---

## 3. Графический стек Mali-G720 на Windows

- **KMD (`drivers/mt6899gpu/`)**: прямое управление MMIO `0x13000000` (1 MB, Doorbells `0..7`), Valhall Arch 12.8 r0p1 / CSF v3.0. Экспортирует `IOCTL_MT6899GPU_*` для управления BO, VM/Bind, Group и OPP.
- **UMD (`mali-gpu/mesa-panvk-win/`)**: 55 модифицированных файлов Mesa (`3782594`) + новый слой `src/panfrost/win_compat/` (`win_panthor_drm.c`), проецирующий вызовы Panthor/DRM в Windows IOCTL.
- **Трансляторы и загрузчик**: патчи к `panDXVK` (`a70b8fb`, 8 файлов), cross-файлы для `ARM64`, `ARM64EC`, `Kraid`, `x64`, `x86`, `Zink/WGL`, и CMake toolchain для `Vulkan-Loader` (`664d675`).
- Подробнее: [MALI_G720_WINDOWS_PORT.md](MALI_G720_WINDOWS_PORT.md).

---

## 4. Экосистема утилит

- **`wdb`** (`apps-and-tools/wdb/`) — Windows Debug Bridge (CLI `wdb`, файловый менеджер `wdb-fm`, демон `wdbd`).
- **`SiCommander`** (`apps-and-tools/SiCommander/`) — Android-приложение управления дуалбутом, разделами и файлами.
- **`SiPart`** (`apps-and-tools/SiPart/`) — инструмент изменения размеров разделов для OrangeFox/ARM64.
- **`RodinWin11Kit`** (`apps-and-tools/RodinWin11Kit/`) — скрипты захвата WIM и установки Windows 11 на `rodin` из Linux/Arch.
- **`TouchKBToggle`** (`apps-and-tools/TouchKBToggle/`) — утилита вызова экранной клавиатуры.

---

## 5. Итоги диагностики postmarketOS (Linux 6.6) на `rodin` (Slot B)

Краткие технические выводы из серии диагностических загрузок по USB CDC-ACM (`0525:A4A7`, без публикации сырых логов):
1. **Ядро и ранний дисплей/ввод**: все kernel/initramfs модули грузятся (`rc=0`), работают `panel-o10-42-02-0a-dsc-vdo` + `mediatek-drm` (`/dev/dri/card0`), `goodix_ts` (`gt9916`, 1220×2712), кнопки `mtk-pmic-keys`, и монтирование `pmos_storage` (ext4 RW).
2. **`TEST-01` → `TEST-02`**: USB CDC-ECM (`18D1:D001`) на Windows перехватывался драйвером ADB без встроенного ECM; переход на **USB CDC-ACM (`0525:A4A7`)** позволил штатно получать логи через `usbser.sys`.
3. **`TEST-03` → `TEST-04`**: в userspace сервис `rodin-vendor-display` падал через ~4 мс после `mali 13000000.mali: Probed as mali0` — в sysfs узел `/sys/class/misc/mali0/dev` (`10:273`) существовал, но `/dev/mali0` отсутствовал, а `udev` сбрасывал права `/dev/dma_heap/system*` с `660` на `600`.
4. **`TEST-05`**: после исправления создания узлов `/dev/mali0` (`660 0:27`), `/dev/dma_heap/system*` (`660 0:27`) и маркера раскладки (`rodin-pmos-physical-v1`) все 13 модулей GPU (`mtk_gpueb` .. `mali_kbase_mt6899_r49`) загрузились, и **`rodin-vendor-display` завершился `[ ok ]`**. Следующей остановкой стал `rodin-gis-prepare` перед стартом `gdm`.
5. **`TEST-06`**: после обновления `rodin-gis-prepare` под `rodin-pmos-physical-v1` все проверки GIS прошли (`physical guard PASS`, `account identity PASS`, `locked account and GDM identity PASS`, `GDM home PASS`, `volatile GIS home PASS`), и **`gdm` стартовал** (`supervise-daemon` → `/usr/libexec/rodin-gdm-language-exec`). Единственная оставшаяся ошибка на момент 27.12.2026:
   - `dbus-daemon`: `Failed to execute program org.freedesktop.Accounts: Permission denied` при активации через `servicehelper` (`dbus-daemon-launch-helper`), из-за чего `gdm` завершается с кодом `1` после 1 респауна.
   - `elogind` при этом корректно регистрирует `seat0`, `mtk-pmic-keys` (`Power key pressed short`) и `goodix_ts`.
