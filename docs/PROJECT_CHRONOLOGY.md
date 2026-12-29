# Project Silicium — POCO X7 Pro (`rodin` / MT6899) Full Chronology & Technical Report
# Полная хронология и технический отчёт проекта для POCO X7 Pro (`rodin` / MT6899)

---

## Language Navigation / Навигация по языкам
* [Русская версия (Russian Version)](#русская-версия-отчёта)
* [English Version (Английская версия)](#english-version-of-the-report)

---

# Русская версия отчёта

## 1. Введение и цели проекта
Цель проекта — портирование открытой среды **UEFI (Project Silicium / Mu-Silicium)** на смартфон **Xiaomi POCO X7 Pro / Redmi Turbo 4** (кодовое имя `rodin`) на базе флагманского 4-нм процессора **MediaTek Dimensity 8400-Ultra (`MT6899`)** для организации тройной загрузки (**Triple-Boot**):
1. **Android (HyperOS 3 / Android 16)** — основная мобильная ОС.
2. **Ubuntu ARM64 (Linux)** — портативная рабочая станция.
3. **Windows 11 on ARM64 (Build 26100)** — полноценная настольная ОС с поддержкой x86/x64 эмуляции Prism.

Главные принципы безопасности, соблюдавшиеся на протяжении всех этапов:
* Сохранение работоспособности смартфона: прошивка только в слот `boot_a` (никогда не перезаписывать `boot_b` и сырой `boot`).
* Неприкосновенность пользовательских данных Android (`userdata` / `sdc92` никогда не форматировался, данные сохранены).
* Полная изоляция от хостового ПК пользователя (никаких изменений системных дисков ПК, хостового BCD или загрузчиков).

---

## 2. Спецификации оборудования и целевой платформы
* **Устройство:** Xiaomi POCO X7 Pro / Redmi Turbo 4 (`rodin`).
* **SoC:** MediaTek Dimensity 8400-Ultra (`MT6899`), техпроцесс TSMC 4-нм.
* **CPU:** 8 ядер ARMv9 Cortex-A725 (архитектура AArch64).
* **RAM:** 12 ГБ LPDDR5X (базовый адрес физической памяти `0x40000000`).
* **Экран:** 6.67" Flow AMOLED, разрешение 1220×2712, 120 Гц.
* **Аппаратный видеобуфер (OVL):** Шаг строки (stride/pitch) — 1248 пикселей (4992 байта в строке), 32 bpp ARGB8888.
* **Накопитель:** UFS 4.0, базовый адрес контроллера HCI — `0x112B0000` (`ufshci@112b0000`, совместим с `mediatek,mt8183-ufshci`).
* **Стоковый загрузчик:** MediaTek Little Kernel (LK / preloader) + ABL / AVB v4.
* **Среда сборки:** WSL2 (Ubuntu 22.04 LTS), компилятор Clang/LLVM 18, Project Mu Stuart Tool Extensions.

---

## 3. Хронология выполненных этапов

### Этап 1: Извлечение DTB, исследование аппаратуры и запуск экрана (Framebuffer Bring-Up)
* **Что исследовалось:**
  * Извлечён и декомпилирован файл дерева устройств `rodin.dtb` из официальной прошивки `rodin_ru_global_images_OS3.0.300.0.WOJRUXM_16.0`.
  * Определены адреса памяти Framebuffer (`0x70000000`+), тактовые генераторы, шины и контроллеры питания MediaTek.
* **Выявленные проблемы:**
  1. Телефон запускался в UEFI, но на экране появлялась синяя полоса сверху, либо вис логотип POCO, либо экран оставался чёрным.
  2. *Причина 1:* Несовпадение геометрии дисплея. Физическая ширина дисплея равна 1220 пикселей, однако аппаратный оверлей дисплея MediaTek (OVL) требует выравнивания шага строки до 1248 пикселей (4992 байта на строку). Из-за этого при шаге 1220 изображение сдвигалось по диагонали и искажалось.
  3. *Причина 2:* В стандартном драйвере `SimpleFbDxe` альфа-канал пикселей 32-битного цвета оставался равным `0x00`. Аппаратный композитор MediaTek OVL интерпретировал нулевой альфа-канал как 100% прозрачность, скрывая отрисованную картинку.
  4. *Причина 3:* Тайм-аут ожидания в BDS составлял 60 секунд (`PcdPlatformBootTimeOut|60`), создавая ощущение полного зависания.
* **Внесённые изменения в код:**
  * Создан пакет устройства `Platforms/Xiaomi/rodinPkg` (`rodin.dsc`, `rodin.fdf`).
  * Модифицирован `Silicon/Silicium/SiliciumPkg/Drivers/SimpleFbDxe/SimpleFb.c`: принудительно установлен альфа-канал `0xFF` для всех пикселей формата BGR/RGB 32-bpp.
  * В `rodin.dsc` сконфигурированы PCD:
    * `PcdFrameBufferWidth` = 1220
    * `PcdFrameBufferHeight` = 2712
    * `PcdFrameBufferPixelsPerScanLine` = 1248
    * `PcdPlatformBootTimeOut` = 3 (сокращено с 60 секунд до 3 секунд).
  * В образ внедрён фирменный полноэкранный логотип загрузки Project Silicium (`BootLogo.bmp`).

---

### Этап 2: BootShim и проприетарная упаковка ядра MediaTek LK
* **Что исследовалось:**
  * Загрузчик MediaTek Little Kernel (LK) не загружает сырой бинарник EFI напрямую. Он ожидает ядро Linux сжатое специфическим форматом **LZ4 Legacy Block** с фиксированным заголовком `0x184C2102` и блоками по 8 МБ.
  * Механизм передачи управления: LK передаёт аргументы ядра Linux (`x0` = указатель на DTB в DRAM, `x1`..`x3` = 0) по адресу `0x40080000`.
* **Внесённые изменения в код:**
  * Скомпилирован ассемблерный переходник `BootShim/BootShim.S`, который принимает управление от LK, настраивает стек и передаёт исполнение точке входа `SecCore` в `SILICIUM_UEFI.fd`.
  * Написан скрипт `pack_image.py`:
    * Склеивает `BootShim.bin` (144 байта) + `SILICIUM_UEFI.fd` (4 194 304 байта).
    * Сжимает склеенный payload через `lz4.block.compress` в формате MediaTek LK Legacy Block.
    * Упаковывает сжатое ядро в формат Android Boot Image v4 с выравниванием по страницам 4096 байт через `mkbootimg.py`.

---

### Этап 3: Переразметка накопителя UFS 4.0 и развёртывание Windows 11 ARM64
* **Что исследовалось:**
  * Анализ GPT-таблицы блочного устройства `/dev/block/sdc` (внутренняя память UFS 4.0 объёмом 512 ГБ).
  * Раздел `userdata` (`sdc92`) безопасно урезан через parted/resize2fs без потери данных Android.
* **Созданные разделы:**
  1. `sdc94`: **ESP** (EFI System Partition), 1.0 ГБ, файловая система FAT32, метка тома `ESP`.
  2. `sdc95`: **Ubuntu**, 40.0 ГБ, файловая система EXT4, метка тома `Ubuntu`.
  3. `sdc96`: **Windows**, 87.0 ГБ, файловая система NTFS, метка тома `Windows`.
* **Развёрнутые системные компоненты:**
  * На раздел `sdc96` (`Windows`) из официального дистрибутива Windows 11 Pro ARM64 (`install.wim`, Image 3) распакован полный образ системы (~208 000 файлов).
  * На разделе `sdc94` (`ESP`) настроена структура каталогов:
    * `\EFI\Microsoft\Boot\bootmgfw.efi` — диспетчер загрузки Windows.
    * `\EFI\Boot\bootaa64.efi` — стандартный резервный загрузчик UEFI ARM64.
    * `\EFI\Microsoft\Boot\BCD` — хранилище данных конфигурации загрузки с указанием GUID тома Windows (`39fd7c95-a0b8-4bad-afbe-7f8591bb9fc1`), отключенной проверкой подписи драйверов (`testsigning on`, `nointegritychecks on`) для этапа отладки.
    * Шрифты (`Fonts/*.ttf`), локализованные ресурсы (`Resources/bootres.dll`), политики целостности кода (`CIPolicies`).
    * Автоматический исполняемый скрипт `startup.nsh`, запускающий Windows Boot Manager при входе в Shell.

---

### Этап 4: Анализ сбоя детекции UFS в UEFI Shell (`map: no mapping found`)
* **Что исследовалось:**
  * При загрузке `Mu-rodin.img` телефон успешно отображал логотип Project Silicium, по таймауту 3 секунды входил в UEFI Shell, но шелл сообщал: `map: no mapping found` (ни один накопитель не обнаружен).
  * По исходникам `MdeModulePkg/Bus/Ufs/UfsPassThruDxe` и логам были найдены фундаментальные причины:
    1. **Сброс аппаратного линка UniPro/M-PHY:** Стандартный EDK2 при инициализации сбрасывает бит `HCE` (Host Controller Enable) в 0, что разрушает активный UniPro канал между чипсетом MediaTek и микросхемой UFS, настроенный загрузчиком Little Kernel. Повторная инициализация без закрытых драйверов MediaTek невозможна.
    2. **Рассинхронизация процессорного кэша и некогерентный DMA (ARM64 Cache Incoherency):** Процессор Cortex-A725 работает с памятью в режиме Write-Back. Дескрипторы UTP (`UTP_TRD`, `UTP_TMRD`, `UPIU`) выделялись как кэшируемая память. Процессор записывал команды в кэш L1/L2, но они не сбрасывались в физическую DRAM. Контроллер UFS читал нули/мусор из оперативной памяти и зависал по таймауту ожидания Doorbell.
    3. **Отсутствие аппаратных барьеров памяти:** Запись в doorbell-регистры (`UTRLDBR`) происходила без инструкций `DSB` (Data Synchronization Barrier) и `DMB` (Data Memory Barrier), из-за чего шина контроллера запускала операцию до завершения транзакций записи дескриптора в память.
* **Внесённые изменения в код:**
  * В `Silicon/MediaTek/MT6899Pkg/Drivers/UfsPlatformDxe/UfsPlatformDxe.c`:
    * Добавлен протокол `EDKII_UFS_HC_PLATFORM_PROTOCOL` с параметрами `SkipHceReenable = TRUE` и `SkipLinkStartup = TRUE`. Это запретило EDK2 трогать и перезапускать живой канал LK.
    * Подключены библиотеки `CacheMaintenanceLib` и `ArmLib`.
    * В `Mt6899UfsAllocateBuffer` добавлен динамический вызов `EFI_CPU_ARCH_PROTOCOL.SetMemoryAttributes()`, который переводит все страницы памяти дескрипторов UFS DMA в атрибут `EFI_MEMORY_UC` (Uncached / Device memory), с предварительной очисткой и инвалидацией `WriteBackInvalidateDataCacheRange()`.
    * В `Mt6899UfsFreeBuffer` атрибут памяти возвращается обратно в `EFI_MEMORY_WB` перед освобождением страниц.
    * В функциях `Mt6899UfsMap` и `Mt6899UfsUnmap` реализована структура `MT6899_UFS_MAP_INFO` и полноценный сброс линий кэша процессора через `WriteBackDataCacheRange()` (для передачи данных в устройство) и `WriteBackInvalidateDataCacheRange()` (для чтения данных, записанных контроллером DMA в память, с защитой соседних байт кэш-линий).
    * В `Mt6899UfsMmioWrite` и `Mt6899UfsMmioRead` внедрены строгие барьеры `ArmDataSynchronizationBarrier()` и `ArmDataMemoryBarrier()`.
  * В `Silicon/MediaTek/MT6899Pkg/Drivers/UfsPlatformDxe/UfsPlatformDxe.inf`:
    * Добавлены зависимости `CacheMaintenanceLib`, `ArmLib`, протокол `gEfiCpuArchProtocolGuid` и `Depex` на готовность CPU Arch Protocol.
  * В `Platforms/Xiaomi/rodinPkg/Include/APRIORI.inc` и `Include/DXE.inc`:
    * Убедились в ранней диспетчеризации драйверов дисковой подсистемы (`UfsPlatformDxe` -> `UfsPassThruDxe` -> `ScsiBusDxe` -> `ScsiDiskDxe` -> `PartitionDxe` -> `Fat.inf`).
  * В `Silicon/Silicium/SiliciumPkg/Library/BootManagerLib/BootManager.c`:
    * Обеспечен безусловный вызов `EfiBootManagerConnectAll()` до запуска консоли, чтобы все шины и контроллеры монтировали диски.

---

### Этап 5: Устранение сбоя сборщика Stuart, компиляция и упаковка
* **Что исследовалось:**
  * При вызове сборщика `DeviceBuild.py` в WSL2 без параметров переменные `FD_BASE`, `FD_SIZE`, `FD_BLOCKS` оставались пустыми, Stuart генерировал случайную строку-заглушку (`wCALpHrouQVnHYSHsXiG`), из-за чего GenFds падал с ошибкой.
  * Также выяснилась специфика выравнивания boot image v4: любой бинарник в диапазоне 680–684 КБ сжатия LZ4 после дополнения до страниц 4096 байт всегда весит ровно 692 224 байта, что не являлось признаком отсутствия изменений.
* **Внесённые изменения в код и сборка:**
  * Выполнена полная сборка платформы в WSL2 командой:
    ```bash
    python3 Platforms/Xiaomi/rodinPkg/DeviceBuild.py FD_BASE=0x40080000 FD_SIZE=0x400000 FD_BLOCKS=0x400 ENABLE_SECUREBOOT=0 TARGET=RELEASE
    ```
  * Сборка завершилась со статусом `PROGRESS - Success` (код завершения `0x00000000`), скомпилирован обновлённый `SILICIUM_UEFI.fd` (4 194 304 байта).
  * Скриптом `pack_image.py` собран финальный образ [Mu-rodin.img](file:///<USER_HOME>/Downloads/ProjectSilicium/Mu-rodin.img) (SHA-256: `B4853A6C10B2F4E325EA4993E9542E2BB26B011B0921F3CC260ED625760D2827`).
* **Восстановление смартфона:**
  * В раздел `boot_a` телефона прошит стоковый загрузчик HyperOS из официальной прошивки (`D:\Xiaomi\Poco\X7_PRO\rodin_ru_global_images_OS3.0.300.0.WOJRUXM_16.0\images\boot.img`).
  * Смартфон перезагружен и находится в полностью рабочем заводском состоянии Android HyperOS.

---

## 4. Сводная таблица измененных и созданных файлов

| Файл / Каталог | Тип | Назначение и суть изменений |
| :--- | :--- | :--- |
| `Silicon/MediaTek/MT6899Pkg/Drivers/UfsPlatformDxe/UfsPlatformDxe.c` | Изменен | Полный драйвер платформы UFS: кэш-когерентность DMA, барьеры памяти, флаги сохранения линка LK. |
| `Silicon/MediaTek/MT6899Pkg/Drivers/UfsPlatformDxe/UfsPlatformDxe.inf` | Изменен | Добавлены библиотеки `CacheMaintenanceLib`, `ArmLib`, GUID `CpuArchProtocol` и Depex. |
| `Silicon/Silicium/SiliciumPkg/Drivers/SimpleFbDxe/SimpleFb.c` | Изменен | Принудительная установка альфа-канала `0xFF` для устранения прозрачности оверлея MediaTek OVL. |
| `Silicon/Silicium/SiliciumPkg/Drivers/SimpleFbDxe/SimpleFbDxe.inf` | Изменен | Обновлены зависимости и конфигурационные флаги драйвера дисплея. |
| `Silicon/Silicium/SiliciumPkg/Library/BootManagerLib/BootManager.c` | Изменен | Добавлен вызов `EfiBootManagerConnectAll()` до инициализации консоли. |
| `Silicon/Silicium/SiliciumPkg/Library/MsBootOptionsLib/MsBootOptionsLib.c` | Изменен | Добавлена регистрация опций загрузки накопителей и UEFI Shell. |
| `BootShim/BootShim.S` | Изменен | Ассемблерный трамплин для передачи управления из 64-битного MediaTek LK в UEFI SecCore. |
| `Platforms/Xiaomi/rodinPkg/rodin.dsc` | Создан | Описание платформы rodin: память, разрешение 1220×2712, pitch 1248, драйверы UFS и Shell. |
| `Platforms/Xiaomi/rodinPkg/rodin.fdf` | Создан | Описание флэш-образа FD: FVMAIN, FVMAIN_COMPACT, секции APRIORI и DXE. |
| `Platforms/Xiaomi/rodinPkg/DeviceBuild.py` | Создан | Скрипт сборки на базе Stuart Edk2 Platform Build. |
| `pack_image.py` | Создан | Скрипт компоновки `BootShim.bin` + `SILICIUM_UEFI.fd` в формат MediaTek LZ4 Legacy и Android Boot v4. |
| `<USER_HOME>\Downloads\ProjectSilicium\Mu-rodin.img` | Артефакт | Готовый собранный образ UEFI для загрузки/прошивки в `boot_a`. |
| `/dev/block/sdc94` (ESP на смартфоне) | Раздел UFS | Раздел EFI System Partition (1 ГБ FAT32) с файлами `bootmgfw.efi`, `bootaa64.efi`, BCD и `startup.nsh`. |
| `/dev/block/sdc96` (Windows на смартфоне) | Раздел UFS | Системный раздел Windows (87 ГБ NTFS) с развёрнутой ОС Windows 11 Pro ARM64. |

---

# English Version of the Report

## 1. Project Overview & Objectives
The goal of this project is to port the open-source **UEFI environment (Project Silicium / Mu-Silicium)** to the **Xiaomi POCO X7 Pro / Redmi Turbo 4** (codename `rodin`) powered by the TSMC 4nm **MediaTek Dimensity 8400-Ultra (`MT6899`)** SoC to establish a **Triple-Boot** configuration:
1. **Android (HyperOS 3 / Android 16)** — the primary mobile operating system.
2. **Ubuntu ARM64 (Linux)** — portable developer workstation.
3. **Windows 11 on ARM64 (Build 26100)** — full desktop OS with Prism x86/x64 dynamic binary translation.

Core safety constraints enforced throughout the project:
* Phone preservation: Flashing is strictly limited to slot `boot_a` (never touch `boot_b` or raw `boot`).
* Android user data integrity (`userdata` / `sdc92` was never formatted or wiped).
* Absolute isolation of the host PC (no touching PC host disks, host BCD, or host bootloaders).

---

## 2. Hardware & Platform Specifications
* **Device:** Xiaomi POCO X7 Pro / Redmi Turbo 4 (`rodin`).
* **SoC:** MediaTek Dimensity 8400-Ultra (`MT6899`), TSMC 4nm process.
* **CPU:** 8× ARMv9 Cortex-A725 cores (AArch64 architecture).
* **RAM:** 12 GB LPDDR5X (Physical system memory base address: `0x40000000`).
* **Display:** 6.67" Flow AMOLED, 1220×2712 resolution, 120 Hz refresh rate.
* **Hardware Framebuffer (OVL):** Hardware scanline stride/pitch: 1248 pixels (4992 bytes per line), 32 bpp ARGB8888.
* **Storage:** UFS 4.0, HCI MMIO base address: `0x112B0000` (`ufshci@112b0000`, compatible with `mediatek,mt8183-ufshci`).
* **Stock Bootloader:** MediaTek Little Kernel (LK / preloader) + ABL / Android Verified Boot v4.
* **Build Environment:** WSL2 (Ubuntu 22.04 LTS), Clang/LLVM 18 toolchain, Project Mu Stuart Tool Extensions.

---

## 3. Chronological Phases & Technical Milestones

### Phase 1: DTB Extraction, Hardware Reverse Engineering & Display Bring-Up
* **Investigation:**
  * Extracted and decompiled `rodin.dtb` from the official factory ROM (`rodin_ru_global_images_OS3.0.300.0.WOJRUXM_16.0`).
  * Identified Framebuffer physical MMIO base (`0x70000000`+), MediaTek clocks, power regulators, and UFS HCI controller base (`0x112b0000`).
* **Identified Issues & Root Causes:**
  1. Booting UEFI produced either a blue bar at the top, a freeze on the POCO logo, or a black screen.
  2. *Root Cause 1:* Display geometry mismatch. Visible resolution is 1220 pixels wide, but MediaTek's hardware overlay (OVL) engine requires a scanline pitch aligned to 1248 pixels (4992 bytes). Rendering with a 1220-pixel stride caused diagonal tearing and buffer wrap-around.
  3. *Root Cause 2:* In standard `SimpleFbDxe`, the 32-bit pixel alpha channel defaulted to `0x00`. The MediaTek OVL hardware compositor treated `Alpha = 0x00` as 100% transparent, hiding the drawn screen buffer.
  4. *Root Cause 3:* BDS boot timeout was set to 60 seconds (`PcdPlatformBootTimeOut|60`), making the device appear hung.
* **Code Changes Implemented:**
  * Created platform package `Platforms/Xiaomi/rodinPkg` (`rodin.dsc`, `rodin.fdf`).
  * Patched `Silicon/Silicium/SiliciumPkg/Drivers/SimpleFbDxe/SimpleFb.c`: forced `Alpha = 0xFF` on all 32-bpp pixel operations.
  * In `rodin.dsc`, configured:
    * `PcdFrameBufferWidth` = 1220
    * `PcdFrameBufferHeight` = 2712
    * `PcdFrameBufferPixelsPerScanLine` = 1248
    * `PcdPlatformBootTimeOut` = 3 (reduced from 60 seconds to 3 seconds).
  * Integrated custom Project Silicium OEM boot logo (`BootLogo.bmp`).

---

### Phase 2: BootShim Implementation & MediaTek LK Packaging
* **Investigation:**
  * MediaTek Little Kernel (LK) does not support loading bare EFI executables. It expects an ARM64 Linux kernel wrapped in a proprietary **LZ4 Legacy Block** compression format (Magic header `0x184C2102`, 8 MB chunks).
  * Control handover: LK passes control with `x0` pointing to the DTB in physical DRAM at `0x40080000`.
* **Code Changes Implemented:**
  * Authored `BootShim/BootShim.S`: an assembly stub that receives execution from LK, configures early stack pointers, and branches directly to `SecCore` inside `SILICIUM_UEFI.fd`.
  * Implemented `pack_image.py`:
    * Combines `BootShim.bin` (144 bytes) + `SILICIUM_UEFI.fd` (4,194,304 bytes).
    * Compresses the binary using LZ4 legacy block format.
    * Packs the kernel into Android Boot Image v4 format with 4096-byte page alignment via `mkbootimg.py`.

---

### Phase 3: UFS 4.0 Partitioning & Windows 11 ARM64 Deployment
* **Investigation:**
  * Analyzed GPT partition structure on `/dev/block/sdc` (internal 512 GB UFS 4.0 storage).
  * Safely shrunk `userdata` (`sdc92`) using parted/resize2fs without destroying Android user data.
* **Partitions Created:**
  1. `sdc94`: **ESP** (EFI System Partition), 1.0 GB, FAT32, label `ESP`.
  2. `sdc95`: **Ubuntu**, 40.0 GB, EXT4, label `Ubuntu`.
  3. `sdc96`: **Windows**, 87.0 GB, NTFS, label `Windows`.
* **System Files Deployed:**
  * Extracted Windows 11 Pro ARM64 build 26100 (~208,000 files) from `install.wim` (Image 3) into `sdc96`.
  * Configured `sdc94` (`ESP`):
    * `\EFI\Microsoft\Boot\bootmgfw.efi` — Windows Boot Manager.
    * `\EFI\Boot\bootaa64.efi` — Standard UEFI ARM64 bootloader.
    * `\EFI\Microsoft\Boot\BCD` — Configured with Windows volume PARTUUID `39fd7c95-a0b8-4bad-afbe-7f8591bb9fc1`, test signing enabled (`testsigning on`, `nointegritychecks on`).
    * Fonts (`Fonts/*.ttf`), localized resources (`Resources/bootres.dll`), code integrity policies (`CIPolicies`).
    * Automated launch script `startup.nsh` to run Windows Boot Manager automatically from UEFI Shell.

---

### Phase 4: Root-Cause Analysis of UFS Failure (`map: no mapping found`)
* **Investigation:**
  * When booting `Mu-rodin.img`, UEFI displayed the logo, elapsed 3 seconds, and dropped into UEFI Shell with `map: no mapping found` (no block devices enumerated).
  * By inspecting EDK2 `UfsPassThruDxe` and hardware registers, two critical blockers were uncovered:
    1. **UniPro/M-PHY Link Teardown:** EDK2's default driver writes `0` to the `HCE` register (Host Controller Enable) to reset the controller. On MediaTek platforms, clearing `HCE` destroys the active M-PHY UniPro link established by LK, which cannot be re-established without proprietary PHY calibration.
    2. **ARM64 CPU Cache Incoherency & Non-Coherent DMA:** Cortex-A725 CPU executes with L1/L2 Write-Back caches. Common buffer DMA descriptors (`UTP_TRD`, `UTP_TMRD`, `UPIU`) were allocated as normal cached memory. The CPU wrote commands to cache lines that were never flushed to physical DRAM. The UFS DMA controller read zeroes or stale memory from DRAM, causing Doorbell timeouts and command failure.
    3. **Missing Memory Barriers:** Register doorbell writes (`UTRLDBR`) occurred without preceding `DSB`/`DMB` instructions, allowing the hardware doorbell to trigger before descriptor writes committed to DRAM.
* **Code Changes Implemented:**
  * In `Silicon/MediaTek/MT6899Pkg/Drivers/UfsPlatformDxe/UfsPlatformDxe.c`:
    * Implemented `EDKII_UFS_HC_PLATFORM_PROTOCOL` with `SkipHceReenable = TRUE` and `SkipLinkStartup = TRUE` to preserve LK's active UniPro link.
    * Integrated `CacheMaintenanceLib` and `ArmLib`.
    * In `Mt6899UfsAllocateBuffer`, invoked `EFI_CPU_ARCH_PROTOCOL.SetMemoryAttributes()` to set DMA descriptor pages to `EFI_MEMORY_UC` (Uncached Device memory), accompanied by `WriteBackInvalidateDataCacheRange()`.
    * In `Mt6899UfsFreeBuffer`, restored attributes to `EFI_MEMORY_WB` before releasing pages.
    * In `Mt6899UfsMap` and `Mt6899UfsUnmap`, implemented `MT6899_UFS_MAP_INFO` tracking and clean cache maintenance using `WriteBackDataCacheRange()` (for host-to-device transfers) and `WriteBackInvalidateDataCacheRange()` (for device-to-host transfers to avoid partial cache line clobbering).
    * In `Mt6899UfsMmioWrite` and `Mt6899UfsMmioRead`, enforced strict `ArmDataSynchronizationBarrier()` and `ArmDataMemoryBarrier()` calls before and after register accesses.
  * In `Silicon/MediaTek/MT6899Pkg/Drivers/UfsPlatformDxe/UfsPlatformDxe.inf`:
    * Added dependencies for `CacheMaintenanceLib`, `ArmLib`, and Depex on `gEfiCpuArchProtocolGuid`.
  * In `Platforms/Xiaomi/rodinPkg/Include/APRIORI.inc` & `Include/DXE.inc`:
    * Verified early dispatch ordering: `UfsPlatformDxe` -> `UfsPassThruDxe` -> `ScsiBusDxe` -> `ScsiDiskDxe` -> `PartitionDxe` -> `Fat.inf`.
  * In `Silicon/Silicium/SiliciumPkg/Library/BootManagerLib/BootManager.c`:
    * Enforced `EfiBootManagerConnectAll()` before console setup.

---

### Phase 5: Stuart Build System Fix, Full Compilation & Stock Restoration
* **Investigation:**
  * Discovered why the previous build did not update `SILICIUM_UEFI.fd`: Stuart invocations without explicit build variables defaulted `FD_BASE`, `FD_SIZE`, and `FD_BLOCKS` to unpopulated random strings (`wCALpHrouQVnHYSHsXiG`), causing GenFds to abort and leaving the old FD in place.
  * Explained page alignment: Android Boot Image v4 aligns payloads to 4096-byte pages. Any LZ4 payload between 680 KB and 684 KB produces an identical file size of 692,224 bytes `(169 pages × 4096)`.
* **Build Execution:**
  * Rebuilt the entire UEFI platform in WSL2 Ubuntu 22.04:
    ```bash
    python3 Platforms/Xiaomi/rodinPkg/DeviceBuild.py FD_BASE=0x40080000 FD_SIZE=0x400000 FD_BLOCKS=0x400 ENABLE_SECUREBOOT=0 TARGET=RELEASE
    ```
  * Build completed successfully with `PROGRESS - Success` (Return Code: `0x00000000`).
  * Fresh `SILICIUM_UEFI.fd` (4,194,304 bytes) generated and packaged into [Mu-rodin.img](file:///<USER_HOME>/Downloads/ProjectSilicium/Mu-rodin.img) (SHA-256: `B4853A6C10B2F4E325EA4993E9542E2BB26B011B0921F3CC260ED625760D2827`).
* **Device Restoration:**
  * Restored official stock `boot.img` to `boot_a` from `D:\Xiaomi\Poco\X7_PRO\rodin_ru_global_images_OS3.0.300.0.WOJRUXM_16.0\images\boot.img`.
  * Rebooted device into fully functional stock Android HyperOS.

---

## 5. File Modification & Creation Summary Table

| Path | Status | Description of Changes |
| :--- | :--- | :--- |
| `Silicon/MediaTek/MT6899Pkg/Drivers/UfsPlatformDxe/UfsPlatformDxe.c` | Modified | UFS platform driver: non-coherent DMA cache management, hardware memory barriers, LK link handover. |
| `Silicon/MediaTek/MT6899Pkg/Drivers/UfsPlatformDxe/UfsPlatformDxe.inf` | Modified | Added `CacheMaintenanceLib`, `ArmLib`, `CpuArchProtocol` GUID and Depex. |
| `Silicon/Silicium/SiliciumPkg/Drivers/SimpleFbDxe/SimpleFb.c` | Modified | Forced Alpha channel `0xFF` on 32-bpp pixel output to fix MediaTek OVL compositor transparency. |
| `Silicon/Silicium/SiliciumPkg/Drivers/SimpleFbDxe/SimpleFbDxe.inf` | Modified | Updated driver entry and configuration dependencies. |
| `Silicon/Silicium/SiliciumPkg/Library/BootManagerLib/BootManager.c` | Modified | Enforced `EfiBootManagerConnectAll()` call before console setup. |
| `Silicon/Silicium/SiliciumPkg/Library/MsBootOptionsLib/MsBootOptionsLib.c` | Modified | Registered internal storage and UEFI Shell boot options. |
| `BootShim/BootShim.S` | Modified | ARM64 assembly bridge between MediaTek LK kernel entry and UEFI SecCore. |
| `Platforms/Xiaomi/rodinPkg/rodin.dsc` | Created | Platform description: memory map, 1220×2712 resolution, 1248 pitch, UFS & Shell components. |
| `Platforms/Xiaomi/rodinPkg/rodin.fdf` | Created | Flash device layout: FVMAIN, FVMAIN_COMPACT, APRIORI & DXE driver dispatch lists. |
| `Platforms/Xiaomi/rodinPkg/DeviceBuild.py` | Created | Stuart-compatible platform build script. |
| `pack_image.py` | Created | Tool to merge `BootShim.bin` + `SILICIUM_UEFI.fd` into MediaTek LZ4 Legacy boot image. |
| `<USER_HOME>\Downloads\ProjectSilicium\Mu-rodin.img` | Artifact | Fully compiled, ready-to-test UEFI boot image. |
| `/dev/block/sdc94` (ESP) | Partition | 1.0 GB FAT32 ESP containing `bootmgfw.efi`, `bootaa64.efi`, BCD, fonts, and `startup.nsh`. |
| `/dev/block/sdc96` (Windows) | Partition | 87.0 GB NTFS partition containing full Windows 11 Pro ARM64 installation. |
