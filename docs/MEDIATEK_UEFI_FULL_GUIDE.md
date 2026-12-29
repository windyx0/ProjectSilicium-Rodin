# Полное инженерное руководство: порт UEFI (Project Silicium) + Windows 11 ARM64 на MediaTek (на базе реального порта POCO X7 Pro `rodin` / MT6899 + чек-лист для Redmi 9A `dandelion`)

Этот документ фиксирует полный цикл планирования, реального пошагового выполнения, отладки на физическом железе, найденных багов и рабочих решений, полученных при портировании **Project Silicium (Mu-Silicium UEFI + Windows 11 ARM64)** на смартфон **Xiaomi POCO X7 Pro (`rodin`, MT6899)** — в формате готовой методики, по которой можно поднимать UEFI с нуля на другом MediaTek-смартфоне (включая **Redmi 9A / `dandelion`, MT6762G Helio G25**).

---

## 1. Общая архитектура загрузки

На ARM64-смартфоне MediaTek UEFI запускается **вместо ядра Linux** как payload загрузчика Little Kernel (LK). Цепочка передачи управления выглядит так:

```mermaid
flowchart TD
    BROM["MediaTek BootROM (BROM)"] --> PL["Preloader (инициализация DRAM, PMIC)"]
    PL --> ATF["ARM Trusted Firmware (EL3, PSCI, SMC)"]
    ATF --> LK["Little Kernel (LK): инициализация экрана (OVL), UFS/eMMC, распаковка boot.img"]
    LK -->|"x0 = DTB в DRAM, переход на kernel load addr"| BS["BootShim.bin: отключение TopRGU Watchdog + ранние маркеры FB"]
    BS --> SEC["UEFI SEC Phase: настройка стека, переход в C-код SecCore"]
    SEC --> PEI["UEFI PEI Phase: HOBs, карта физической памяти (MemoryMap)"]
    PEI --> DXE["UEFI DXE Phase: GIC, Timer, SimpleFbDxe (GOP), Storage (UFS/MSDC), FatDxe, ACPI"]
    DXE --> BDS["UEFI BDS Phase: BootManager.efi (тач/кнопки) / UEFI Shell"]
    BDS -->|"\\EFI\\Microsoft\\Boot\\bootmgfw.efi"| WBM["Windows Boot Manager (bootmgfw.efi) -> winload.efi"]
    WBM -->|"ExitBootServices + ACPI (DSDT/MADT/FADT/GTDT)"| NT["Windows 11 ARM64 (ntoskrnl.exe) + кастомные KMDF/KMDOD/VHF-драйверы"]
```

### Ключевые правила перед началом работы
1. **Не трогайте рабочий слот / сделайте полный дамп перед любыми экспериментами.** На A/B-устройствах (`rodin`) UEFI прошивался только в один слот (`boot_a` или `boot_b`), второй слот всегда оставался стоковым Android. На A-only устройствах (Redmi 9A) используйте **mtkclient (BROM)** для полного дампа и мгновенного восстановления.
2. **Данные Android (`userdata`) неприкосновенны.** Перед изменением GPT обязательно делайте бэкап и сжимайте `userdata` только через штатные offline-утилиты (`resize.f2fs` / `resize2fs`) после проверки `fsck`.
3. **Изоляция хоста.** Все правки BCD, реестра, EFI-файлов и драйверов выполняются строго на разделах телефона (через ADB/TWRP/Recovery или образ на диске), не затрагивая загрузчик ПК.

---

## 2. Этап 0: Подготовка, бэкапы и окружение сборки

### 2.1. Обязательные бэкапы со смартфона
Перед первым тестом сохраните на ПК:
- `boot.img` / `boot_a.img` / `boot_b.img` (и `vendor_boot`, `init_boot`, `dtbo`, `vbmeta` если есть);
- `lk.img` (Little Kernel — главный источник адресов дисплея и логики инициализации);
- `preloader` и таблицу разделов GPT (`sgdisk --backup=gpt_orig.bin /dev/block/...`);
- `userdata` (или важные данные пользователя).

