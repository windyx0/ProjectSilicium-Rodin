# UEFI & ACPI (`Mu-Silicium` — Xiaomi POCO X7 Pro `rodin` / MT6899)

## Содержимое
- `Mu-Silicium/Platforms/Xiaomi/rodinPkg/` — платформенный пакет `rodin` (DSC/FDF, MemoryMapLib, KeypadDeviceLib, DeviceBuild).
- `Mu-Silicium/Silicon/MediaTek/MT6899Pkg/` — драйверы и библиотеки SoC `MT6899` (`UfsPlatformDxe`, `UsbPlatformDxe`, `CpuFreqDxe`, `PlatformSecLib`).
- `Mu-Silicium/Silicon/MediaTek/MediaTekPkg/` — общие MediaTek-пакеты (с правками `RamManagerLib`).
- `Silicium-ACPI/Silicon/MediaTek/MT6899/` — актуальные ACPI-таблицы (`DSDT`, `APIC`, `FACP`, `GTDT`, `DBG2`, `PPTT` — исходники и скомпилированные `.aml`).
- `patches/` — полные `git diff` патчи относительно upstream-коммитов и читаемые оверлеи всех изменённых файлов:
  - `Mu-Silicium` base commit: `73daadd` (`Enable DWC3 support for S5E7885 and enable on gta3xllte (#2184)`)
  - `Mu_Basecore` base commit: `64f4789` (`.pytool: Image Validation Plugin: Drop Zero ImageBase Requirement`)
- `scripts/` — вспомогательные скрипты разметки/дуалбута, `storufs` ACPI-патчера, xHCI/USB-исправлений и генератора `APIC`.

## Воспроизведение сборки
```bash
git clone https://github.com/Project-Silicium/Mu-Silicium.git
cd Mu-Silicium
git checkout 73daadd
git apply /path/to/uefi/patches/mu-silicium-rodin.patch

cd Mu_Basecore
git checkout 64f4789
git apply /path/to/uefi/patches/mu-basecore-rodin.patch
cd ..

cp -r /path/to/uefi/Mu-Silicium/Platforms/Xiaomi/rodinPkg Platforms/Xiaomi/
cp -r /path/to/uefi/Mu-Silicium/Silicon/MediaTek/MT6899Pkg Silicon/MediaTek/
cp -r /path/to/uefi/Mu-Silicium/Silicon/MediaTek/MediaTekPkg/Library/RamManagerLib/RamManager.c Silicon/MediaTek/MediaTekPkg/Library/RamManagerLib/
cp -r /path/to/uefi/Silicium-ACPI/Silicon/MediaTek/MT6899 Silicium-ACPI/Silicon/MediaTek/
```
После этого соберите образ через `build_uefi.py` / `DeviceBuild.py` под `rodin`.
