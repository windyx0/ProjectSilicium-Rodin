#ifndef _MT6899_HW_H_
#define _MT6899_HW_H_

#include <ntddk.h>

#ifdef __cplusplus
extern "C" {
#endif

//
// Common MT6899 Physical Addresses
//
#define MT6899_GPIO_PHYS        0x10005000ULL
#define MT6899_LVTS0_PHYS       0x10315000ULL
#define MT6899_LVTS1_PHYS       0x10316000ULL
#define MT6899_PERICFG_AO_PHYS  0x11036000ULL
#define MT6899_PWM_PHYS         0x11008000ULL
#define MT6899_I2C10_PHYS       0x11280000ULL
#define MT6899_XHCI_PHYS            0x11200000ULL
#define MT6899_SSUSB_IPPC_PAGE_PHYS 0x11203000ULL
#define MT6899_SSUSB_IPPC_OFF       0x0E00UL
#define MT6899_USB2_PHY_PHYS        0x11C90000ULL
#define MT6899_I2C0_PHYS        0x11D00000ULL
#define MT6899_I2C6_PHYS        0x11E00000ULL
#define MT6899_I2C3_PHYS        0x11F00000ULL
#define MT6899_I2C5_PHYS        0x11F01000ULL
#define MT6899_CONNSYS_PHYS     0x18000000ULL
#define MT6899_CONN_GPS_PHYS    0x18C00000ULL
#define MT6899_SPM_PHYS         0x1C001000ULL
#define MT6899_SPMI_PMIF_PHYS   0x1CC04000ULL

//
// MT6899 I2C v2 Controller Register Offsets
//
#define MTK_I2C_DATA_PORT         0x00
#define MTK_I2C_SLAVE_ADDR_LEGACY 0x04
#define MTK_I2C_INTR_MASK         0x08
#define MTK_I2C_INTR_STAT         0x0C
#define MTK_I2C_CONTROL           0x10
#define MTK_I2C_TRANSFER_LEN      0x14
#define MTK_I2C_TRANSAC_LEN       0x18
#define MTK_I2C_FIFO_STAT         0x30
#define MTK_I2C_FIFO_ADDR_CLR     0x38
#define MTK_I2C_TIMING            0x20
#define MTK_I2C_START             0x24
#define MTK_I2C_TRANSFER_LEN_AUX  0x44
#define MTK_I2C_SLAVE_ADDR        0x94

//
// MT6899 SPMI PMIF-M Register Offsets
//
#define MTK_PMIF_ACC_OFF          0x0800UL
#define MTK_PMIF_WDATA_OFF        0x0804UL
#define MTK_PMIF_RDATA_OFF        0x0814UL
#define MTK_PMIF_VLD_CLR_OFF      0x0824UL
#define MTK_PMIF_STA_OFF          0x0828UL

//
// Low-level MMIO Helpers
//
static __inline ULONG MtkRegRead32(_In_ const volatile UCHAR *Base, _In_ ULONG Offset) {
    return READ_REGISTER_ULONG((volatile ULONG *)(Base + Offset));
}

static __inline VOID MtkRegWrite32(_In_ volatile UCHAR *Base, _In_ ULONG Offset, _In_ ULONG Val) {
    WRITE_REGISTER_ULONG((volatile ULONG *)(Base + Offset), Val);
}

static __inline VOID MtkRegModify32(_In_ volatile UCHAR *Base, _In_ ULONG Offset, _In_ ULONG ClearMask, _In_ ULONG SetMask) {
    ULONG v = MtkRegRead32(Base, Offset);
    v = (v & ~ClearMask) | SetMask;
    MtkRegWrite32(Base, Offset, v);
}

static __inline USHORT MtkRegRead16(_In_ const volatile UCHAR *Base, _In_ ULONG Offset) {
    return READ_REGISTER_USHORT((volatile USHORT *)(Base + Offset));
}

static __inline VOID MtkRegWrite16(_In_ volatile UCHAR *Base, _In_ ULONG Offset, _In_ USHORT Val) {
    WRITE_REGISTER_USHORT((volatile USHORT *)(Base + Offset), Val);
}

static __inline UCHAR MtkRegRead8(_In_ const volatile UCHAR *Base, _In_ ULONG Offset) {
    return READ_REGISTER_UCHAR((volatile UCHAR *)(Base + Offset));
}

static __inline VOID MtkRegWrite8(_In_ volatile UCHAR *Base, _In_ ULONG Offset, _In_ UCHAR Val) {
    WRITE_REGISTER_UCHAR((volatile UCHAR *)(Base + Offset), Val);
}

static __inline VOID MtkDelayUs(_In_ ULONG Microseconds) {
    if (Microseconds < 1000 || KeGetCurrentIrql() != PASSIVE_LEVEL) {
        while (Microseconds > 0) {
            ULONG chunk = (Microseconds > 1000) ? 1000 : Microseconds;
            KeStallExecutionProcessor(chunk);
            Microseconds -= chunk;
        }
    } else {
        LARGE_INTEGER interval;
        interval.QuadPart = -(LONGLONG)Microseconds * 10LL;
        KeDelayExecutionThread(KernelMode, FALSE, &interval);
    }
}

static __inline VOID MtkDelayMs(_In_ ULONG Milliseconds) {
    MtkDelayUs(Milliseconds * 1000UL);
}

//
// ARM64 ATF Secure Monitor Call (SMC)
//
static __inline ULONGLONG MtkSmcCall(_In_ ULONGLONG a0, _In_ ULONGLONG a1, _In_ ULONGLONG a2, _In_ ULONGLONG a3) {
    register ULONGLONG x0 __asm__("x0") = a0;
    register ULONGLONG x1 __asm__("x1") = a1;
    register ULONGLONG x2 __asm__("x2") = a2;
    register ULONGLONG x3 __asm__("x3") = a3;
    register ULONGLONG x4 __asm__("x4") = 0;
    register ULONGLONG x5 __asm__("x5") = 0;
    register ULONGLONG x6 __asm__("x6") = 0;
    register ULONGLONG x7 __asm__("x7") = 0;
    __asm__ __volatile__("smc #0"
        : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3)
        : "r"(x4), "r"(x5), "r"(x6), "r"(x7)
        : "memory");
    return x0;
}

