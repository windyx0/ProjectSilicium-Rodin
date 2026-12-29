#ifndef _MT6899_I2C_LOCK_H_
#define _MT6899_I2C_LOCK_H_

#include <ntddk.h>
#include "mt6899_hw.h"
#include "mt6899_batt_log.h"

//
// Verified MT6899 I2C v2 register offsets (from i2c-mt65xx.ko mt_i2c_regs_v2)
//
#define BATT_I2C_DATA_PORT          0x00UL
#define BATT_I2C_INTR_MASK          0x08UL
#define BATT_I2C_INTR_STAT          0x0CUL
#define BATT_I2C_CONTROL            0x10UL
#define BATT_I2C_TRANSFER_LEN       0x14UL
#define BATT_I2C_TRANSAC_LEN        0x18UL
#define BATT_I2C_TIMING             0x20UL
#define BATT_I2C_START              0x24UL
#define BATT_I2C_LTIMING            0x2CUL
#define BATT_I2C_FIFO_STAT          0x30UL
#define BATT_I2C_IO_CONFIG          0x34UL
#define BATT_I2C_FIFO_ADDR_CLR      0x38UL
#define BATT_I2C_EXT_CONF           0x40UL
#define BATT_I2C_TRANSFER_LEN_AUX   0x44UL
#define BATT_I2C_SOFTRESET          0x50UL
#define BATT_I2C_CLOCK_DIV          0x70UL
#define BATT_I2C_SLAVE_ADDR         0x94UL

//
// imp_iic_wrap clock gate registers
//   imp_iic_wrap_c = 0x11284000 (I2C10..13)
//   imp_iic_wrap_n = 0x11F02000 (I2C3, I2C5)
//
#define MT6899_IMP_IIC_WRAP_C_PHYS  0x11284000ULL
#define MT6899_IMP_IIC_WRAP_N_PHYS  0x11F02000ULL
#define BATT_IIC_WRAP_CG_STA        0xE00UL
#define BATT_IIC_WRAP_CG_CLR        0xE04UL
#define BATT_IIC_WRAP_CG_SET        0xE08UL

#define BATT_I2C_MAX_BUF            32U

typedef struct _BATT_I2C_SAVED_CFG {
    USHORT Timing;
    USHORT LTiming;
    USHORT ClockDiv;
    USHORT IoConfig;
    USHORT ExtConf;
} BATT_I2C_SAVED_CFG;

static __inline VOID BattI2cSaveCfg(_In_ volatile UCHAR *Base, _Out_ BATT_I2C_SAVED_CFG *Cfg) {
    Cfg->Timing = MtkRegRead16(Base, BATT_I2C_TIMING);
    Cfg->LTiming = MtkRegRead16(Base, BATT_I2C_LTIMING);
    Cfg->ClockDiv = MtkRegRead16(Base, BATT_I2C_CLOCK_DIV);
    Cfg->IoConfig = MtkRegRead16(Base, BATT_I2C_IO_CONFIG);
    Cfg->ExtConf = MtkRegRead16(Base, BATT_I2C_EXT_CONF);
}

static __inline VOID BattI2cSoftReset(_In_ volatile UCHAR *Base) {
    if (!Base) return;
    BATT_I2C_SAVED_CFG cfg;
    BattI2cSaveCfg(Base, &cfg);

    MtkRegWrite16(Base, BATT_I2C_SOFTRESET, 0x0001U);
    KeStallExecutionProcessor(10);
    MtkRegWrite16(Base, BATT_I2C_SOFTRESET, 0x0000U);
    KeStallExecutionProcessor(10);

    if (cfg.Timing == 0) {
        MtkRegWrite16(Base, BATT_I2C_IO_CONFIG, 0x0003U);
        MtkRegWrite16(Base, BATT_I2C_CLOCK_DIV, 0x0004U);
        MtkRegWrite16(Base, BATT_I2C_TIMING, 0x103FU);
        MtkRegWrite16(Base, BATT_I2C_LTIMING, 0x103FU);
        MtkRegWrite16(Base, BATT_I2C_EXT_CONF, 0x1801U);
    } else {
        MtkRegWrite16(Base, BATT_I2C_IO_CONFIG, cfg.IoConfig);
        MtkRegWrite16(Base, BATT_I2C_CLOCK_DIV, cfg.ClockDiv);
        MtkRegWrite16(Base, BATT_I2C_TIMING, cfg.Timing);
        MtkRegWrite16(Base, BATT_I2C_LTIMING, cfg.LTiming);
        MtkRegWrite16(Base, BATT_I2C_EXT_CONF, cfg.ExtConf);
    }
    MtkRegWrite16(Base, BATT_I2C_FIFO_ADDR_CLR, 0x0003U);
    MtkRegWrite16(Base, BATT_I2C_INTR_MASK, 0x0000U);
    MtkRegWrite16(Base, BATT_I2C_INTR_STAT, 0x020FU);
}

