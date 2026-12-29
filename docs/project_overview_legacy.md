# Project Silicium — POCO X7 Pro (rodin / MT6899)
**Архитектурный справочник проекта, пути, команды и статус разработки**

---

## 1. Спецификация устройства (Hardware Target)
* **Модель:** Xiaomi POCO X7 Pro / Redmi Turbo 4 (China)
* **Кодовое имя:** `rodin` (Product Device ID: `2412DPC0AG`)
* **Платформа (SoC):** MediaTek Dimensity 8400-Ultra (`MT6899`), 4nm TSMC
* **Процессор:** 8 ядер (All-Big-Core архитектура: 1x Cortex-A725 @ 3.25GHz + 3x Cortex-A725 @ 3.0GHz + 4x Cortex-A725 @ 2.0GHz)
* **Графика (GPU):** Arm Mali-G720 MC7
* **Оперативная память:** 12 GB LPDDR5X (Физическая база RAM: `0x40000000`, размер 12 ГБ)
* **Постоянная память:** 512 GB UFS 4.0 (Контроллер UFS HCI: `0x112B0000`, UFS PHY: `0x112A0000`)
* **Дисплей:** 1.5K AMOLED (1220 × 2712 px @ 120Hz)
  * **Аппаратный шаг строки (Hardware Pitch / Stride):** 1248 пикселей = **4992 байта** на строку (не 4880!)
  * **Физический адрес фреймбуфера LK:** `0xFCC20000`
  * **Размер буфера экрана:** `0x033D0000` (54.3 MB, формат BGRA32, атрибут кэша: `WRITE_THROUGH_XN`)
* **Диспетчер слоёв дисплея (MediaTek MMSYS / OVL):**
  * Базовый MMIO-регион: `0x14400000` (длина `0x10000`)
  * `0x14401000` — `disp1-mutex0` (регистр триггера `MUTEX` для применения теневых регистров)
  * `0x14402000` — `disp-ovl0-2l` (регистры оверлея `CON0`, `CON1`, `DATAPATH_CON`, `PITCH`)
* **Аудио:** Dual SmartPA Awinic AW882xx (I2C шина `6-0034`, `6-0035`)
* **Контроллеры питания (PMIC):** MediaTek MT6375 (`11f01000.i2c:mt6375@34`) + MT6368

---

## 2. Карта накопителя и разметка разделов UFS (`/dev/block/sdc`)
Общий диск устройства: UFS 4.0 LUN 0 (`/dev/block/sdc`, размер 512 ГБ).
Используется схема двойной загрузки (Dual-Boot) Android / Windows 11 / Ubuntu.

| Номер раздела | Имя / Блок | Размер | Файловая система | Назначение |
|---|---|---|---|---|
| 38 | `/dev/block/sdc38` (`boot_a`) | 64 MB | Android Boot (v4) | Основное ядро Android 15 + KernelSU (сток) или тестовый UEFI |
| 39 | `/dev/block/sdc39` (`boot_b`) | 64 MB | Android Boot (v4) | Резервный слот / UEFI Silicium (`Mu-rodin.img`) |
| 92 | `/dev/block/sdc92` (`userdata`) | ~360 GB | F2FS / Ext4 | **Личные данные HyperOS (НИКОГДА НЕ ТРОГАТЬ!)** |
| 94 | `/dev/block/sdc94` (`esp`) | 1 GB | FAT32 | Системный раздел EFI (`fs0:` в UEFI Shell) |
| 95 | `/dev/block/sdc95` (`ubuntu`) | 40 GB | EXT4 | Дистрибутив Ubuntu ARM64 (chroot / Dual-Boot) |
| 96 | `/dev/block/sdc96` (`windows`) | 87 GB | NTFS | Windows 11 Pro ARM64 (сборка 26100, 24H2) |

### Структура каталогов на ESP (`sdc94` / `fs0:`):
* `fs0:\EFI\Microsoft\Boot\bootmgfw.efi` — диспетчер загрузки Windows Boot Manager (ARM64).
* `fs0:\EFI\Microsoft\Boot\BCD` — хранилище конфигурации загрузки Windows (настроено на `winload.efi` на разделе `sdc96`).
* `fs0:\startup.nsh` — стартовый скрипт UEFI Shell, автоматически выполняющий `fs0:\EFI\Microsoft\Boot\bootmgfw.efi`.

