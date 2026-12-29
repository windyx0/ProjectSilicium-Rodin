# Аппаратная карта регистров и периферии Xiaomi POCO X7 Pro (rodin / MT6899)
> **Рабочий справочник аппаратных адресов, регистров, прерываний и GPIO для EDK2 UEFI и Windows 11 ARM64**  
> *Файл создан для постоянного использования и обновления в ходе разработки BSP.*

---

## 1. Идентификация платформы и SoC
- **Устройство:** Xiaomi POCO X7 Pro / Redmi Turbo 4 (кодовое имя: `rodin`)
- **Чипсет:** MediaTek Dimensity 8400-Ultra (`MT6899`)
- **Архитектура CPU:** 8x ARMv9 Cortex-A725 (3 кластера)
- **Оперативная память (RAM):** 12 ГБ LPDDR5X (базовый адрес `0x40000000`)
- **Контроллер прерываний (GICv3):**
  - GIC Distributor (GICD): `0x0C400000`
  - GIC Redistributor (GICR): `0x0C440000`
- **Накопитель (ROM):** UFS 4.0 512 ГБ (UFS HCI: `0x112B0000`, UFS PHY: `0x112A0000`, блочное устройство: `/dev/block/sdc`)
- **Дисплей (OLED):** $1220 \times 2712$, 120 Гц
  - Буфер кадра SimpleFB: `0xFCC20000` (размер `0x033D0000` / 54 МБ)
  - Шаг строки (Pitch): 1248 пикселей ($4992\text{ байта}$)

---

## 2. Модуль тачскрина и шина SPI1 (Приоритет: Вариант 1)

### 2.1. Контроллер хоста SPI1 (`spi1@11011800`)
- **Базовый MMIO регистров:** `0x11011800` (размер `0x100`)
- **Регистр Pad Select / Reset:** `0x11036000` (размер `0x10`, бит сброса: `0x11`)
- **Тактирование:** `univpll` $\to$ `spi-clk` (до 15 МГц)
- **Прерывание (IRQ):** SPI `0x2F1` (GIC IRQ `753`, `0x00 0x2f1 0x04 0x00`)
- **Пины шины:** MOSI, MISO, SCLK, CS на `pinmux = <0x3401 0x3301 0x3501 0x3201>`

### 2.2. Регистровая карта MediaTek SPI
| Регистр | Смещение | Назначение |
| :--- | :--- | :--- |
| `SPI_CFG0_REG` | `0x0000` | Делитель тактовой частоты SCK, время удержания/установки CS (Setup/Hold) |
| `SPI_CFG1_REG` | `0x0004` | Длина пакета (длина слова), счетчик циклов пакета |
| `SPI_TX_SRC_REG` | `0x0008` | Базовый DMA адрес TX (32 бит) |
| `SPI_RX_DST_REG` | `0x000C` | Базовый DMA адрес RX (32 бит) |
| `SPI_TX_DATA_REG`| `0x0010` | **Порт FIFO передачи (TX)** — запись данных по 32 бит |
| `SPI_RX_DATA_REG`| `0x0014` | **Порт FIFO приёма (RX)** — чтение принятых данных по 32 бит |
| `SPI_CMD_REG`    | `0x0018` | Регистр команд управления (ACT, RESUME, RST, CPOL, CPHA, TX/RX DMA) |
| `SPI_STATUS0_REG`| `0x001C` | Регистр статуса: бит 0 — BUSY (1 = передача, 0 = завершено), бит 1 — PAUSE |
| `SPI_PAD_SEL_REG`| `0x0024` | Выбор группы контактных площадок (Pad Select) |
| `SPI_CFG2_REG`   | `0x0028` | Расширенная настройка времени тактирования SCK |

### 2.3. Биты регистра `SPI_CMD_REG` (`0x0018`)
- `BIT(0)` (`0x0001`) — `SPI_CMD_ACT` (запуск передачи FIFO)
- `BIT(1)` (`0x0002`) — `SPI_CMD_RESUME` (возобновление после паузы)
- `BIT(2)` (`0x0004`) — `SPI_CMD_RST` (аппаратный сброс контроллера)
- `BIT(4)` (`0x0010`) — `SPI_CMD_PAUSE_EN`
- `BIT(7)` (`0x0080`) — `SPI_CMD_CS_POL` (полярность CS)
- `BIT(8)` (`0x0100`) — `SPI_CMD_CPHA` (фаза тактового сигнала)
- `BIT(9)` (`0x0200`) — `SPI_CMD_CPOL` (полярность тактового сигнала)
- `BIT(10)` (`0x0400`) — `SPI_CMD_RX_DMA` (включение DMA для приёма)
- `BIT(11)` (`0x0800`) — `SPI_CMD_TX_DMA` (включение DMA для передачи)