На `rodin` были заранее сняты бэкапы (`stock_boot.img`, `gpt.bin`, `gpt_sdc_orig.sgdisk`, полный tar-бэкап `userdata`), а также для `BootManager.efi` скопирован `stock_boot.img` прямо на `ESP` для возврата в Android/Recovery прямо из меню UEFI.

### 2.2. Среда сборки
- **UEFI (EDK2 / Mu-Silicium):** WSL2 (Ubuntu 22.04), Clang/LLVM + `stuart_setup` / `stuart_update` / `stuart_build`, Python 3 (`lz4`, `mkbootimg`).
- **Windows-драйверы (опционально после старта UEFI):** Windows WDK + Windows SDK 10.0.26100.0 (ARM64), `clang-cl` / MSVC ARM64, `inf2cat.exe`, `signtool.exe` + локальный тестовый сертификат (`<RODIN_DRIVER_PFX>` / `.cer`, установленный в `ROOT` хранилище целевой Windows).

---

## 3. Этап 1: Реверс-инжиниринг железа из стоковой прошивки

Нельзя писать карту памяти, `DSDT` и PCD «вслепую». Нужно собрать **карту железа** из трёх источников на самом устройстве (или из стоковой прошивки):

1. **Device Tree (`dtb` / `dtbo`):**
   - Извлеките `dtb` из `boot.img` / `vendor_boot.img` и декомпилируйте через `dtc -I dtb -O dts -o devicetree.dts dtb`.
   - Ищите узлы:
     - `memory` / `mblock` / `reserved-memory` (физ. адрес начала RAM, размер, **запретные зоны ATF/TEE/SCP/CCCI/Framebuffer**);
     - `interrupt-controller` (GICv3 `GICD` + `GICR` или GICv2 `GICD` + `GICC`);
     - `timer` (PPI IRQ для Non-Secure EL1 Timer, обычно 30 / `0x1E`, часто `arm,armv8-timer`);
     - `rgu` / `toprgu` / `watchdog` (адрес Watchdog, чтобы отключить его в `BootShim`, иначе телефон перезагрузится через 10–30 секунд);
     - `ufshci` или `mmc` (`msdc@11230000` на eMMC-чипах MediaTek);
     - `uart0` / `uart1` (базовый адрес `0x11001000`/`0x11002000` + IRQ);
     - `keypad` / `kpd` (физические кнопки `Vol+`/`Vol-`);
     - контроллер тачскрина (`i2c`/`spi`, адреса, GPIO `reset`/`int`), USB (`xhci`/`mtu3`), батарея/PMIC (чаще через `PWRAP` / `SPMI`).
2. **Живые дампы из Android (при наличии root):**
   - `cat /proc/iomem` -> реальная карта физической памяти и всех `reserved` областей (`iomem_dump.txt`);
   - `dmesg` / `/sys/firmware/devicetree/base` -> активный Framebuffer, режим шины накопителя, частоты;
   - `ls -la /dev/block/by-name` -> точные номера разделов.
3. **Дизассемблирование `lk.img` (критично для дисплея!):**
   - Найдите в `lk.img` (Ghidra / IDA / objdump AArch64) адрес `phys_fb` / `fb_base` и функции расчёта шага строки (`stride`/`pitch`). Именно дизассемблер `lk.img` на `rodin` показал, что при ширине экрана `1220` реальный шаг буфера равен `1248` пикселей (`4992` байта).

### Пример реальной карты железа (`rodin` / MT6899)
| Компонент | Значение на `rodin` |
|---|---|
| CPU | 8× Cortex-A725 (4+3+1) |
| Framebuffer | `0xFCC20000`, размер `0x033D0000`, `1220×2712 @ 32bpp`, **pitch = 1248 px (4992 B)** |
| GIC | ARM GICv3: `GICD = 0x0C400000`, `GICR = 0x0C440000` (2 MB) |
| UART | `0x11001000` (UART0), `0x11002000` (UART1) |
| Хранилище | UFS 4.0: `0x112B0000` (`PHY 0x112A0000`, IRQ `0x2E3`) |
| Кнопки | Keypad Controller `0x1C00E000` (IRQ `0xFA`) |