static __inline VOID BattI2cInitBus(
    _In_opt_ volatile UCHAR *Base,
    _In_opt_ volatile UCHAR *WrapBase,
    _In_z_ const CHAR *BusName,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!Base) {
        BattLogWrite(Log, "I2C[%s]: Base is NULL", BusName);
        return;
    }

    ULONG cgBefore = 0xFFFFFFFFUL;
    ULONG cgAfter = 0xFFFFFFFFUL;
    if (WrapBase) {
        cgBefore = MtkRegRead32(WrapBase, BATT_IIC_WRAP_CG_STA);
        MtkRegWrite32(WrapBase, BATT_IIC_WRAP_CG_CLR, 0xFFUL);
        KeStallExecutionProcessor(10);
        cgAfter = MtkRegRead32(WrapBase, BATT_IIC_WRAP_CG_STA);
    }

    USHORT timing = MtkRegRead16(Base, BATT_I2C_TIMING);
    USHORT ltiming = MtkRegRead16(Base, BATT_I2C_LTIMING);
    USHORT clkDiv = MtkRegRead16(Base, BATT_I2C_CLOCK_DIV);
    USHORT ioConf = MtkRegRead16(Base, BATT_I2C_IO_CONFIG);
    USHORT ctrl = MtkRegRead16(Base, BATT_I2C_CONTROL);
    USHORT extConf = MtkRegRead16(Base, BATT_I2C_EXT_CONF);
    BOOLEAN reinit = FALSE;

    if (timing == 0) {
        reinit = TRUE;
        MtkRegWrite16(Base, BATT_I2C_SOFTRESET, 0x0001U);
        KeStallExecutionProcessor(10);
        MtkRegWrite16(Base, BATT_I2C_SOFTRESET, 0x0000U);
        KeStallExecutionProcessor(10);

        MtkRegWrite16(Base, BATT_I2C_IO_CONFIG, 0x0003U);
        MtkRegWrite16(Base, BATT_I2C_CLOCK_DIV, 0x0004U);
        MtkRegWrite16(Base, BATT_I2C_TIMING, 0x103FU);
        MtkRegWrite16(Base, BATT_I2C_LTIMING, 0x103FU);
        MtkRegWrite16(Base, BATT_I2C_EXT_CONF, 0x1801U);
        MtkRegWrite16(Base, BATT_I2C_FIFO_ADDR_CLR, 0x0003U);
        MtkRegWrite16(Base, BATT_I2C_INTR_MASK, 0x0000U);
        MtkRegWrite16(Base, BATT_I2C_INTR_STAT, 0x020FU);

        timing = MtkRegRead16(Base, BATT_I2C_TIMING);
        ltiming = MtkRegRead16(Base, BATT_I2C_LTIMING);
        clkDiv = MtkRegRead16(Base, BATT_I2C_CLOCK_DIV);
        ioConf = MtkRegRead16(Base, BATT_I2C_IO_CONFIG);
        ctrl = MtkRegRead16(Base, BATT_I2C_CONTROL);
        extConf = MtkRegRead16(Base, BATT_I2C_EXT_CONF);
    } else {
        if ((MtkRegRead16(Base, BATT_I2C_START) & 0x01U) != 0) {
            BattI2cSoftReset(Base);
        }
        if (extConf == 0) {
            MtkRegWrite16(Base, BATT_I2C_EXT_CONF, 0x1801U);
            extConf = MtkRegRead16(Base, BATT_I2C_EXT_CONF);
        }
    }

    BattLogWrite(
        Log,
        "I2C[%s]: init=%s timing=0x%04X ltiming=0x%04X clkdiv=0x%04X ioconf=0x%04X ctrl=0x%04X extconf=0x%04X cg=0x%08X->0x%08X",
        BusName,
        reinit ? "NEW" : "LK",
        timing,
        ltiming,
        clkDiv,
        ioConf,
        ctrl,
        extConf,
        cgBefore,
        cgAfter
    );
}