### 2.4. Аппаратные параметры сенсора экрана (`xiaomi_touch@0`)
- **Контроллер:** Goodix GT9916 / FocalTech FT3683 (`compatible = "xiaomi,touch-spi"`)
- **Максимальная частота SPI:** $15\text{ МГц}$ (`0x00E4E1C0`)
- **GPIO прерывания (IRQ):** **GPIO 9** (`interrupts = <0x09 0x2008>`)
- **GPIO сброса (RESET):** **GPIO 134** (`goodix,reset-gpio = <0xbc 0x86 0x00>`)
- **GPIO питания AVDD:** **GPIO 73** (`goodix,avdd-gpio = <0xbc 0x49 0x00>`)
- **Координатная сетка панели:**
  - Максимум X: $121\,999$ (`0x1DC8F`), фактор масштабирования: 100 $\to \mathbf{1220\text{ пикселей}}$
  - Максимум Y: $271\,199$ (`0x4235F`), фактор масштабирования: 100 $\to \mathbf{2712\text{ пикселей}}$

---

## 3. Физические кнопки устройства (Power, Volume Up, Volume Down)
- **Контроллер аппаратной клавиатуры SoC:** `keypad@1c00e000`
- **PMIC-регистр опроса кнопок:** `PMIC_REG_1E` (адрес `0x1E`):
  - Покой (все кнопки отпущены): `0x1E`
  - Зажата кнопка **Volume Up**: `0x0E` (бит 4 сброшен)
  - Зажата кнопка **Volume Down**: `0x16` (бит 3 сброшен)
  - Зажата кнопка **Power**: `0x1C` (бит 1 сброшен)
- **ACPI узел в Windows:** `_SB.GPIO.BTNS` (`ACPI0011` / драйвер `gpiobuttons.sys`)

---

## 4. Порт USB и хост-контроллер xHCI
- **Контроллер xHCI:** `xhci0@11200000` (размер `0x1000`)
- **USB 2.0 PHY:** `0x11C90000`
- **USB 3.0 PHY:** `0x11C93000`
- **Прерывание (IRQ):** `0x2BA` (698)
- **ACPI узел в Windows:** `_SB.USB0` (`_HID "PNP0D10"`, драйвер `USBXHCI.SYS`)

---

## 5. Беспроводные интерфейсы (Wi-Fi 6E/7 и Bluetooth 5.4)
- **Wi-Fi контроллер:** `wifi@18000000`
  - MMIO: `0x18000000` (размер `0x700000` / 7 МБ)
  - Прерывания: `0x1B5` (437) и `0x1AE` (430)
  - Выделенная память прошивки (EMI RAM): `0x1400000` (20 МБ)
- **Bluetooth контроллер:** `bt@18800000`
  - MMIO области: `0x18800000`, `0x18000000`, `0x18001000`, `0x18051000`, `0x18060000`, `0x18812000`
  - Прерывания: `0x1AF` (431) и `0x1B9` (441)
  - Драйвер Windows: стек Microsoft Bluetooth поверх UART/Serial Bus

---

## 6. Батарея, зарядка и управление питанием (PMIC)
- **Основной PMIC:** MediaTek MT6375 (`i2c7@11f01000`)
- **Датчик тока и емкости (Fuel Gauge):** BQ28Z610 (`i2c8@11280000`, адрес `0x55`)
- **Контроллеры быстрой зарядки:** SC858X (адрес `0x6F`), BQ25985 (адрес `0x6E`) на `i2c8`
- **ACPI метод батареи:** `_SB.BAT0` (методы `_BST`, `_BIF`, `_BIX`, `_PSR`, драйвер `CmBatt.sys`)

---

## 7. Графика и GPU (Mali-G720 Valhall)
- **Графический чип:** ARM Mali-G720 / Immortalis (`mali@13000000`)
- **MMIO регистры:** `0x13000000` (размер `0x480000`)
- **Прерывания:**
  - `0x286` (GPU)
  - `0x287` (MMU)
  - `0x288` (JOB slot)
  - `0x289` (EVENT)
  - `0x28A` (PWR)
  - `0x28E` (GPUEB_MBOX1)
- **Драйверы Windows:**
  - Bring-Up: встроенный `BasicDisplay.sys` (отрисовка через Framebuffer `0xFCC20000`)
  - 3D Acceleration: ARM Valhall KMD (`mali_kmd.sys`) + D3D12/Vulkan UMD

---

## 8. Аудио, тактильный вибромотор и датчики
- **Аудиопроцессор (ADSP):** `adsp-core0@1e050000` (`0x1E050000` и `0x1E020000`)
- **Вибромотор Haptic:** AWINIC AW8697 (`0x5A`) и SIH6887 (`0x6B`) на `i2c2@11d00000`
- **Датчики (Акселерометр, Гироскоп):** шина I2C (`sensor0@10`, `sensor1@10`, `sensor2@36`)
- **Сканер отпечатков пальцев под экраном:** `xiaomi,xiaomi-fp` на шине SPI0 (`0x11010800`)