//
// MT6899 GPIO Pinmux & Direction Helpers (Base = 0x10005000)
//
static __inline VOID MtkGpioSetMode(_In_ volatile UCHAR *GpioBase, _In_ ULONG Pin, _In_ ULONG Mode) {
    if (!GpioBase || Pin >= 240) return;
    ULONG regOff = 0x0300UL + (Pin / 8UL) * 0x10UL;
    ULONG shift = (Pin % 8UL) * 4UL;
    ULONG clrMask = 0xFUL << shift;
    ULONG setMask = (Mode & 0xFUL) << shift;
    MtkRegWrite32(GpioBase, regOff + 0x08UL, clrMask);
    if (setMask) {
        MtkRegWrite32(GpioBase, regOff + 0x04UL, setMask);
    }
}

static __inline VOID MtkGpioSetDir(_In_ volatile UCHAR *GpioBase, _In_ ULONG Pin, _In_ BOOLEAN Output) {
    if (!GpioBase || Pin >= 240) return;
    ULONG regOff = 0x0000UL + (Pin / 32UL) * 0x10UL;
    ULONG bit = 1UL << (Pin % 32UL);
    MtkRegWrite32(GpioBase, regOff + (Output ? 0x04UL : 0x08UL), bit);
}

static __inline VOID MtkGpioSetOut(_In_ volatile UCHAR *GpioBase, _In_ ULONG Pin, _In_ BOOLEAN High) {
    if (!GpioBase || Pin >= 240) return;
    ULONG regOff = 0x0100UL + (Pin / 32UL) * 0x10UL;
    ULONG bit = 1UL << (Pin % 32UL);
    MtkRegWrite32(GpioBase, regOff + (High ? 0x04UL : 0x08UL), bit);
}

static __inline BOOLEAN MtkGpioGetIn(_In_ const volatile UCHAR *GpioBase, _In_ ULONG Pin) {
    if (!GpioBase || Pin >= 240) return FALSE;
    ULONG regOff = 0x0200UL + (Pin / 32UL) * 0x10UL;
    ULONG bit = 1UL << (Pin % 32UL);
    return (MtkRegRead32(GpioBase, regOff) & bit) != 0;
}

