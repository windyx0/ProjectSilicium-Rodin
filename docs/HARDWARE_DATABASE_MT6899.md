# Аппаратная база портирования MT6899 (`rodin` / Dimensity 8400-Ultra)

Справочная таблица для будущих портов Windows ARM64, UEFI и Linux на **MT6899** и родственных SoC MediaTek. Все адреса и прерывания сверены с актуальным `DSDT.asl`, `drivers/common/mt6899_hw.h` и `drivers/mt6899gpu/mt6899gpu.c`.

---

## 1. Карта устройств ACPI (`DSDT.asl`)

| Устройство | `_HID` / `_CID` | Физический адрес MMIO | Размер | Прерывания (GIC SPI/IRQ) | Назначение |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `CPU0..CPU7` | `ACPI0007` | — | — | — | 8 ядер (PSCI `CPU_ON`, `MPIDR 0x000..0x700`) |
| `UAR0` | `MEDT0001` / `PNP0501` | `0x11001000` | `0x1000` | `0x319` | High-Speed UART0 |
| `GDV0` | `ACPI0004` | DMA `0..0xFFFFFFFF` | `4 GB` | — | Контейнер 32-bit DMA для USB/UFS/Wi-Fi |
| `USB0` (в `GDV0`) | `PNP0D10` | `0x11200000` | `0x1000` | `0x2DA` | SSUSB xHCI USB 3.0 Host |
| `UFS0` (в `GDV0`) | `MEDT0002` / `CC_010901` | `0x112B0000` | `0x3000` | `0x2E3` | UFS 4.0 Host Controller (`storufs.sys`) |
| `WIFI` (в `GDV0`) | `MEDT00F0` | `0x18080000` | `0x680000` | `0x1D5`, `0x1CE` (Shared) | ConnSys Wi-Fi 6 (`MT6639` / CONNAC2x) |
| `PWRB` | `PNP0C0C` | — | — | — | Кнопка питания |
| `TOUC` | `MEDT0010` | `0x11011800` (SPI1)<br>`0x11036000` (PERICFG_AO)<br>`0x10005000` (GPIO) | `0x1000` ×3 | Polling/GPIO | Тачскрин Goodix GT9916 |
| `BAT0` | `MEDT0020` | `0x11280000` (I2C10)<br>`0x11F01000` (I2C5) | `0x1000` ×2 | — | BQ28Z610 + MT6375 (заряд/топливомер) |
| `DISP` | `MEDT0030` | `0x1420A000` (DSI0)<br>`0x14400000` (OVLSYS) | `0x1000`<br>`0x10000` | — | Панель OLED + яркость |
| `BTNS` | `MEDT0040` | `0x1C00E000` (Keypad)<br>`0x1CC04000` (SPMI PMIF) | `0x1000` ×2 | — | Аппаратные кнопки |
| `THRM` | `MEDT0050` | `0x10315000` (LVTS0)<br>`0x10316000` (LVTS1)<br>`0x1CC00000` (TIA_NTC) | `0x1000` ×3 | — | Температурные сенсоры SoC |
| `BTH0` | `MEDT0060` | `0x18000000` (ConnInfra)<br>`0x18800000` (BGFSYS) | `0x80000`<br>`0x30000` | `0x1CF` (Shared) | ConnSys Bluetooth 5.x / BLE |
| `AUD0` | `MEDT0070` | `0x11050000` (AFE)<br>`0x11E00000` (I2C6) | `0x10000`<br>`0x1000` | `0x2DD` (Shared) | Аудио AFE + SmartPA AW882xx |
| `HAPT` | `MEDT0080` | `0x11D00000` (I2C0) | `0x1000` | — | Линейный виброотклик AW86927 |
| `CHG0` | `MEDT0090` | Без `_CRS` (см. ниже) | — | — | USB-C PD / UCSI (I2C5/I2C10 через `MmMapIoSpaceEx`) |
| `CPUF` | `MEDT00A0` | `0x0C0DD000` (CPUFreq HW)<br>`0x0C068000` (FDVFS)<br>`0x0011B000` (CSRAM_SYS) | `0x2000`<br>`0x1000`<br>`0x2000` | — | Управление частотами CPU |
| `IRTX` | `MEDT00B0` | `0x11008000` (PWM) | `0x1000` | — | ИК-передатчик |
| `NFC0` | `MEDT00C0` | `0x11F00000` (I2C3) | `0x1000` | — | NXP NCI NFC |
| `SENS` | `MEDT00D0` | `0x1CB24000` (CFGREG)<br>`0x1CBFB000` (MBOX0..4) | `0x1000`<br>`0x5000` | — | SCP SensorHub |
| `GPS0` | `MEDT00E0` | `0x18C00000` | `0x100000` | `0x1C3` (Shared) | ConnSys GNSS |
| **GPU** | Прямой MMIO | `0x13000000` | `0x100000` (1 MB) | — | Mali-G720 (Valhall 12.8 r0p1 / CSF v3.0 + Doorbells 0..7) |

---

## 2. Дополнительные системные адреса (`mt6899_hw.h`)

| Блок | Базовый адрес | Назначение |
| :--- | :--- | :--- |
| `SSUSB_IPPC_PAGE` | `0x11203000` (offset `0x0E00`) | Управление питанием/портами SSUSB |
| `USB2_PHY` | `0x11C90000` | USB2 PHY |
| `SPM` | `0x1C001000` | System Power Manager |
| `BT coredump EMI` | `0x88958000` | Диагностический регион coredump подсистемы BT |
| `ramoops` | `0x6EC00000` (`0x410000`) | pmsg (`0x200000`) + console (`0x200000`) |

---

## 3. Критические грабли MediaTek (для будущих портов)

1. **Контейнер 32-bit DMA (`GDV0`) для xHCI**: без `_DMA` окна `0x00000000..0xFFFFFFFF` на родительском `ACPI0004` контроллер `PNP0D10` получает буферы выше `4 GB`, что ломает USB в Windows 11 ARM64.
2. **Общие ресурсы ConnInfra (`0x18000000..0x1807FFFF`)**: Windows запрещает дублировать `_CRS` между двумя устройствами. В `DSDT.asl` окно отдано `BTH0` (`MEDT0060`), а `WIFI` (`MEDT00F0`) мапит его через `MmMapIoSpaceEx`. Аналогично `CHG0` делит I2C5/I2C10 с `BAT0`.
3. **Холодный старт Bluetooth (`mt6899bt`)**: на MT6899/MT6639 **обязательно** выполнять `BtBeifReset(ctx)` **до** `BtBgfPowerOn(ctx)` — обратный порядок вызывает assert прошивки `<ASSERT> driver/uart_emi.c #962` после холодного ребута.
4. **Кеширование слотов в MediaTek LK**: команда `fastboot set_active <a|b>` возвращает `OKAY`, но `fastboot getvar current-slot` может показывать старый слот до перезагрузки. Проверяйте `slot-unbootable:<slot>` (`no`) и `slot-retry-count:<slot>`.
5. **UFS 4.0 с 4Kn секторами**: все смещения и размеры в инструментах разметки/GPT и `storufs` должны учитывать логический блок `4096` байт (`lua0`/`lua1` по 8 MB, `lua2` — основной массив разделов).
6. **I2C v2 на MT6899**: смещение регистра `SLAVE_ADDR` — `0x94` (не legacy `0x04`), `TRANSFER_LEN_AUX` — `0x44`, `FIFO_ADDR_CLR` — `0x38`.