static __inline BOOLEAN BattI2cWaitIdle(_In_ volatile UCHAR *Base) {
    for (ULONG i = 0; i < 3000; i++) {
        if ((MtkRegRead16(Base, BATT_I2C_START) & 0x01U) == 0) {
            return TRUE;
        }
        KeStallExecutionProcessor(2);
    }
    return FALSE;
}

static __inline BOOLEAN BattI2cWaitDoneEx(_In_ volatile UCHAR *Base, _Out_opt_ PUSHORT OutErrStat) {
    if (OutErrStat) *OutErrStat = 0;
    for (ULONG i = 0; i < 15000; i++) {
        USHORT stat = MtkRegRead16(Base, BATT_I2C_INTR_STAT);
        if ((stat & 0x06U) != 0) {
            if (OutErrStat) *OutErrStat = stat;
            MtkRegWrite16(Base, BATT_I2C_INTR_STAT, stat);
            MtkRegWrite16(Base, BATT_I2C_FIFO_ADDR_CLR, 0x03U);
            return FALSE;
        }
        if ((stat & 0x01U) != 0) {
            MtkRegWrite16(Base, BATT_I2C_INTR_STAT, stat);
            return TRUE;
        }
        KeStallExecutionProcessor(2);
    }
    if (OutErrStat) *OutErrStat = 0xFFFFU;
    MtkRegWrite16(Base, BATT_I2C_INTR_STAT, MtkRegRead16(Base, BATT_I2C_INTR_STAT));
    MtkRegWrite16(Base, BATT_I2C_FIFO_ADDR_CLR, 0x03U);
    return FALSE;
}

static __inline BOOLEAN BattI2cWaitDone(_In_ volatile UCHAR *Base) {
    return BattI2cWaitDoneEx(Base, NULL);
}