---

## 4. Этап 2: BootShim, упаковка образа и сборка UEFI

### 4.1. Зачем нужен `BootShim`
MediaTek LK считает, что загружает Linux ARM64: передаёт в `x0` указатель на DTB и прыгает в точку входа ядра (`0x40080000` или `base + kernel_offset` из заголовка `boot.img`).
`BootShim.S` (небольшой ассемблерный код перед `SILICIUM_UEFI.fd`) должен:
1. Отключить **TopRGU Watchdog** (запись нужного ключа сброса/отключения в регистр `WDT_MODE`).
2. *(Опционально для отладки без UART)* Закрасить небольшой цветной прямоугольник в начале Framebuffer — это сразу подтвердит, что LK реально передал управление в ваш код!
3. Подготовить стек и прыгнуть в `SecCore` (`FD_BASE` внутри `SILICIUM_UEFI.fd`).

### 4.2. Особенности упаковки для MediaTek LK (`pack_image.py`)
1. LK часто ждёт ядро, сжатое в специфический формат **LZ4 Legacy Block** (magic `0x184C2102`, блоки по 8 МБ) или `gzip` (на более старых чипах, включая MT6762 — **проверить заголовок стокового `boot.img`!**).
2. На новых SoC с `Android Boot Image v3/v4` образ должен собираться с **выравниванием по страницам 4096 байт** (`mkbootimg.py --header_version 4`). Причём из-за выравнивания сжатый payload 680–684 КБ даёт одинаковый размер файла — не пугайтесь этого при проверке, ориентируйтесь на SHA-256.

### 4.3. Создание пакета платформы в `Mu-Silicium`
Создаётся каталог `Platforms/Xiaomi/<codename>Pkg/`:
- `<codename>.dsc` — описание памяти, базовых адресов (`PcdFdBaseAddress`, `PcdGicDistributorBase`, `PcdFrameBufferWidth/Height/PixelsPerScanLine`, таймер, драйверы, библиотеки).
- `<codename>.fdf` — раскладка флеш-образа (`FVMAIN`, `FVMAIN_COMPACT`), списки `APRIORI.inc` и `DXE.inc`.
- `DeviceBuild.py` — обёртка над Stuart.

> **Важная грабля со Stuart (`DeviceBuild.py`):** при вызове без обязательных переменных (`FD_BASE`, `FD_SIZE`, `FD_BLOCKS`) Stuart на `rodin` подставлял случайную строку-заглушку (`wCALpHrouQVnHYSHsXiG`), `GenFds` падал и оставлял старый `.fd`. Всегда передавайте их явно:
> ```bash
> python3 Platforms/Xiaomi/rodinPkg/DeviceBuild.py FD_BASE=0x40080000 FD_SIZE=0x400000 FD_BLOCKS=0x400 ENABLE_SECUREBOOT=0 TARGET=RELEASE
> ```

---

## 5. Этап 3: Bring-up экрана (GOP / `SimpleFbDxe`) и Boot Manager

На этом этапе UEFI уже стартует, но на экране часто видны диагональные полосы или чёрный экран. Реальные проблемы, которые мы поймали на MediaTek OVL:

### 5.1. Диагональные полосы (`Pitch Mismatch`)
- **Симптом:** картинка с логотипом превращается в кривые диагональные полосы.
- **Причина:** контроллер дисплея MediaTek (OVL / SMI LARB) выравнивает шаг строки по **128 байт** (или по 32 пикселя). На `rodin` при ширине `1220 px`:
  $$\text{align}_{128}(1220 \times 4 = 4880) = 4992\text{ байт} = 1248\text{ пикселей}.$$
  Пока `PcdFrameBufferPixelsPerScanLine` стоял `1220`, каждая строка съезжала на `28` пикселей!
- **Решение:** выставить точный `PcdFrameBufferPixelsPerScanLine` из анализа `lk.img` (для `rodin` — `1248`).