//
// MT6899 SPMI PMIF-M 8-bit Access (Base = 0x1CC04000, Slaves: MT6363=4, MT6368=5)
//
static __inline ULONG MtkSpmiRead8(_In_ volatile UCHAR *SpmiBase, _In_ UCHAR Slave, _In_ USHORT Reg) {
    if (!SpmiBase) return 0xFFFFFFFFUL;
    if ((MtkRegRead32(SpmiBase, MTK_PMIF_STA_OFF) & 0x0EUL) == 0x0CUL) {
        MtkRegWrite32(SpmiBase, MTK_PMIF_VLD_CLR_OFF, 1);
    }
    for (int i = 0; i < 4000; i++) {
        if ((MtkRegRead32(SpmiBase, MTK_PMIF_STA_OFF) & 0x0EUL) == 0) break;
    }
    MtkRegWrite32(SpmiBase, MTK_PMIF_ACC_OFF, 0xC0000000UL | ((ULONG)Slave << 24) | (ULONG)Reg);
    for (int i = 0; i < 6000; i++) {
        if ((MtkRegRead32(SpmiBase, MTK_PMIF_STA_OFF) & 0x0EUL) == 0x0CUL) {
            ULONG val = MtkRegRead32(SpmiBase, MTK_PMIF_RDATA_OFF) & 0xFFUL;
            MtkRegWrite32(SpmiBase, MTK_PMIF_VLD_CLR_OFF, 1);
            for (int j = 0; j < 1000; j++) {
                if ((MtkRegRead32(SpmiBase, MTK_PMIF_STA_OFF) & 0x0EUL) == 0) break;
            }
            return val;
        }
    }
    MtkRegWrite32(SpmiBase, MTK_PMIF_VLD_CLR_OFF, 1);
    return 0xFFFFFFFFUL;
}

static __inline VOID MtkSpmiWrite8(_In_ volatile UCHAR *SpmiBase, _In_ UCHAR Slave, _In_ USHORT Reg, _In_ UCHAR Val) {
    if (!SpmiBase) return;
    if ((MtkRegRead32(SpmiBase, MTK_PMIF_STA_OFF) & 0x0EUL) == 0x0CUL) {
        MtkRegWrite32(SpmiBase, MTK_PMIF_VLD_CLR_OFF, 1);
    }
    for (int i = 0; i < 4000; i++) {
        if ((MtkRegRead32(SpmiBase, MTK_PMIF_STA_OFF) & 0x0EUL) == 0) break;
    }
    MtkRegWrite32(SpmiBase, MTK_PMIF_WDATA_OFF, (ULONG)Val);
    MtkRegWrite32(SpmiBase, MTK_PMIF_ACC_OFF, 0xE0000000UL | ((ULONG)Slave << 24) | (ULONG)Reg);
    for (int i = 0; i < 6000; i++) {
        ULONG st = MtkRegRead32(SpmiBase, MTK_PMIF_STA_OFF) & 0x0EUL;
        if (st == 0) break;
        if (st == 0x0CUL) {
            MtkRegWrite32(SpmiBase, MTK_PMIF_VLD_CLR_OFF, 1);
            break;
        }
    }
}

static __inline VOID MtkSpmiUpdateBits8(_In_ volatile UCHAR *SpmiBase, _In_ UCHAR Slave, _In_ USHORT Reg, _In_ UCHAR Mask, _In_ UCHAR Val) {
    ULONG cur = MtkSpmiRead8(SpmiBase, Slave, Reg);
    if (cur == 0xFFFFFFFFUL) return;
    UCHAR nxt = (UCHAR)(((cur & (ULONG)(UCHAR)(~Mask)) | (Val & Mask)) & 0xFFUL);
    MtkSpmiWrite8(SpmiBase, Slave, Reg, nxt);
}