static __inline BOOLEAN BattI2cWriteBufOnce(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7,
    _In_ UCHAR Reg,
    _In_reads_bytes_(Len) const UCHAR *Data,
    _In_ USHORT Len
) {
    if (!Base || !Data || Len == 0 || Len > BATT_I2C_MAX_BUF) return FALSE;
    if (MtkRegRead16(Base, BATT_I2C_TIMING) == 0) return FALSE;
    if (!BattI2cWaitIdle(Base)) {
        BattI2cSoftReset(Base);
        if (!BattI2cWaitIdle(Base)) return FALSE;
    }

    UCHAR tmp[BATT_I2C_MAX_BUF + 1];
    USHORT total = (USHORT)(Len + 1U);
    tmp[0] = Reg;
    for (USHORT i = 0; i < Len; i++) tmp[1 + i] = Data[i];

    MtkRegWrite16(Base, BATT_I2C_FIFO_ADDR_CLR, 0x03U);
    MtkRegWrite16(Base, BATT_I2C_INTR_MASK, 0x00U);
    MtkRegWrite16(Base, BATT_I2C_INTR_STAT, 0x020FU);

    USHORT ctrl = (USHORT)((MtkRegRead16(Base, BATT_I2C_CONTROL) & (USHORT)(~0x037FU)) | 0x0028U); // ACKERR_DET_EN | CLK_EXT_EN
    MtkRegWrite16(Base, BATT_I2C_CONTROL, ctrl);
    MtkRegWrite16(Base, BATT_I2C_SLAVE_ADDR, (USHORT)((Slave7 & 0x7FU) << 1));
    MtkRegWrite16(Base, BATT_I2C_TRANSFER_LEN, total);
    MtkRegWrite16(Base, BATT_I2C_TRANSAC_LEN, 1);

    USHORT prefill = (total <= 16U) ? total : 16U;
    USHORT idx = 0;
    for (; idx < prefill; idx++) {
        MtkRegWrite8(Base, BATT_I2C_DATA_PORT, tmp[idx]);
    }
    MtkRegWrite16(Base, BATT_I2C_START, 1);

    if (total <= 16U) {
        return BattI2cWaitDone(Base);
    }

    for (ULONG iter = 0; iter < 60000; iter++) {
        USHORT stat = MtkRegRead16(Base, BATT_I2C_INTR_STAT);
        if ((stat & 0x06U) != 0) {
            MtkRegWrite16(Base, BATT_I2C_INTR_STAT, stat);
            MtkRegWrite16(Base, BATT_I2C_FIFO_ADDR_CLR, 0x03U);
            return FALSE;
        }
        while (idx < total) {
            USHORT fstat = MtkRegRead16(Base, BATT_I2C_FIFO_STAT);
            if ((fstat & 0x02U) != 0) break; // WR_FULL
            MtkRegWrite8(Base, BATT_I2C_DATA_PORT, tmp[idx++]);
        }
        if ((stat & 0x01U) != 0 && idx >= total) {
            MtkRegWrite16(Base, BATT_I2C_INTR_STAT, stat);
            return TRUE;
        }
        KeStallExecutionProcessor(1);
    }
    MtkRegWrite16(Base, BATT_I2C_INTR_STAT, MtkRegRead16(Base, BATT_I2C_INTR_STAT));
    MtkRegWrite16(Base, BATT_I2C_FIFO_ADDR_CLR, 0x03U);
    return FALSE;
}

static __inline BOOLEAN BattI2cReadBufMode(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7,
    _In_ UCHAR Reg,
    _Out_writes_bytes_(Len) PUCHAR OutBuf,
    _In_ USHORT Len,
    _In_ BOOLEAN UseRepeatedStart,
    _Out_opt_ PUSHORT OutErrStat
) {
    if (OutErrStat) *OutErrStat = 0;
    if (!Base || !OutBuf || Len == 0 || Len > BATT_I2C_MAX_BUF) return FALSE;
    if (MtkRegRead16(Base, BATT_I2C_TIMING) == 0) return FALSE;
    if (!BattI2cWaitIdle(Base)) {
        BattI2cSoftReset(Base);
        if (!BattI2cWaitIdle(Base)) {
            if (OutErrStat) *OutErrStat = 0xFFFEU;
            return FALSE;
        }
    }

    MtkRegWrite16(Base, BATT_I2C_FIFO_ADDR_CLR, 0x03U);
    MtkRegWrite16(Base, BATT_I2C_INTR_MASK, 0x00U);
    MtkRegWrite16(Base, BATT_I2C_INTR_STAT, 0x020FU);

    // 0x003A = ACKERR_DET_EN | DIR_CHG | CLK_EXT_EN | RS
    // 0x0038 = ACKERR_DET_EN | DIR_CHG | CLK_EXT_EN (STOP+START, matches LK ctrl=0x0038)
    USHORT flags = UseRepeatedStart ? 0x003AU : 0x0038U;
    USHORT ctrl = (USHORT)((MtkRegRead16(Base, BATT_I2C_CONTROL) & (USHORT)(~0x031FU)) | flags);
    MtkRegWrite16(Base, BATT_I2C_CONTROL, ctrl);
    MtkRegWrite16(Base, BATT_I2C_SLAVE_ADDR, (USHORT)((Slave7 & 0x7FU) << 1));
    MtkRegWrite16(Base, BATT_I2C_TRANSFER_LEN, 1);
    MtkRegWrite16(Base, BATT_I2C_TRANSFER_LEN_AUX, Len);
    MtkRegWrite16(Base, BATT_I2C_TRANSAC_LEN, 2);

    MtkRegWrite8(Base, BATT_I2C_DATA_PORT, Reg);
    MtkRegWrite16(Base, BATT_I2C_START, 1);

    if (Len <= 16U) {
        if (!BattI2cWaitDoneEx(Base, OutErrStat)) return FALSE;
        for (USHORT i = 0; i < Len; i++) {
            OutBuf[i] = MtkRegRead8(Base, BATT_I2C_DATA_PORT);
        }
        return TRUE;
    }

    USHORT idx = 0;
    for (ULONG iter = 0; iter < 60000; iter++) {
        USHORT stat = MtkRegRead16(Base, BATT_I2C_INTR_STAT);
        if ((stat & 0x06U) != 0) {
            if (OutErrStat) *OutErrStat = stat;
            MtkRegWrite16(Base, BATT_I2C_INTR_STAT, stat);
            MtkRegWrite16(Base, BATT_I2C_FIFO_ADDR_CLR, 0x03U);
            return FALSE;
        }
        while (idx < Len) {
            USHORT fstat = MtkRegRead16(Base, BATT_I2C_FIFO_STAT);
            if ((fstat & 0x01U) != 0) break; // RD_EMPTY
            OutBuf[idx++] = MtkRegRead8(Base, BATT_I2C_DATA_PORT);
        }
        if ((stat & 0x01U) != 0) {
            while (idx < Len) {
                USHORT fstat = MtkRegRead16(Base, BATT_I2C_FIFO_STAT);
                if ((fstat & 0x01U) != 0) break;
                OutBuf[idx++] = MtkRegRead8(Base, BATT_I2C_DATA_PORT);
            }
            MtkRegWrite16(Base, BATT_I2C_INTR_STAT, stat);
            return (idx == Len);
        }
        KeStallExecutionProcessor(1);
    }
    if (OutErrStat) *OutErrStat = 0xFFFFU;
    MtkRegWrite16(Base, BATT_I2C_INTR_STAT, MtkRegRead16(Base, BATT_I2C_INTR_STAT));
    MtkRegWrite16(Base, BATT_I2C_FIFO_ADDR_CLR, 0x03U);
    return FALSE;
}