### 5.2. Чёрный экран при работающем UEFI (`Alpha = 0x00`)
- **Симптом:** `BootShim` или UEFI рисуют в память, но экран чёрный.
- **Причина:** MediaTek OVL читает 32-битные пиксели как `ARGB8888` **с активным аппаратным альфа-каналом**. Стандартный `SimpleFbDxe` оставляет старший байт (Alpha) равным `0x00`, и OVL считает картинку на 100% прозрачной!
- **Решение:** в `SimpleFb.c` принудительно выставлять `pixel |= 0xFF000000;` на каждую запись пикселя, использовать корректный барьер памяти (`ArmDataSynchronizationBarrier`) и тип памяти Framebuffer (`Write-Combining` / `Write-Through`, с очисткой кэша при необходимости).

### 5.3. Зависание на 60 секунд и отсутствие UI выбора ОС
- Уменьшите `PcdPlatformBootTimeOut` (например, до `3`).
- Встройте **UEFI Shell (`Shell.efi`)** в образ сразу за основным хранилищем — при отсутствии загрузчиков вы сразу получите командную строку `Shell>` для проверки `map`, `dmem`, `ls`.
- На `rodin` мы также написали графический **Boot Manager (`BootManager.efi`)** с крупным UI под портретный экран: поддержка тача + кнопок `Vol+`/`Vol-`/`Power`, 5-секундный автозапуск Windows 11, а также пункт `Android Recovery` (который прошивает `stock_boot.img` с `ESP` обратно в boot и пишет `boot-recovery` в `misc`).

---

## 6. Этап 4: Хранилище (UFS / eMMC), GPT и FAT32

Если UEFI запустился и попал в Shell, следующая цель — увидеть накопитель и примонтировать `FS0:`.

### 6.1. Почему UEFI не видит диски (`map: no mapping found`)
На `rodin` (UFS 4.0) проблема оказалась сразу в **трёх** местах:
1. **Разрыв активного линка из LK:** стандартный EDK2 `UfsPassThruDxe` при старте сбрасывал `HCE = 0`, разрушая UniPro/M-PHY соединение, поднятое LK. Без проприетарного PHY-кода MediaTek заново оно не поднималось. **Фикс:** `EDKII_UFS_HC_PLATFORM_PROTOCOL` с `SkipHceReenable = TRUE` и `SkipLinkStartup = TRUE` (а при необходимости — аппаратный сброс `RST_N` через ARM SMC `MTK_SIP_UFS_CONTROL` + очистка `IS.ULSS`).
2. **Кэш-некогерентный DMA на ARM64:** ядра Cortex работают с Write-Back кэшем. Дескрипторы DMA выделялись как обычная кэшируемая память — CPU держал команды в L1/L2, а контроллер читал из DRAM нули и падал по таймауту Doorbell. **Фикс:**
   - В `AllocateBuffer`: перевод DMA-буферов в `EFI_MEMORY_UC` через `EFI_CPU_ARCH_PROTOCOL.SetMemoryAttributes()` + `WriteBackInvalidateDataCacheRange()`.
   - В `Map`/`Unmap`: `WriteBackDataCacheRange()` перед передачей устройству и `WriteBackInvalidateDataCacheRange()` после приёма от устройства.
   - В `MmioRead`/`MmioWrite`: строгие `ArmDataSynchronizationBarrier()` (`DSB`) и `ArmDataMemoryBarrier()` (`DMB`).
3. **Зависимость модулей `APRIORI.inc` / `DXE.inc`:**

> **Ловушка FAT32 (`SimpleFileSystem: Not Found, count=0`):**
> Драйвер `Fat.inf` зависит от протокола `gEfiUnicodeCollation2ProtocolGuid`. Если в `APRIORI.inc` / `DXE.inc` `Fat.inf` стоит **до** `EnglishDxe.inf`, драйвер FAT молча не стартует и ни один `FAT32` раздел не появится как `FS0:`! Всегда ставьте `EnglishDxe.inf` **строго перед** `Fat.inf`.