//
// MT6899 I2C v2 Controller Helpers (bounded waits, shared-bus safe)
//
static __inline BOOLEAN MtkI2cWaitBusIdle(_In_ volatile UCHAR *Base) {
    if (!Base) return FALSE;
    for (ULONG i = 0; i < 2500; i++) {
        if ((MtkRegRead16(Base, MTK_I2C_START) & 0x01U) == 0) {
            return TRUE;
        }
        KeStallExecutionProcessor(2);
    }
    return FALSE;
}

static __inline BOOLEAN MtkI2cWaitComplete(_In_ volatile UCHAR *Base) {
    for (ULONG i = 0; i < 10000; i++) {
        USHORT stat = MtkRegRead16(Base, MTK_I2C_INTR_STAT);
        if ((stat & 0x06U) != 0) {
            MtkRegWrite16(Base, MTK_I2C_INTR_STAT, stat);
            MtkRegWrite16(Base, MTK_I2C_FIFO_ADDR_CLR, 0x03);
            return FALSE;
        }
        if ((stat & 0x01U) != 0) {
            MtkRegWrite16(Base, MTK_I2C_INTR_STAT, stat);
            return TRUE;
        }
        KeStallExecutionProcessor(2);
    }
    MtkRegWrite16(Base, MTK_I2C_INTR_STAT, MtkRegRead16(Base, MTK_I2C_INTR_STAT));
    MtkRegWrite16(Base, MTK_I2C_FIFO_ADDR_CLR, 0x03);
    return FALSE;
}

static __inline BOOLEAN MtkI2cRawWrite(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7Bit,
    _In_reads_bytes_(WriteLen) const UCHAR *Buf,
    _In_ USHORT WriteLen
) {
    if (!Base || !Buf || WriteLen == 0 || WriteLen > 255) return FALSE;
    if (MtkRegRead16(Base, MTK_I2C_TIMING) == 0) return FALSE;
    if (!MtkI2cWaitBusIdle(Base)) return FALSE;

    MtkRegWrite16(Base, MTK_I2C_FIFO_ADDR_CLR, 0x03);
    MtkRegWrite16(Base, MTK_I2C_INTR_MASK, 0x00);
    MtkRegWrite16(Base, MTK_I2C_INTR_STAT, 0x020F);

    USHORT ctrl = (USHORT)((MtkRegRead16(Base, MTK_I2C_CONTROL) & (USHORT)(~0x037FU)) | 0x0020U);
    MtkRegWrite16(Base, MTK_I2C_CONTROL, ctrl);
    MtkRegWrite16(Base, MTK_I2C_SLAVE_ADDR, (USHORT)((Slave7Bit & 0x7FU) << 1));
    MtkRegWrite16(Base, MTK_I2C_TRANSFER_LEN, WriteLen);
    MtkRegWrite16(Base, MTK_I2C_TRANSAC_LEN, 1);

    USHORT prefill = (WriteLen <= 16) ? WriteLen : 16;
    USHORT idx = 0;
    for (; idx < prefill; idx++) {
        MtkRegWrite8(Base, MTK_I2C_DATA_PORT, Buf[idx]);
    }
    MtkRegWrite16(Base, MTK_I2C_START, 1);

    if (WriteLen <= 16) {
        return MtkI2cWaitComplete(Base);
    }

    for (ULONG iter = 0; iter < 50000; iter++) {
        USHORT stat = MtkRegRead16(Base, MTK_I2C_INTR_STAT);
        if ((stat & 0x06U) != 0) {
            MtkRegWrite16(Base, MTK_I2C_INTR_STAT, stat);
            MtkRegWrite16(Base, MTK_I2C_FIFO_ADDR_CLR, 0x03);
            return FALSE;
        }
        while (idx < WriteLen) {
            USHORT fstat = MtkRegRead16(Base, MTK_I2C_FIFO_STAT);
            if ((fstat & 0x02U) != 0) { // WR full bit or count; push when room available
                break;
            }
            MtkRegWrite8(Base, MTK_I2C_DATA_PORT, Buf[idx++]);
        }
        if ((stat & 0x01U) != 0 && idx >= WriteLen) {
            MtkRegWrite16(Base, MTK_I2C_INTR_STAT, stat);
            return TRUE;
        }
        KeStallExecutionProcessor(1);
    }
    MtkRegWrite16(Base, MTK_I2C_INTR_STAT, MtkRegRead16(Base, MTK_I2C_INTR_STAT));
    MtkRegWrite16(Base, MTK_I2C_FIFO_ADDR_CLR, 0x03);
    return FALSE;
}