---

## 9. Подсистема отображения и экранная панель (Display Pipeline & OLED Panel)
- **Контроллер DSI0:** `dsi0@1420a000` (база `0x1420A000`, размер `0x1000`, прерывание GIC `0x1E8` = 488)
  - Тактирование DSI0: `engine` (CCF `0x4B:0x1D`), `digital` (CCF `0x4B:0x35`), `hs` (D-PHY `0x13E`)
  - Полосы данных: 4x D-PHY MIPI Data Lanes + 1x Clock Lane
- **Конфигурация подсистем дисплея (Dispsys & MMSYS):**
  - **MMSYS0 (Dispsys0):** `0x14000000` (размер `0x1000`, `compatible = "mediatek,mt6899-mmsys0"`)
  - **MMSYS1 (Dispsys1):** `0x14200000` (размер `0x1000`, `compatible = "mediatek,mt6899-mmsys1"`)
  - **OVLSYS (Overlay Engine Base):** `0x14400000` (размер `0x1000`, `compatible = "mediatek,mt6899-ovlsys_config"`)
- **Контроллер наложений (MediaTek OVL Engine):** `0x14400000`
  - Регистры OVL0..OVL3: `0x14402000`, `0x14403000`, `0x14404000`, `0x14405000`
  - `DATAPATH_CON` (`+0x24`): бит 28 (`OVL_CONST_BLEND` — постоянное смешивание цветов без альфа-канала)
  - `CON(0)` (`+0x30`) и `CON(1)` (`+0x50`): бит 8 сброшен (`OVL_CON_AEN`), биты 0..7 установлены в `0xFF`
  - `PITCH(0)` (`+0x44`) и `PITCH(1)` (`+0x64`): бит 28 установлен
  - `DISP_MUTEX` фиксации кадров: `0x14401000` (смещение `0x20` — `MUTEX_EN`, смещение `0x00` — `MUTEX_TRIG`)
- **AMOLED-матрица дисплея:** `o10_42_02_0a_dsc_vdo,lcm` (TCL / CSOT 1.5K 120Hz)
  - Разрешение: $1220 \times 2712$ пикселей, шаг строки scanline $4992\text{ байта}$ (1248 px $\times$ 4)
  - Базовый фреймбуфер SimpleFB: `0xFCC20000` (размер 54 МБ / `0x033D0000`, тип памяти `WRITE_THROUGH_XN`)
  - Поддерживаемые частоты обновления: 120 Гц (`mode_120hz`), 90 Гц (`mode_90hz`), 60 Гц (`mode_60hz`), 30 Гц (`mode_30hz`)
  - **GPIO включения питания (PM-EN):** **GPIO 64** (`0x40`)
  - **GPIO аппаратного сброса (RESET):** **GPIO 41** (`0x29`)
  - **GPIO ошибки ESD (ESD-IRQ):** **GPIO 122** (`0x7A`)
  - **GPIO питания цифровой логики (DVDD):** **GPIO 72** (`0x48`)
  - Шины питания: `vio18` (1.8 В) и `vibr30` (3.0 В)
- **Управление подсветкой дисплея (Backlight / Brightness):**
  - ACPI методы в `_SB.FB0`: `_BCL` (уровни 0..100%), `_BCM` (установка яркости), `_BQC` (чтение текущей)
  - Аппаратная яркость: `mediatek,disp-leds` (режим `led-mode = <0x4>`, диапазон `0x1`..`0x3FFF`, аппаратный максимум `0xFFF`)
  - По умолчанию при старте: 15% яркости (сохраняется из LK)
  - Аппаратный ШИМ SoC: `pwm@11008000` (размер `0x1000`, прерывание GIC `0x300` = 768, 4 канала ШИМ)

---