static __inline BOOLEAN BattI2cReadBufOnce(
    _In_ volatile UCHAR *Base,
    _In_ UCHAR Slave7,
    _In_ UCHAR Reg,
    _Out_writes_bytes_(Len) PUCHAR OutBuf,
    _In_ USHORT Len
) {
    return BattI2cReadBufMode(Base, Slave7, Reg, OutBuf, Len, TRUE, NULL);
}

static __inline BOOLEAN BattI2cReadBufStopStart(
    _In_opt_ volatile UCHAR *Base,
    _In_ UCHAR Slave7,
    _In_ UCHAR Reg,
    _Out_writes_bytes_(Len) PUCHAR OutBuf,
    _In_ USHORT Len,
    _Out_opt_ PUSHORT OutErrStat
) {
    if (!Base) return FALSE;
    return BattI2cReadBufMode(Base, Slave7, Reg, OutBuf, Len, FALSE, OutErrStat);
}

static __inline BOOLEAN BattI2cRead16LEEx(
    _In_opt_ volatile UCHAR *Base,
    _In_ UCHAR Slave7,
    _In_ UCHAR Reg,
    _Out_ PUSHORT OutVal,
    _Out_opt_ PBOOLEAN OutUsedStopStart,
    _Out_opt_ PUSHORT OutLastIntrStat
) {
    UCHAR buf[2] = {0, 0};
    USHORT errStat = 0;
    if (OutUsedStopStart) *OutUsedStopStart = FALSE;
    if (OutLastIntrStat) *OutLastIntrStat = 0;
    if (!Base) return FALSE;

    if (BattI2cReadBufMode(Base, Slave7, Reg, buf, 2, TRUE, &errStat)) {
        *OutVal = (USHORT)((USHORT)buf[0] | ((USHORT)buf[1] << 8));
        return TRUE;
    }
    KeStallExecutionProcessor(100);
    if (BattI2cReadBufMode(Base, Slave7, Reg, buf, 2, FALSE, &errStat)) {
        if (OutUsedStopStart) *OutUsedStopStart = TRUE;
        *OutVal = (USHORT)((USHORT)buf[0] | ((USHORT)buf[1] << 8));
        return TRUE;
    }
    if (OutLastIntrStat) *OutLastIntrStat = errStat;
    return FALSE;
}