static __inline BOOLEAN MtkI2cRawRead(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7Bit,
    _Out_writes_bytes_(ReadLen) PUCHAR OutBuf,
    _In_ USHORT ReadLen
) {
    if (!Base || !OutBuf || ReadLen == 0 || ReadLen > 255) return FALSE;
    if (MtkRegRead16(Base, MTK_I2C_TIMING) == 0) return FALSE;
    if (!MtkI2cWaitBusIdle(Base)) return FALSE;

    MtkRegWrite16(Base, MTK_I2C_FIFO_ADDR_CLR, 0x03);
    MtkRegWrite16(Base, MTK_I2C_INTR_MASK, 0x00);
    MtkRegWrite16(Base, MTK_I2C_INTR_STAT, 0x020F);

    USHORT ctrl = (USHORT)((MtkRegRead16(Base, MTK_I2C_CONTROL) & (USHORT)(~0x037FU)) | 0x0020U);
    MtkRegWrite16(Base, MTK_I2C_CONTROL, ctrl);
    MtkRegWrite16(Base, MTK_I2C_SLAVE_ADDR, (USHORT)(((Slave7Bit & 0x7FU) << 1) | 1U));
    MtkRegWrite16(Base, MTK_I2C_TRANSFER_LEN, ReadLen);
    MtkRegWrite16(Base, MTK_I2C_TRANSAC_LEN, 1);
    MtkRegWrite16(Base, MTK_I2C_START, 1);

    if (ReadLen <= 16) {
        if (!MtkI2cWaitComplete(Base)) return FALSE;
        for (USHORT i = 0; i < ReadLen; i++) {
            OutBuf[i] = MtkRegRead8(Base, MTK_I2C_DATA_PORT);
        }
        return TRUE;
    }

    USHORT idx = 0;
    for (ULONG iter = 0; iter < 50000; iter++) {
        USHORT stat = MtkRegRead16(Base, MTK_I2C_INTR_STAT);
        if ((stat & 0x06U) != 0) {
            MtkRegWrite16(Base, MTK_I2C_INTR_STAT, stat);
            MtkRegWrite16(Base, MTK_I2C_FIFO_ADDR_CLR, 0x03);
            return FALSE;
        }
        while (idx < ReadLen) {
            USHORT fstat = MtkRegRead16(Base, MTK_I2C_FIFO_STAT);
            if ((fstat & 0x01U) != 0) { // FIFO RD empty bit
                break;
            }
            OutBuf[idx++] = MtkRegRead8(Base, MTK_I2C_DATA_PORT);
        }
        if ((stat & 0x01U) != 0) {
            while (idx < ReadLen) {
                USHORT fstat = MtkRegRead16(Base, MTK_I2C_FIFO_STAT);
                if ((fstat & 0x01U) != 0) break;
                OutBuf[idx++] = MtkRegRead8(Base, MTK_I2C_DATA_PORT);
            }
            MtkRegWrite16(Base, MTK_I2C_INTR_STAT, stat);
            return (idx == ReadLen);
        }
        KeStallExecutionProcessor(1);
    }
    MtkRegWrite16(Base, MTK_I2C_INTR_STAT, MtkRegRead16(Base, MTK_I2C_INTR_STAT));
    MtkRegWrite16(Base, MTK_I2C_FIFO_ADDR_CLR, 0x03);
    return FALSE;
}

static __inline BOOLEAN MtkI2cWriteBytes(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7Bit,
    _In_ UCHAR Reg,
    _In_reads_bytes_(WriteLen) const UCHAR *Data,
    _In_ USHORT WriteLen
) {
    UCHAR tmp[16];
    if (!Data || WriteLen == 0 || WriteLen > 15) return FALSE;
    tmp[0] = Reg;
    for (USHORT i = 0; i < WriteLen; i++) tmp[1 + i] = Data[i];
    return MtkI2cRawWrite(Base, Slave7Bit, tmp, (USHORT)(WriteLen + 1U));
}