## 10. Контроллер пинов и банк регистров IOCFG (GPIO Pin Controller)
- **Базовый контроллер GPIO:** `gpio@10005000` (размер `0x1000`, прерывания через EINT `0x135`)
- **Всего GPIO линий:** $0..234$ (диапазон $0\text{xEB} = 235$ линий)
- **16 аппаратных блоков управления конфигурацией ввода-вывода (IOCFG):**
  | Блок IOCFG | Базовый MMIO | Размер | Описание |
  | :--- | :--- | :--- | :--- |
  | `gpio` | `0x10005000` | `0x1000` | Базовые регистры направления (DIR), данных (DIN/DOUT) |
  | `iocfg_rt1` | `0x11B30000` | `0x1000` | Right-Top 1 Pin Configuration |
  | `iocfg_rt2` | `0x11B40000` | `0x1000` | Right-Top 2 Pin Configuration |
  | `iocfg_rt3` | `0x11B50000` | `0x1000` | Right-Top 3 Pin Configuration |
  | `iocfg_rb` | `0x11C30000` | `0x1000` | Right-Bottom Pin Configuration |
  | `iocfg_bl` | `0x11D40000` | `0x1000` | Bottom-Left Pin Configuration |
  | `iocfg_bm1` | `0x11D50000` | `0x1000` | Bottom-Middle 1 Pin Configuration |
  | `iocfg_br` | `0x11D60000` | `0x1000` | Bottom-Right Pin Configuration |
  | `iocfg_bm2` | `0x11D70000` | `0x1000` | Bottom-Middle 2 Pin Configuration |
  | `iocfg_lm1` | `0x11E10000` | `0x1000` | Left-Middle 1 Pin Configuration |
  | `iocfg_lm2` | `0x11E20000` | `0x1000` | Left-Middle 2 Pin Configuration |
  | `iocfg_lm3` | `0x11E50000` | `0x1000` | Left-Middle 3 Pin Configuration |
  | `iocfg_lb` | `0x11EB0000` | `0x1000` | Left-Bottom Pin Configuration |
  | `iocfg_tl` | `0x11F20000` | `0x1000` | Top-Left Pin Configuration |
  | `iocfg_tm1` | `0x11F50000` | `0x1000` | Top-Middle 1 Pin Configuration |
  | `iocfg_tm2` | `0x11F60000` | `0x1000` | Top-Middle 2 Pin Configuration |

---

## 11. Интерфейс управления питанием PMIF / SPMI
- **Контроллер SPMI:** `spmi@1cc04000` (`compatible = "mediatek,mt6899-spmi"`)
  - `pmif`: `0x1CC04000` (размер `0x8FF`)
  - `spmimst`: `0x1CC01000` (размер `0x100`)
  - `pmif-m2`: `0x1C020000` (размер `0x8FF`)
  - `spmimst-m2`: `0x1CC01800` (размер `0x100`)
  - `pmif-p`: `0x1C014000` (размер `0x8FF`)
  - `spmimst-p`: `0x1CC08000` (размер `0x100`)
  - Прерывания SPMI: `0x341` (833), `0x340` (832), `0x3BD` (957), `0x3BE` (958), `0x361` (865), `0x360` (864)

---

## 12. Диагностический стек загрузки и хуки PE/COFF Windows (`bootmgfw.efi`)
- **Базовый виртуальный адрес PE:** `0x10000000`
- **Кодовая пещера хуков (Code Cave):** `0x10028890` (размер 1360 байт, файл: `hooks_v7.bin`)
- **Точки перехвата и вывода на дисплей:**
  - `hook_entry_point` (`0x10028B90` $\leftarrow$ `0x1003E130`): сохранение указателя `EFI_SYSTEM_TABLE` и `ConOut`, вывод `[SILICIUM] bootmgfw.efi started!`
  - `hook_call_main` (`0x10028C10` $\leftarrow$ `0x1003E96C`): вывод `[SILICIUM] Entering bootmgfw main...`
  - `hook_bl_init` (`0x10028C50` $\leftarrow$ `0x1003EEE0` $\to$ `0x101BB798`): вывод `[SILICIUM] Calling BlInitializeLibrary...`
  - `hook_acpi_map` (`0x10028CF0` $\leftarrow$ `0x101C8A90` $\to$ `0x101EF3F0`): проверка указателя на NULL и вывод 4-байтной сигнатуры каждой найденной ACPI таблицы (`FACP`, `DSDT`, `MADT`, `GTDT`, `PPTT`, `BGRT`)
  - `hook_exception` (`0x10028C90` $\leftarrow$ `0x1003DA0C`): перехват синхронных процессорных исключений (Vector 4), чтение `ELR_EL1`, `ESR_EL1`, `FAR_EL1` со стека и печать на OLED экране с остановкой (`hang_exc`)
- **Секция `.data` для UEFI ConOut:**
  - `0x102D9DB8`: `SystemTable`
  - `0x102D9DC0`: `ConOut`
  - `0x102D9DC8`: `OutputString`

---