---

## 3. Пути к исходникам и рабочим файлам

### На хосте Windows (`C:` и `D:`):
* **Корень проекта:** `<USER_HOME>\Downloads\ProjectSilicium\` и `D:\Downloads\ProjectSilicium\`
* **Резервная копия стокового ядра:** `D:\Downloads\ProjectSilicium\stock_boot.img` (SHA256: `1224BF2CE02878DB8D733A06640040986EB7C2E6D2330F5B3CE529639981C3DC`)
* **Готовый образ UEFI:** `<USER_HOME>\Downloads\ProjectSilicium\Mu-rodin.img` (и в `D:\...`)
* **Дампы памяти и логов:**
  * `console-ramoops-0.log` — лог паники ядра/перезагрузки
  * `iomem_dump.txt` — полный дамп физической карты памяти `/proc/iomem`
  * `recovery_dmesg.txt` — системный лог ядра TWRP/OrangeFox

### Исходные коды Mu-Silicium (EDK2 / Project Mu):
* **Корень репозитория:** `D:\Downloads\ProjectSilicium\Mu-Silicium\`
* **Конфигурация платформы rodin:**
  * `Platforms/Xiaomi/rodinPkg/rodin.dsc` — описание сборки компонентов, драйверов и PCD
  * `Platforms/Xiaomi/rodinPkg/rodin.fdf` — разметка Flash Device (FV, адреса разделов)
* **Карта физической памяти (MMIO и RAM):**
  * `Platforms/Xiaomi/rodinPkg/Library/MemoryMapLib/MemoryMapLib.c`
* **Драйвер видеовывода (GOP / SimpleFB):**
  * `Silicon/Silicium/SiliciumPkg/Drivers/SimpleFbDxe/SimpleFb.c`
  * Содержит: `FrameBufferGopBlt` (принудительный альфа-канал `0xFF`), настройка OVL constant blend (`MmioOr32(Base + 0x24, BIT28)`), сброс `OVL_CON_AEN` (`BIT8`), и триггер `DISP_MUTEX`.
* **Менеджер автозапуска UEFI Shell (`startup.nsh`):**
  * `Silicon/Silicium/SiliciumPkg/Library/BootManagerLib/BootManager.c`
* **Загрузочный шим (BootShim):**
  * `D:\Downloads\ProjectSilicium\Mu-Silicium\BootShim\`
* **Скрипт сборки финального boot.img:**
  * `D:\Downloads\ProjectSilicium\Mu-Silicium\pack_image.py`

### Исходные коды ACPI (Silicium-ACPI):
* **Корень:** `D:\Downloads\ProjectSilicium\Silicium-ACPI\`
* **Таблицы MT6899:** `Silicon/MediaTek/MT6899/`
  * `DSDT.asl` — основная таблица описания устройств (шина I2C, UART, UFS, таймеры, видеоадаптер `FB0` со stride `4992`)
  * `MADT.aslc` — многопроцессорность (GIC Distributor `0x0C400000`, GIC Redistributors `0x0C440000`)
  * `GTDT.aslc` — аппаратные таймеры ARM Generic Timer
  * `PPTT.aslc` — топология кэшей L1/L2/L3 и ядер процессора Cortex-A725
  * `MCFG.aslc` — конфигурационное пространство PCI Express

---

## 4. Среда сборки и команды (WSL & Windows)

### Сборка UEFI Firmware (`SILICIUM_UEFI.fd`) в WSL:
```bash
wsl -d Ubuntu
cd /mnt/d/Downloads/ProjectSilicium/Mu-Silicium

# Активация виртуального окружения (если настроено) и обновление
stuart_update -c Platforms/Xiaomi/rodinPkg/PlatformBuild.py