static __inline BOOLEAN MtkI2cReadBytes(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7Bit,
    _In_ UCHAR Reg,
    _Out_writes_bytes_(ReadLen) PUCHAR OutBuf,
    _In_ USHORT ReadLen
) {
    if (!Base || !OutBuf || ReadLen == 0 || ReadLen > 16) return FALSE;
    if (MtkRegRead16(Base, MTK_I2C_TIMING) == 0) return FALSE;
    if (!MtkI2cWaitBusIdle(Base)) return FALSE;

    MtkRegWrite16(Base, MTK_I2C_FIFO_ADDR_CLR, 0x03);
    MtkRegWrite16(Base, MTK_I2C_INTR_MASK, 0x00);
    MtkRegWrite16(Base, MTK_I2C_INTR_STAT, 0x020F);

    USHORT ctrl = (USHORT)((MtkRegRead16(Base, MTK_I2C_CONTROL) & (USHORT)(~0x031FU)) | 0x0032U);
    MtkRegWrite16(Base, MTK_I2C_CONTROL, ctrl);
    MtkRegWrite16(Base, MTK_I2C_SLAVE_ADDR, (USHORT)((Slave7Bit & 0x7FU) << 1));
    MtkRegWrite16(Base, MTK_I2C_TRANSFER_LEN, 1);
    MtkRegWrite16(Base, MTK_I2C_TRANSFER_LEN_AUX, ReadLen);
    MtkRegWrite16(Base, MTK_I2C_TRANSAC_LEN, 2);

    MtkRegWrite8(Base, MTK_I2C_DATA_PORT, Reg);
    MtkRegWrite16(Base, MTK_I2C_START, 1);

    if (!MtkI2cWaitComplete(Base)) {
        return FALSE;
    }

    for (USHORT i = 0; i < ReadLen; i++) {
        OutBuf[i] = MtkRegRead8(Base, MTK_I2C_DATA_PORT);
    }
    return TRUE;
}

static __inline BOOLEAN MtkI2cReadReg8(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7Bit,
    _In_ UCHAR Reg,
    _Out_ PUCHAR OutVal
) {
    return MtkI2cReadBytes(Base, Slave7Bit, Reg, OutVal, 1);
}

static __inline BOOLEAN MtkI2cWriteReg8(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7Bit,
    _In_ UCHAR Reg,
    _In_ UCHAR Val
) {
    return MtkI2cWriteBytes(Base, Slave7Bit, Reg, &Val, 1);
}

static __inline BOOLEAN MtkI2cUpdateBits8(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7Bit,
    _In_ UCHAR Reg,
    _In_ UCHAR Mask,
    _In_ UCHAR Val
) {
    UCHAR cur = 0;
    if (!MtkI2cReadReg8(Base, Slave7Bit, Reg, &cur)) return FALSE;
    UCHAR nxt = (UCHAR)((cur & (UCHAR)(~Mask)) | (Val & Mask));
    return MtkI2cWriteReg8(Base, Slave7Bit, Reg, nxt);
}

static __inline BOOLEAN MtkI2cReadReg16BE(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7Bit,
    _In_ UCHAR Reg,
    _Out_ PUSHORT OutVal
) {
    UCHAR buf[2] = {0, 0};
    if (!MtkI2cReadBytes(Base, Slave7Bit, Reg, buf, 2)) return FALSE;
    *OutVal = (USHORT)(((USHORT)buf[0] << 8) | (USHORT)buf[1]);
    return TRUE;
}

static __inline BOOLEAN MtkI2cWriteReg16BE(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7Bit,
    _In_ UCHAR Reg,
    _In_ USHORT Val
) {
    UCHAR buf[2];
    buf[0] = (UCHAR)((Val >> 8) & 0xFFU);
    buf[1] = (UCHAR)(Val & 0xFFU);
    return MtkI2cWriteBytes(Base, Slave7Bit, Reg, buf, 2);
}

#ifdef __cplusplus
}
#endif

#endif // _MT6899_HW_H_