### 6.2. Разметка накопителя под Dual/Triple-Boot
После сжатия `userdata`:
- **ESP** (`FAT32`, ~512 МБ – 1 ГБ, type GUID `EF00` / EFI System Partition) — для `\EFI\Microsoft\Boot\bootmgfw.efi`, `BCD`, `BootManager.efi`, `startup.nsh`.
- **Windows** (`NTFS`, минимум ~20–25+ ГБ для урезанной/ARM64 Windows 11) — системный раздел `C:`.

---

## 7. Этап 5: Таблицы ACPI для Windows 11 ARM64

Чтобы `winload.efi` передал управление ядру Windows и ядро видело CPU, прерывания и устройства, нужны корректные таблицы ACPI:
- **XSDT / RSDP:** проверьте, что в `XSDT` нет нулевых (`0x0`) указателей! (На `rodin` из-за NULL-записи в XSDT `bootmgfw.efi` падал с Data Abort на `BlAcpiFindTable` до запуска ядра).
- **FADT:** флаг `HW_REDUCED_ACPI`, корректный `ARM_BOOT_ARCH` (PSCI compliant, HVC или SMC — как в `DTB`/`ATF`).
- **MADT (APIC):** точные `MPIDR` (Affinity `Aff0`/`Aff1`/`Aff2`) всех ядер CPU, адреса `GICD` и `GICR` (GICv3) или `GICD` + `GICC` (GICv2).
- **GTDT:** адреса/IRQ системного таймера ARM Generic Timer (`CntReadBase`, EL1 Non-Secure PPI IRQ, EL2 если нужно).
- **DBG2 / SPCR:** при наличии UART — упрощает жизнь, если удаётся подпаяться к UART или вывести ранние логи.
- **DSDT:**
  - Для некогерентных SoC MediaTek критично задавать `_CCA` = `0` (Cache Coherency Attribute = non-coherent), иначе встроенные контроллеры (UFS/eMMC, USB и др.) с DMA на ARM64 будут читать мусор из памяти.
  - Описываются узлы контроллера накопителя (`_CRS` MMIO + IRQ), кнопок, тачскрина, дисплея/backlight, батареи/сенсоров и т. д.

---

## 8. Этап 6: Запуск Windows 11 ARM64 и отладка «вслепую»

### 8.1. Развёртывание и BCD
1. Распакуйте `install.wim` Windows 11 ARM64 на NTFS-раздел (`dism /Apply-Image`).
2. Сформируйте `EFI\Microsoft\Boot\BCD` с указанием `PARTUUID` нового NTFS-раздела и включите:
   - `testsigning on` (обязательно для самоподписанных драйверов);
   - `nointegritychecks on`;
   - `bootstatuspolicy IgnoreAllFailures` (чтобы после сбоя не уходить в вечный Recovery).

### 8.2. Как отлаживать `bootmgfw.efi` и `winload.efi` без UART
Когда нет аппаратного UART (как на большинстве телефонов), зависание на логотипе может длиться минутами без единого сообщения. На `rodin` сработала методика **визуальных маркеров и перехватчиков**:
- **Цветные квадраты в верхнем крае Framebuffer (`0xFCC20000`):** entry `bootmgfw`, вход в `BmMain`, успех `BlInitializeLibrary`, вызов `winload.efi`, вход в `winload.efi`. По цвету последнего квадрата сразу видно, на каком шаге остановилась загрузка.
- **Перехват `BmFatalErrorDisplay` и CPU Exception Handler:** при ошибке вместо бесконечного ожидания клавиши Enter (`BmRecoveryWaitForUserInput`) выводит на экран код `NTSTATUS` (например `0xC0000428`, `0xC000000D`) или регистры `ELR`, `ESR`, `FAR`.
- **Типичные падения Windows Boot Manager / `winload` на телефоне:**
  1. `0xC0000428` (`STATUS_INVALID_IMAGE_HASH`) — если патчили `winload.efi`/`bootmgfw.efi` без обхода Authenticode (на `rodin` ставили байпас подписи и корректно пересчитывали PE CheckSum).
  2. Пересечение `MemoryMap` UEFI с областями ATF/TEE/EL3/Framebuffer -> мгновенный Synchronous Abort / reboot при `ExitBootServices`. Проверяйте карту памяти UEFI против `/proc/iomem`!
  3. **`BAD_SYSTEM_CONFIG_INFO (0x74)` после жёстких перезагрузок (кнопкой питания):** при аварийной потере питания NTFS оставляет кусты реестра (`SYSTEM`, `SOFTWARE`, `SECURITY`, `DEFAULT`, `BBI`) с несовпадающими счётчиками `seq1 != seq2` в заголовке `regf` и грязными `.LOG1`/`.LOG2` / `.TM.blf`. На `rodin` это лечилось синхронизацией `seq2 = seq1`, пересчётом XOR-чексуммы `regf`, проверкой дерева ключей, занулением `.LOG1`/`.LOG2` и удалением зависших файлов транзакций `.TM*` (либо восстановлением резервного `SYSTEM`).