# Компиляция UEFI для AARCH64 CLANGPDB
stuart_build -c Platforms/Xiaomi/rodinPkg/PlatformBuild.py TOOL_CHAIN_TAG=CLANGPDB TARGET=DEBUG
```
Результат сборки:
`Build/rodinPkg/DEBUG_CLANGPDB/FV/SILICIUM_UEFI.fd` (размер ровно 4,194,304 байт / 4 MB).

### Компиляция BootShim:
```bash
cd /mnt/d/Downloads/ProjectSilicium/Mu-Silicium/BootShim
make clean
make FD_BASE=0x40080000 FD_SIZE=0x400000 REQUIRES_KERNEL_HEADER=0
```
Результат: `BootShim/BootShim.bin` (144 байта).

### Упаковка `Mu-rodin.img` (через Windows PowerShell):
```powershell
python "D:\Downloads\ProjectSilicium\Mu-Silicium\pack_image.py"
Copy-Item "D:\Downloads\ProjectSilicium\Mu-Silicium\Mu-rodin.img" "<USER_HOME>\Downloads\ProjectSilicium\Mu-rodin.img" -Force
```

---

## 5. Прошивка и управление через Fastboot / ADB

### Подключённые устройства:
* **`<YOUR_DEVICE_SERIAL>`** — POCO X7 Pro (`rodin`, целевой смартфон через USB).
* **`<LOCAL_LAN_IP>:5555`** — Redmi Note (`uke`, сторонний телефон в Wi-Fi сети — **не трогать!**).

### Прошивка UEFI в `boot_a`:
```powershell
fastboot flash boot_a "<USER_HOME>\Downloads\ProjectSilicium\Mu-rodin.img"
fastboot --set-active=a
fastboot reboot
```

### Мгновенный откат обратно в Android (KernelSU):
```powershell
fastboot flash boot_a "D:\Downloads\ProjectSilicium\stock_boot.img"
fastboot --set-active=a
fastboot reboot
```

### Монтирование ESP и Windows из Android (при наличии Root через ADB):
```bash
adb -s <YOUR_DEVICE_SERIAL> shell
su

# Создание точек монтирования
mkdir -p /mnt/esp /mnt/ubuntu /mnt/windows

# Монтирование ESP (FAT32)
mount -t vfat /dev/block/sdc94 /mnt/esp

# Монтирование Ubuntu (EXT4) для доступа к chroot и утилитам NTFS
mount -t ext4 /dev/block/sdc95 /mnt/ubuntu
mount --bind /dev /mnt/ubuntu/dev
mount --bind /proc /mnt/ubuntu/proc

# Монтирование диска Windows через ntfs-3g внутри chroot Ubuntu
chroot /mnt/ubuntu /bin/ntfs-3g /dev/block/sdc96 /mnt/windows
```

---

## 6. Текущий статус загрузки и диагностика

### Что успешно работает:
1. **Little Kernel (LK) MediaTek:** успешно загружает `Mu-rodin.img`, выполняет gzip-распаковку ядра и передаёт управление `BootShim` по адресу `0x40080000`.
2. **BootShim & SecCore:** передаёт управление в `PeiMain` -> `DxeMain`.
3. **SimpleFbDxe (GOP):** инициализирует графический буфер (`0xFCC20000`, 1220x2712, Stride 4992).
4. **UEFI Shell:** стартует на физическом дисплее смартфона, находит ESP (`fs0:`), считывает `startup.nsh`.
5. **Windows Boot Manager (`bootmgfw.efi`):** загружается в память по адресу `0x44865000` (Entry = `0x448A3130`).
6. **BCD:** проверен и исправлен (нет блокировок, один элемент указывает на раздел `sdc96`).

### Текущий статус:
* `bootmgfw.efi` успешно запускается и выполняется в чистом режиме (без графических хуков падения и цветных полос).
* Разметка диска и BCD согласованы (GUID `39fd7c95-a0b8-4bad-afbe-7f8591bb9fc1`, смещение `435,578,437,632` байт).
* Текстовая консоль UEFI выводит диагностику и передаёт управление загрузчику Windows.



---

## 7. Последний статус исследования (15.11.2026 17:22)
1. Выполнен полный дизассемблер bootmgfw.efi (32 MB) и winload.efi (32 MB) в <USER_HOME>/Downloads/ProjectSilicium/
2. Найден точный адрес вызова AllocateAddress(0x102000): 0x1003e248 (опкод 40 00 80 52 -> замена на 00 00 80 52 = AllocateAnyPages).
3. Полный разбор сохранен в CURRENT_STATE_AND_NEXT_FIX.md.