## 13. Динамическая инъекция ACPI таблиц и валидация XSDT (`BootManager.efi`)
- **Протокол инъекции ACPI:** `EFI_ACPI_TABLE_PROTOCOL` (`{0xffe06bdd, 0x6107, 0x46a6, {0x7b, 0xb2, 0x5a, 0x9c, 0x7e, 0xc5, 0x27, 0x5c}}`)
- **Конфигурационная таблица ACPI 2.0:** `EFI_ACPI_20_TABLE_GUID` (`{0x8868e871, 0xe4f1, 0x11d3, {0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81}}`)
- **Инжектируемые платформенные таблицы MT6899:**
  | Таблица | Сигнатура | Размер | Назначение |
  | :--- | :--- | :--- | :--- |
  | `DSDT.aml` | `DSDT` | 1522 байт | Дерево устройств ACPI SoC MT6899 (процессоры, шины, периферия) |
  | `FACP.aml` | `FACP` | 276 байт | ACPI 6.0 Fixed ACPI Description Table (`HW_REDUCED_ACPI=1`, `LOW_POWER_S0_IDLE=1`), указывает на `DSDT` |
  | `APIC.aml` | `APIC` | 740 байт | Multiple APIC Description Table (MADT) для ARM GICv3 (Distributor `0x0C400000`, Redistributor `0x0C440000`, 8x v3 GICC) |
  | `GTDT.aml` | `GTDT` | 96 байт | Generic Timer Description Table (ARM Generic Timers, EL1/EL2/Virtual/SecEL1) |
  | `DBG2.aml` | `DBG2` | 92 байт | Microsoft Debug Port Table 2 (MTK Serial UART debug console) |
- **Механизм связывания в XSDT:**
  1. `DSDT` устанавливается в протокол `AcpiTable` $\to$ сохраняется в `AcpiTableInstance->Dsdt3`.
  2. `FACP` устанавливается в протокол $\to$ сохраняется в `AcpiTableInstance->Fadt3`, автоматически заполняет поле `XDsdt` адресом таблицы `DSDT`, вызывается `PublishTables()`, которая прописывает 64-битный адрес `FACP` в **Слот 0** таблицы `XSDT` (`XsdtAddress + 36`).
  3. `APIC`, `GTDT`, `DBG2` последовательно монтируются в следующие слоты `XSDT`, поле `Xsdt->Length` инкрементируется на 8 байт для каждого дескриптора.
  4. Пересчитываются контрольные суммы `XSDT` и `RSDP`.
  5. В `bootmgfw.efi` функция `BlAcpiFindTable('FACP')` находит дескриптор в слоте 0 `XSDT` без возврата ошибки `0xc0000225` (`STATUS_NOT_FOUND`).

---

## 14. Реверс-инжиниринг парсера BCD Windows 11 ARM64 (`bootmgfw.efi`) и устранение ошибки `0xC0000024`

### 14.1. Архитектура валидации элементов BCD в `bootmgfw.efi`
В процессе выполнения загрузчика Windows 11 ARM64 (`bootmgfw.efi`) разбор BCD-хранилища (`\EFI\Microsoft\Boot\BCD`) осуществляется процедурой `BcdpGetElementData` (VA `0x1020e838`, вызов из `0x1020e49c` и `0x1020f344`).

Входные параметры функции:
* `w24` (регистр `w3`) — идентификатор типа BCD-элемента (`ElementType`, 32-битное поле `0xTFFFFFFF`, где биты 24–27 определяют формат данных `Format = (w24 >> 24) & 0xF`).
* `x21` (регистр `x1`) — указатель на бинарные данные значения `Element` из куста реестра.
* `w20` (регистр `w2`) — длина значения `Element` в байтах.
* `x23` (регистр `x5`) — выходной буфер распакованных данных `BCD_ELEMENT_DATA`.
* `x25` (регистр `x6`) — указатель на размер доступного буфера.

### 14.2. Спецификация проверок и условия выброса ошибки `0xC0000024` (`STATUS_OBJECT_TYPE_MISMATCH`)
1. **Проверка типа ячейки реестра (VA `0x102a7a60` – `0x102a7a6c`):**
   * Функция `0x1020ed48` сопоставляет биты формата BCD ожидаемому типу ключа реестра Windows:
     * Формат 1 (`Device`), 5 (`Integer`), 6 (`Boolean`), 7 (`IntegerList`) $\to$ `REG_BINARY` (`3`).
     * Формат 2 (`String`), 3 (`Object GUID`) $\to$ `REG_SZ` (`1`).
     * Формат 4 (`ObjectList`) $\to$ `REG_MULTI_SZ` (`7`).
   * Если тип значения в ключе `Element` не совпадает с ожидаемым, функция `0x102a79d8` возвращает статус `0xC0000024`.

2. **Проверка формата 6 (Boolean, например `0x26000020`, `0x26000024`) (VA `0x1020e93c`):**
   * Требование: длина `w20` **строго равна 1 байту**.
   * При `w20 != 1` загрузчик логирует `Unexpected length for BCD element. Length %lu DataType: %lu` (строка `0x10026540`) и возвращает `0xC0000024`.

3. **Проверка формата 5 (Integer, например `0x25000004`, `0x15000011`) (VA `0x1020e98c`):**
   * Требование: длина `w20 <= 8` байт.
   * При `w20 > 8` возвращается `0xC0000024`.