static __inline BOOLEAN BattI2cWriteBuf(
    _In_opt_ volatile UCHAR *Base,
    _In_ UCHAR Slave7,
    _In_ UCHAR Reg,
    _In_reads_bytes_(Len) const UCHAR *Data,
    _In_ USHORT Len
) {
    if (!Base) return FALSE;
    for (ULONG attempt = 0; attempt < 2; attempt++) {
        if (BattI2cWriteBufOnce(Base, Slave7, Reg, Data, Len)) {
            return TRUE;
        }
        KeStallExecutionProcessor(20);
    }
    return FALSE;
}

static __inline BOOLEAN BattI2cReadBuf(
    _In_opt_ volatile UCHAR *Base,
    _In_ UCHAR Slave7,
    _In_ UCHAR Reg,
    _Out_writes_bytes_(Len) PUCHAR OutBuf,
    _In_ USHORT Len
) {
    if (!Base) return FALSE;
    for (ULONG attempt = 0; attempt < 2; attempt++) {
        if (BattI2cReadBufOnce(Base, Slave7, Reg, OutBuf, Len)) {
            return TRUE;
        }
        KeStallExecutionProcessor(20);
    }
    return FALSE;
}

static __inline BOOLEAN BattI2cRead8(_In_opt_ volatile UCHAR *Base, _In_ UCHAR Slave7, _In_ UCHAR Reg, _Out_ PUCHAR OutVal) {
    return BattI2cReadBuf(Base, Slave7, Reg, OutVal, 1);
}

static __inline BOOLEAN BattI2cWrite8(_In_opt_ volatile UCHAR *Base, _In_ UCHAR Slave7, _In_ UCHAR Reg, _In_ UCHAR Val) {
    return BattI2cWriteBuf(Base, Slave7, Reg, &Val, 1);
}

static __inline BOOLEAN BattI2cUpdateBits8(_In_opt_ volatile UCHAR *Base, _In_ UCHAR Slave7, _In_ UCHAR Reg, _In_ UCHAR Mask, _In_ UCHAR Val) {
    UCHAR cur = 0;
    if (!BattI2cRead8(Base, Slave7, Reg, &cur)) return FALSE;
    UCHAR nxt = (UCHAR)((cur & (UCHAR)(~Mask)) | (Val & Mask));
    if (nxt == cur) return TRUE;
    return BattI2cWrite8(Base, Slave7, Reg, nxt);
}

static __inline BOOLEAN BattI2cRead16LE(_In_opt_ volatile UCHAR *Base, _In_ UCHAR Slave7, _In_ UCHAR Reg, _Out_ PUSHORT OutVal) {
    UCHAR buf[2] = {0, 0};
    if (!BattI2cReadBuf(Base, Slave7, Reg, buf, 2)) return FALSE;
    *OutVal = (USHORT)((USHORT)buf[0] | ((USHORT)buf[1] << 8));
    return TRUE;
}

static __inline BOOLEAN BattI2cWrite16LE(_In_opt_ volatile UCHAR *Base, _In_ UCHAR Slave7, _In_ UCHAR Reg, _In_ USHORT Val) {
    UCHAR buf[2];
    buf[0] = (UCHAR)(Val & 0xFFU);
    buf[1] = (UCHAR)((Val >> 8) & 0xFFU);
    return BattI2cWriteBuf(Base, Slave7, Reg, buf, 2);
}

static __inline BOOLEAN BattI2cRead16BE(_In_opt_ volatile UCHAR *Base, _In_ UCHAR Slave7, _In_ UCHAR Reg, _Out_ PUSHORT OutVal) {
    UCHAR buf[2] = {0, 0};
    if (!BattI2cReadBuf(Base, Slave7, Reg, buf, 2)) return FALSE;
    *OutVal = (USHORT)(((USHORT)buf[0] << 8) | (USHORT)buf[1]);
    return TRUE;
}

#endif // _MT6899_I2C_LOCK_H_