---

## 9. Этап 7: Написание и отладка драйверов Windows 11 ARM64

На MediaTek для Windows on ARM нет готовых INF-драйверов на дисплей (KMDOD), тач, кнопки, батарею и сенсоры. Все они пишутся на **KMDF / WDDM KMDOD / VHF** и подписываются тестовым сертификатом (`build_all_drivers.ps1`), который импортируется в офлайн-реестр Windows (`ROOT` и `TrustedPublisher`).

Реальные технические нюансы из `Drivers\` в `ProjectSilicium`:

### 9.1. Драйвер дисплея — WDDM 1.2 KMDOD ([mt6899disp.c](file:///<USER_HOME>/Downloads/ProjectSilicium/Drivers/mt6899disp/mt6899disp.c))
Простой GOP-буфер в UEFI не даёт регулировки яркости, выбора герцовки и нормального поворота. Чтобы заработал свой KMDOD без Code 43 и чёрного экрана:
1. **`DXGK_DRIVERCAPS` (WDDM 1.2 vs WDK 26100):** `dxgkrnl.sys` на интерфейсе `DXGKDDI_INTERFACE_VERSION_WIN8` передаёт буфер **544 байта**, тогда как `sizeof(DXGK_DRIVERCAPS)` в новом WDK больше. Проверка `OutputDataSize >= sizeof(DXGK_DRIVERCAPS)` вызывала `STATUS_BUFFER_TOO_SMALL` и Code 43! Нужно проверять размер до `SupportSurpriseRemovalInHibernation` и обнулять ровно `OutputDataSize`.
2. **Не затирать `Mode->Id`:** `RtlZeroMemory(Mode, sizeof(*Mode))` в `FillSourceMode`/`FillTargetMode` стирает `Mode->Id`, назначенный ОС, и в WDK 26100 перетирает лишние байты за пределом WDDM 1.2 структуры -> ошибки VidPN `0xC01E0309`/`0xC01E030A`. Обнуляйте только `Mode->Format` / `Mode->VideoSignalInfo`.
3. **VSync и `GetScanLine`:** `dxgkrnl.sys` жёстко требует: **либо реализованы ОБА `DxgkDdiControlInterrupt` и `DxgkDdiGetScanLine`, либо ни один** (иначе `STATUS_REVISION_MISMATCH`). Плюс программный `EX_TIMER_HIGH_RESOLUTION` должен генерировать `DXGK_INTERRUPT_DISPLAYONLY_VSYNC` + `DxgkCbNotifyDpc`, иначе система зависнет в ожидании VBlank.
4. **Реальный EDID 1.4 и яркость:** отдавайте валидный 128-байтный EDID (тогда появляются свойства дисплея и переключение частот, например `120 Hz` / `60 Hz`) + интерфейс `GUID_DEVINTERFACE_BRIGHTNESS_2` для ползунка яркости.
5. **Все 4 ориентации (`0°`, `90°`, `180°`, `270°`):**
   - В `EnumVidPnCofuncModality` всегда добавляйте оба исходных режима (портретный и ландшафтный) и выставляйте все 4 бита `RotationSupport`, освобождая старые handle (`pfnRelease*ModeSet`) до `pfnAssign*ModeSet`.
   - В `PresentDisplayOnly` поворачивайте пиксели **только если `pPresent->Flags.Rotate != 0`**, иначе получите двойной поворот (когда DWM/WARP уже повернул кадр).
   - Для высокой скорости без 3D GPU используйте 64-битные записи в `Write-Combining` (WC) память Framebuffer и 8×8 L1-тайлы при повороте на 90°/270°.
6. **Ограничение:** Динамическая частота обновления (DRR) в Windows 11 требует полноценного WDDM 3.0+ драйвера и на WDDM 1.2 KMDOD недоступна (доступно только ручное переключение частот).

### 9.2. Тачскрин и датчики (KMDF + VHF — [mt6899touch.c](file:///<USER_HOME>/Downloads/ProjectSilicium/Drivers/mt6899touch/mt6899touch.c), [mt6899sens.c](file:///<USER_HOME>/Downloads/ProjectSilicium/Drivers/mt6899sens/mt6899sens.c))
- В `.inf` ставится `Class=HIDClass`, драйвер выступает как **Function Driver (FDO)** с `LowerFilters = vhf`.
- **Ошибка 1:** не вызывайте `WdfFdoInitSetFilter` у FDO-драйвера, иначе PnP/VHF не поднимет стек (`PrepareHardware` не вызовется).
- **Ошибка 2:** в KMDF периодический таймер (`WDF_TIMER_CONFIG_INIT_PERIODIC`) **несовместим с `WdfExecutionLevelPassive`** — `WdfTimerCreate` тихо вернёт ошибку, и `DeviceAdd` прервётся. Используйте стандартный таймер `DISPATCH_LEVEL` + `WDFSPINLOCK` (`VhfReadReportSubmit` работает на `DISPATCH_LEVEL`).
- **Для автоповорота (`SensorsHid.dll`):** Windows требует стандартный HID-дескриптор (`Usage Page 0x20`, `Accelerometer 3D 0x73`) с именованными логическими коллекциями (Array) для `ConnectionType = PC Integrated`, `ReportingState (0x0316)`, `PowerState`, `SensorState`, `ReportInterval` и `ChangeSensitivity (0x1452)`.

---

## 10. Специальный чек-лист адаптации под Redmi 9A (`dandelion` / MT6762G Helio G25)

Если переносить весь этот опыт на **Redmi 9A (`dandelion`)**, важно учесть архитектурные отличия MT6762G от MT6899 (`rodin`), чтобы не потратить дни на чужие грабли:

| Параметр | POCO X7 Pro (`rodin`, MT6899) | Redmi 9A (`dandelion`, MT6762G) — что проверить и учесть |
|---|---|---|
| **Слоты / Восстановление** | A/B (`boot_a`/`boot_b`) | **Обычно A-only (`boot`)!** Страховкой служит **MediaTek BROM + `mtkclient`**, обязательно слейте полный дамп (`preloader`, `lk`, `boot`, `dtbo`, `nvram`/`protect*`) до начала работ. |
| **Процессор** | 8× Cortex-A725 (ARMv9) | **8× Cortex-A53 (ARMv8.0).** Убедиться по стоковому `boot.img`/LK, что на Redmi 9A используется 64-битный режим загрузки AArch64 (`lk` грузит 64-битное ядро; некоторые бюджетные прошивки Xiaomi на MT6762 в прошлом шли в 32-bit userspace при 64-bit kernel — это ок, если LK грузит ARM64 kernel). |
| **Память (RAM)** | 12 ГБ LPDDR5X | **2 ГБ или 3 ГБ LPDDR4X.** Очень внимательно сверьте `MemoryMap` в `PEI` с `/proc/iomem`: при 2–3 ГБ RAM каждая неправильно размеченная область (особенно около ATF/TEE/Modem/Framebuffer) приведёт к вылету Windows. Для Windows 11 лучше собирать максимально облегчённый образ. |
| **Накопитель** | UFS 4.0 (`0x112B0000`) | **eMMC (контроллер MediaTek `MSDC0`, обычно `0x11230000`)!** Драйвер UFS здесь вообще не нужен — нужен EDK2 `SdMmcPciHcDxe` / MediaTek `MsdcDxe` (или платформенный драйвер под `MSDC`), с теми же правилами DMA-кэша на ARM64 (`UC` / `WriteBackInvalidate`) и барьерами `DSB`/`DMB`. |
| **Прерывания (GIC)** | GICv3 (`GICD` + `GICR`) | На MT6762 обычно используется **GICv3** или **GICv2** (`arm,gic-400`) — **обязательно проверить в `dtb`!** (Большинство старых MT676x используют GICv3 либо GICv2; ошибка версии GIC в `.dsc` и `MADT` вешает систему на первом же прерывании таймера). |
| **Дисплей** | AMOLED `1220×2712`, pitch `1248` | **IPS LCD `720×1600` (HD+)** (`6.53"`). Обязательно дизассемблировать `lk.img` для поиска точного `fb_base` и **выравнивания строки (`pitch`/`stride`)**: для ширины `720 px` (`720 × 4 = 2880` байт) с выравниванием по 32 px `ALIGN32(720) = 736 px` (`2944` байта) или по 128 байт `ALIGN128(2880) = 2944` (`736 px`)! Не забудьте фикс `Alpha = 0xFF` в `SimpleFbDxe`. |
| **Формат `boot.img`** | Boot Header v4 + LZ4 Legacy | Проверить `unpack_bootimg` на стоковом `boot.img` Redmi 9A: скорее всего **Boot Header v0 / v2** и сжатие **gzip** (или `lz4`), плюс свой `kernel_offset` и `tags_offset`. Не копировать blindly заголовок v4 от `rodin`! |
| **Отладка на старте** | Без UART (маркеры FB) | На плате Redmi 9A под экраном/рядом с тестпоинтами часто легче найти **UART TX/RX** — если удастся припаяться к UART (1.8V / 3.3V уровень проверить!), bring-up UEFI ускоряется в 5–10 раз. Если без UART — сразу делать цветные полосы прогресса в `BootShim` / `SimpleFb` на известном `fb_base` из LK. |