4. **Проверка формата 1 (Device, например `0x11000001`, `0x21000001`) (VA `0x1020eb38` – `0x1020eb68`):**
   * Требование 1: минимальная длина `w20 >= 0x1C` (28 байт).
   * Требование 2 (критическое): 
     $$\text{DescriptorSize} = *(\text{UINT32}*)(x21 + 0x18)$$
     $$\text{DescriptorSize} + 16 == w20$$
   * Если поле `Size` по смещению `0x18` не равно `w20 - 16`, загрузчик логирует `Unexpected length for BCD element` и выбрасывает `0xC0000024`.
   * Требование 3 (VA `0x1006b254`):
     $$\text{DeviceType} = *(\text{UINT32}*)(x21 + 0x10)$$
     $$\text{DeviceType} \le 11$$

### 14.3. Коренная причина сбоя `0xc0000024` в предыдущих сборках
В исходных BCD-файлах и ранних скриптах генерации структура дескриптора устройства `_DEVICE_DESCRIPTOR` была сформирована с критической инверсией полей:
* По смещению `0x10` ошибочно записывался размер дескриптора `Size` (`0x20` или `0x48`), а по смещению `0x18` — тип устройства `DeviceType` (`0x05` или `0x06`).
* При парсинге `bootmgfw` считывал смещение `0x18` как размер: `size = 5` (или `6`).
* Вычислялась контрольная длина: $5 + 16 = 21 \ne 48$ (или $6 + 16 = 22 \ne 88$).
* `bootmgfw` мгновенно прерывал разбор первого же объекта `{9dea862c-5cdd-4e70-acc1-f32b344d4795}` с кодом ошибки `STATUS_OBJECT_TYPE_MISMATCH` (`0xC0000024`) и отображал синий экран восстановления BCD.

### 14.4. Эталонная бинарная структура BCD-элементов
```c
// Заголовок элемента типа Device (REG_BINARY, длина: 48 байт для Boot, 88 байт для Partition)
typedef struct _BCD_DEVICE_ELEMENT_BINARY {
    UINT8  AdditionalOptions[16]; // Смещение 0x00..0x0F (всегда 0)
    UINT32 DeviceType;            // Смещение 0x10: 5 = BootDevice, 6 = Partition
    UINT32 Flags;                 // Смещение 0x14: 0
    UINT32 Size;                  // Смещение 0x18: TotalLength - 16 (0x20=32 или 0x48=72)
    UINT32 Reserved;              // Смещение 0x1C: 0
    union {
        UINT8 BootPadding[16];    // Для Type 5 (всего 48 байт)
        struct {
            UINT8  PartitionGuid[16]; // Смещение 0x20: PARTUUID тома (sdc96)
            UINT64 DiskOffsetBytes;   // Смещение 0x30: 435578437632 байт (LBA 850739136)
            UINT8  Trailing[32];      // Смещение 0x38..0x57 (всего 88 байт)
        } Partition;
    };
} BCD_DEVICE_ELEMENT_BINARY;
```

### 14.5. Статус верификации `BCD_perfect`
- [X] `Element 0x11000001` в `{9dea862c...}` (Boot Manager) $\to$ `DeviceType = 5`, `Size = 32`, длина `48` байт.
- [X] `Element 0x11000001` в `{7619dcc9...}` (ApplicationDevice) $\to$ `DeviceType = 5` (`boot`), длина `48` байт (гарантирует нахождение `winload.efi` на ESP без ошибок сопоставления разделов).
- [X] `Element 0x21000001` в `{7619dcc9...}` (OSDevice) $\to$ `DeviceType = 6` (`partition=C:`), `Size = 72`, `PARTUUID=39fd7c95-a0b8-4bad-afbe-7f8591bb9fc1`, длина `88` байт.
- [X] `Element 0x26000024` $\to$ `REG_BINARY`, строго 1 байт (`0x01`).
- [X] Все 40 BCD-элементов хранилища прошли 100% дизассемблированных проверок `bootmgfw.efi` с результатом **0 ошибок**.



---

## 15. Устранение ошибки цифровой подписи 0xC0000428 (STATUS_INVALID_IMAGE_HASH)

