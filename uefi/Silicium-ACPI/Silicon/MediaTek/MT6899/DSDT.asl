DefinitionBlock ("", "DSDT", 2, "MTK   ", "MT6899  ", 0x0000000D)
{
    Scope (_SB)
    {
        Device (CPU0)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        // CPU1..CPU7 enabled (SMP via PSCI CPU_ON, MPIDR 0x100..0x700)
        Device (CPU1)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 0x01)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU2)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 0x02)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU3)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 0x03)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU4)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 0x04)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU5)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 0x05)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU6)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 0x06)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        Device (CPU7)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 0x07)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        //
        // MediaTek High-Speed UART0
        //
        Device (UAR0)
        {
            Name (_HID, "MEDT0001")
            Name (_CID, "PNP0501")
            Name (_UID, Zero)

            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x11001000, 0x00001000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, ) { 0x319 }
            })

            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        //
        // Generic DMA Container restricting MT6899 SSUSB xHCI to 32-bit (< 4GB) DMA
        //
        Device (GDV0)
        {
            Name (_HID, "ACPI0004")
            Name (_UID, Zero)
            Name (_CCA, Zero)

            Name (_DMA, ResourceTemplate ()
            {
                QWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                    NonCacheable, ReadWrite,
                    0x0000000000000000, // Granularity
                    0x0000000000000000, // Min
                    0x00000000FFFFFFFF, // Max (32-bit < 4GB)
                    0x0000000000000000, // Translation Offset
                    0x0000000100000000) // Length = 4GB
            })

            Method (_STA, 0, NotSerialized) { Return (0x0F) }

            //
            // MediaTek MT6899 xHCI USB 3.0 Host Controller
            //
            Device (USB0)
            {
                Name (_HID, "PNP0D10")
                Name (_CID, "PNP0D10")
                Name (_UID, Zero)
                Name (_CCA, Zero)

                Name (_CRS, ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x11200000, 0x00001000)
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, ) { 0x2DA }
                })

                Method (_STA, 0, NotSerialized) { Return (0x0F) }
            }

            //
            // MediaTek MT6899 UFS 4.0 Host Controller (binds Windows inbox storufs.sys)
            //
            Device (UFS0)
            {
                Name (_HID, "MEDT0002")
                Name (_CID, "CC_010901")
                Name (_CLS, Package (0x03) { 0x01, 0x09, 0x01 })
                Name (_UID, Zero)
                Name (_CCA, Zero)

                Name (_CRS, ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x112B0000, 0x00003000)
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, ) { 0x2E3 }
                })

                Method (_STA, 0, NotSerialized) { Return (0x0F) }
            }

            //
            // Native MediaTek MT6899 ConnSys Wi-Fi 6 (CONNAC2x soc7_0 AXI + MT6637)
            // ConnInfra 0x18000000..0x1807FFFF is mapped via MmMapIoSpaceEx to avoid _CRS conflict with BTH0.
            //
            Device (WIFI)
            {
                Name (_HID, "MEDT00F0")
                Name (_UID, 0x00)
                Name (_CCA, Zero)

                Name (_CRS, ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x18080000, 0x00680000)
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Shared, , , ) { 0x000001D5 }
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Shared, , , ) { 0x000001CE }
                })

                Method (_STA, 0, NotSerialized) { Return (0x0F) }
            }
        }

        //
        // Standard Power Button
        //
        Device (PWRB)
        {
            Name (_HID, "PNP0C0C")
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        //
        // Goodix GT9916 Touch Screen (SPI1 + PERICFG_AO + GPIO)
        //
        Device (TOUC)
        {
            Name (_HID, "MEDT0010")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x11011800, 0x00001000)
                Memory32Fixed (ReadWrite, 0x11036000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x10005000, 0x00001000)
            })
        }

        //
        // Fuel Gauge + Charger Battery (I2C10 BQ28Z610 + I2C5 MT6375)
        //
        Device (BAT0)
        {
            Name (_HID, "MEDT0020")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x1F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x11280000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x11F01000, 0x00001000)
            })
        }

        //
        // Display + OLED Backlight (DSI0 + OVLSYS)
        //
        Device (DISP)
        {
            Name (_HID, "MEDT0030")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x1420A000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x14400000, 0x00010000)
            })
        }

        //
        // Hardware Buttons (Keypad + SPMI PMIF)
        //
        Device (BTNS)
        {
            Name (_HID, "MEDT0040")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x1C00E000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x1CC04000, 0x00001000)
            })
        }

        //
        // SoC Thermal Sensor (LVTS0 + LVTS1 + TIA_NTC)
        //
        Device (THRM)
        {
            Name (_HID, "MEDT0050")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x10315000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x10316000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x1CC00000, 0x00001000)
            })
        }

        //
        // Native MediaTek MT6899 ConnSys Bluetooth 5.x / BLE (ConnInfra + BGFSYS + BEIF)
        //
        Device (BTH0)
        {
            Name (_HID, "MEDT0060")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x18000000, 0x00080000)
                Memory32Fixed (ReadWrite, 0x18800000, 0x00030000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared, , , ) { 0x000001CF }
            })
        }

        //
        // Audio (MT6899 AFE + I2C6 AW882xx SmartPA)
        //
        Device (AUD0)
        {
            Name (_HID, "MEDT0070")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x11050000, 0x00010000)
                Memory32Fixed (ReadWrite, 0x11E00000, 0x00001000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared, , , ) { 0x000002DD }
            })
        }

        //
        // Linear Haptics (I2C0 AW86927)
        //
        Device (HAPT)
        {
            Name (_HID, "MEDT0080")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x11D00000, 0x00001000)
            })
        }

        //
        // USB-C PD & Fast Charger UCSI (shares I2C5/I2C10 via MmMapIoSpaceEx, no _CRS conflict)
        //
        Device (CHG0)
        {
            Name (_HID, "MEDT0090")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
        }

        //
        // CPUFreq HW + FDVFS + CSRAM_SYS
        //
        Device (CPUF)
        {
            Name (_HID, "MEDT00A0")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x0C0DD000, 0x00002000)
                Memory32Fixed (ReadWrite, 0x0C068000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x0011B000, 0x00002000)
            })
        }

        //
        // PWM IR Blaster
        //
        Device (IRTX)
        {
            Name (_HID, "MEDT00B0")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x11008000, 0x00001000)
            })
        }

        //
        // NXP NCI NFC (I2C3)
        //
        Device (NFC0)
        {
            Name (_HID, "MEDT00C0")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x11F00000, 0x00001000)
            })
        }

        //
        // SCP SensorHub (CFGREG + MBOX0..4)
        //
        Device (SENS)
        {
            Name (_HID, "MEDT00D0")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x1CB24000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x1CBFB000, 0x00005000)
            })
        }

        //
        // ConnSys GNSS Receiver
        //
        Device (GPS0)
        {
            Name (_HID, "MEDT00E0")
            Name (_UID, 0x00)
            Method (_STA, 0, NotSerialized) { Return (0x0F) }
            Name (_CRS, ResourceTemplate () {
                Memory32Fixed (ReadWrite, 0x18C00000, 0x00100000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared, , , ) { 0x000001C3 }
            })
        }
    }
}