### Пошаговый порядок работ для друга на Redmi 9A
1. **Снять бэкап через `mtkclient`** (BROM) и вытащить `boot.img` + `lk.img` + `dtb` + `/proc/iomem`.
2. **Составить `hardware_map.md`:** адрес и размер RAM, запретные зоны ATF/TEE/Modem, версия и адреса GIC, Timer IRQ, Watchdog (`toprgu`), UART, `fb_base` + реальный `pitch` из `lk.img`, база `MSDC0` (eMMC), кнопки `keypad`.
3. **Запустить только `BootShim`:** убедиться, что отключился Watchdog и на экране закрасилась цветная полоса в нужном `fb_base`.
4. **Поднять `UEFI` до `UEFI Shell`:** настроить `dandelion.dsc`/`.fdf`, `SimpleFbDxe` (`pitch` + `Alpha = 0xFF`), GIC и Timer. Добейтесь появления текста `Shell>` на экране.
5. **Поднять `eMMC` (`MSDC`) и `FAT32`:** портировать/подключить драйвер `MSDC`, проверить `EFI_MEMORY_UC`/cache flush для DMA, поставить `EnglishDxe.inf` до `Fat.inf`, увидеть `FS0:` в команде `map`.
6. **Собрать минимальные ACPI-таблицы (`FADT`, `MADT`, `GTDT`, `DSDT` с `_CCA = 0`)** и проверить запуск Linux/Windows до появления `winload` / BSOD (это уже означает, что ACPI и память в основном рабочие).
7. **Разметить eMMC (`ESP` FAT32 + `Windows` NTFS), залить Windows 11 ARM64**, включить `testsigning` в `BCD` и дальше по одному поднимать драйверы (`disp`, `msdc`/ACPI, `touch`, `btns`, `batt`, `sens`).