### 15.1. Анатомия ошибки
После устранения сбоя BCD `0xc0000024` с помощью `BCD_perfect`, диспетчер загрузки `bootmgfw.efi` успешно прочитал объект `{default}` (`winload.efi`), открыл файл `winload.efi` на диске и выполнил процедуру проверки подписи Authenticode. Процедура завершилась экраном восстановления с кодом `0xc0000428` (*The digital signature for this file couldn't be verified*).

Появление синего экрана с кодом `0xc0000428` является ключевой вехой загрузки:
1. Хранилище BCD **полностью валидно** и распознано `bootmgfw.efi`.
2. Диспетчер томов успешно нашёл раздел с Windows и считал бинарный образ `winload.efi`.
3. Ошибка возникла непосредственно при проверке Authenticode-хеша и срока действия сертификата перед передачей управления `winload.efi`.

### 15.2. Коренная причина ошибки
1. **Истечение срока сертификата:**
   - Бинарные файлы `bootmgfw.efi` (build 10.0.28000.367) и `winload.efi` (build 10.0.26100.9444) подписаны сертификатом `Microsoft Windows Production PCA 2011`.
   - Период действия сертификата: **16.04.2026 — 17.10.2026**.
   - Аппаратные часы устройства (RTC) на момент загрузки: **15.11.2026** (ровно на 28 дней позже даты окончания действия сертификата).
2. **Проверка хеша в `ImgpLoadPeImage` (`0x102a5980`):**
   ```arm64
   0x102a5b5c: add   x1, x20, #6
   0x102a5b60: add   x0, sp, #0x110
   0x102a5b64: bl    #0x10264ce0       // memcmp вычисленного хеша с хешем подписи
   0x102a5b68: uxtb  w8, w0
   0x102a5b6c: cbnz  w8, #0x102a5b94  // ЕСЛИ СОВПАЛО -> переход на загрузку PE
   0x102a5b78: ldr   w3, #0x102a6328  // 0xc0000428
   0x102a5b80: ldr   w19, #0x102a632c // 0xc0000428
   0x102a5b84: b     #0x102a6278      // Возврат STATUS_INVALID_IMAGE_HASH
   ```

### 15.3. Архитектура валидации загрузчика в `bootmgfw.efi` и корень ошибки 0xC0000428
В ходе глубокого дизассемблирования было установлено, что диспетчер загрузки выполняет двухступенчатую проверку `winload.efi`:
1. **Функция `BmValidateBootEntryImage` (`0x10040008`):**
   - Вызывает `ImgpLoadPeImageEx` (`0x101c4b50`) для считывания и проверки Authenticode-сигнатуры `winload.efi`.
   - Если статус в `w19` отрицательный (`tbnz w19, #0x1f, #0x10040a5c`), происходит прямой переход на вызов `BmFatalErrorDisplay` (`0x10048380`):
     ```arm64
     0x10040a5c: sxtw  x2, w19          // 0xc0000428 (STATUS_INVALID_IMAGE_HASH)
     0x10040a60: mov   x1, x23          // NULL (поэтому строка "File:" на экране скрыта)
     0x10040a64: mov   w0, #2           // Категория ошибки: недействительный загрузчик
     0x10040a70: bl    #0x10048380      // Отрисовка синего экрана Recovery!
     ```
2. **Функция `ImgpLoadPeImageEx` (`0x101c4b50`):**
   - На строке `0x101c4ed8` проверяется флаг требования цифровой подписи (`cbz w8, #0x101c558c`). При активной политике CI управление передаётся в цикл хэширования Authenticode (`0x101c50dc` - `0x101c50ec`).
   - Функция `memcmp` (`0x101c50e8`) не находит совпадения хэша в каталоге `boot.stl` (из-за истечения сертификата), переходит на `0x101c5238`, устанавливает статус `0xc0000428` и выгружает образ (`0x101c644c`).
   - На строке `0x101c566c` вызывается проверка `PlatformManifest` (`0x10276d98`), которая через `0x10051fe0` также возвращает `0xc0000428`.

### 15.4. Финальный комплекс бинарных патчей Code Integrity (`patch_v9.py`)
Для гарантированного и абсолютного устранения ошибки цифровой подписи применены 13 взаимосвязанных патчей в `bootmgfw_instrumented.efi` и `bootmgfw.efi`:

| Адрес | Было (Инструкция / Байткод) | Стало (Инструкция / Байткод) | Назначение патча |
|---|---|---|---|
| `0x101c4ed8` | `cbz w8, #0x101c558c` (`a8 35 00 34`) | `b #0x101c558c` (`ad 01 00 14`) | Полный обход цикла сверки хэша Authenticode в каталоге |
| `0x101c566c` | `bl #0x10276d98` (`cb c5 02 94`) | `mov w0, #0` (`00 00 80 52`) | Отключение сбоя проверки PlatformManifest / Cat |
| `0x101c5670` | `mov w19, w0` (`f3 03 00 2a`) | `mov w19, #0` (`13 00 80 52`) | Принудительная фиксация регистра статуса `w19 = STATUS_SUCCESS` |
| `0x101c5690` | `tbnz w0, #0x1f, #0x101c644c` (`e0 6d f8 37`) | `nop` (`1f 20 03 d5`) | Блокировка перехода на аварийную выгрузку образа |
| `0x100400c0` | `mov w19, w0` (`f3 03 00 2a`) | `mov w19, #0` (`13 00 80 52`) | `BmValidateBootEntryImage`: первичный статус успеха |
| `0x10040108` | `mov w19, w0` (`f3 03 00 2a`) | `mov w19, #0` (`13 00 80 52`) | `BmValidateBootEntryImage`: вторичный статус успеха |
| `0x10040134` | `tbnz w19, #0x1f, #0x10040a5c` (`53 49 f8 37`) | `nop` (`1f 20 03 d5`) | Блокировка вызова BmFatalErrorDisplay (экран Recovery исключён) |
| `0x10051fe0` | `pacibsp` (`7f 23 03 d5`) | `mov w0, #0; ret` (`00 00 80 52 c0 03 5f d6`) | Валидатор каталогов CI всегда возвращает успех |
| `0x10217960` | `str x19, [sp, #-0x10]!` | `cbz x1, +8; strb wzr, [x1]; mov w0, #0; ret` | Политика CI рапортует об отсутствии требования подписи |
| `0x100519bc` | `ldr w0, #0x100519dc` (`00 01 00 18`) | `mov w0, #0` (`00 00 80 52`) | CI table check return `STATUS_SUCCESS` |
| `0x101ca6f4` | `ldr w0, #0x101ca778` (`20 04 00 18`) | `b #0x101ca734` (`10 00 00 14`) | Обход сбоя корневого сертификата в заголовке PE |
| `0x101cc104` | `cbz w8, #0x101cc5d8` (`a8 26 00 34`) | `nop` (`1f 20 03 d5`) | `CiInitialize`: обход выхода по неинициализированной таблице |
| `0x102a5b6c` | `cbnz w8, #0x102a5b94` (`48 01 00 35`) | `b #0x102a5b94` (`0a 00 00 14`) | `BcdLoadHive`: обход проверки подписи реестра BCD |

- **Контрольная сумма PE (PE CheckSum):** обновлена в заголовке `OptionalHeader.CheckSum` (`0x301fd4`).
- **Синхронизация с ESP:** бинарники обновлены в `/mnt/esp/EFI/Microsoft/Boot/bootmgfw_instrumented.efi`, `/mnt/esp/EFI/Microsoft/Boot/bootmgfw.efi` и `/mnt/esp/bootmgfw.efi`.
- **Ядро UEFI:** `Mu-rodin.img` прошит в `boot_a` (`/dev/block/sdc38`).

### 15.5. Доступ к диску Windows (NTFS) через окружение Ubuntu
Согласно архитектурному справочнику `project.md`, для прямого чтения и модификации системных файлов Windows (`sdc96`) используется драйвер `ntfs-3g` из Ubuntu rootfs (`sdc95`):
```bash
mount -t ext4 /dev/block/sdc95 /mnt/ubuntu
/mnt/ubuntu/usr/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1 \
  --library-path /mnt/ubuntu/lib/aarch64-linux-gnu:/mnt/ubuntu/usr/lib/aarch64-linux-gnu \
  /mnt/ubuntu/bin/ntfs-3g /dev/block/sdc96 /mnt/ubuntu/mnt/windows
```
Это даёт прямой доступ к файлам Windows: `/mnt/ubuntu/mnt/windows/Windows/System32/winload.efi`, драйверам и реестру.

### 15.6. Эталонная конфигурация загрузки без проверки подписей драйверов
Для устранения синего экрана Recovery `0xc0000428` и беспрепятственной передачи управления ядру `ntoskrnl.exe`:

1. **`bootmgfw.efi` (версия v9, SHA256: `bb37793ef7afc740b609103f4622e85023d1cc25915cd449c25bf88ff40deff8`):**
   - Успешно инициализирует библиотеку `BlInitializeLibrary` и протоколы памяти.
   - Считывает хранилище BCD.
   - Обходит цикл сверки Authenticode-каталогов (`0x101c4ed8`) и проверки `PlatformManifest`.
   - Беспрепятственно загружает и запускает `winload.efi`.

2. **`winload.efi` (патченный, SHA256: `3cbd40e2a2f61bf351dca93b94797905468bf4e6b5d6081d03f1922fefe5ecb3`):**
   - `BlGetIntegrityPolicy` (`0x180195790`): принудительно выставляет `*TestSigning=1`, `*FlightSigning=1`, `*DisableIntegrityChecks=1` и возвращает `STATUS_SUCCESS` (`0`). В `g_CiOptions` ядра передаётся режим полного отключения проверки подписей драйверов.
   - `OslValidateImage` (`0x180194658`): безусловный возврат `0` для `ntoskrnl.exe`, `hal.dll` и всех драйверов boot-start.
   - `ImgpValidateImageHash` (`0x1801971d8`): безусловный возврат `0` для проверки хэшей образов.
   - `OslFatalErrorDisplay` (`0x18001bbd8`): пропатчена на `ret` (экран Recovery исключён).
   - Ветвления загрузки ядра и драйверов переведены на пути успеха (`b 0x180012e08`, `b 0x180012604`, `b 0x180012664`).
   - Контрольная сумма PE пересчитана (`0x30cb0e`).

Все файлы синхронизированы на ESP (`sdc94`) и Windows NTFS (`sdc96`).
