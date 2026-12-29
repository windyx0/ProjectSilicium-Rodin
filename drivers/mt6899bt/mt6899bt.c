#include <ntddk.h>
#include <ntstrsafe.h>
#include <wdf.h>
#ifndef FILE_DEVICE_BLUETOOTH
#define FILE_DEVICE_BLUETOOTH 0x00000041
#endif
#include <bthxddi.h>
#include "mt6899_cmdbt.h"

#define MT6899_BT_TAG 'tBTM'

// Physical base addresses (MT6899 / POCO X7 Pro)
#define CONNSYS_PHYS_BASE     0x18000000ULL
#define CONNSYS_PHYS_LEN      0x00080000UL
#define BGFSYS_PHYS_BASE      0x18800000ULL
#define BGFSYS_PHYS_LEN       0x00030000UL

#define TOPCKGEN_PHYS         0x10000000ULL
#define INFRACFG_AO_PHYS      0x10001000ULL
#define GPIO_PHYS             0x10005000ULL
#define INFRABUS_PROT_PHYS    0x1002C000ULL
#define IOCFG_RT_PHYS         0x11B50000ULL
#define SPM_PHYS              0x1C001000ULL
#define RC_MODE_PHYS          0x1C00D000ULL
#define SPMI_PMIF_PHYS        0x1CC04000ULL

#define CONNSYS_EMI_BASE_PHYS 0x87E00000ULL
#define CONNSYS_EMI_MAX_SIZE  0x00C00000UL
#define BT_RO_EMI_HDR_PHYS    0x88948000ULL  // 0x87E00000 + 0xB48000
#define BT_FW_VER_PTR_PHYS    0x88948024ULL  // 0x87E00000 + 0xB48024
#define BT_COREDUMP_EMI_PHYS  0x88958000ULL  // 0x87E00000 + 0xB58000 (96 KiB BT coredump EMI)
#define BEIF_EMI_PHYS         0x889A0000ULL  // 0x87E00000 + 0xBA0000
#define BEIF_EMI_LEN          0x00008000UL
#define BGF_POWER_OFF_CR_PHYS 0x18834000ULL  // +0x1C bit 8 per stock bgfsys_power_off

// Offsets inside ConnSysBase (0x18000000..0x1807FFFF)
#define OFF_CONN_RGU_ON       0x00000UL
#define OFF_CONN_CFG_ON       0x01000UL
#define OFF_CONN_WT_SLP       0x03000UL
#define OFF_CONN_BUS_CR_ON    0x0E000UL
#define OFF_CONN_CFG          0x11000UL
#define OFF_CONN_CLKGEN_TOP   0x12000UL
#define OFF_CONN_DBG_CTL      0x23000UL
#define OFF_CCIF_BGF2AP_SWIRQ 0x3E000UL  // 0x1803E000
#define OFF_BEIF_REG          0x3F000UL  // 0x1803F000 (+0x0C doorbell, +0x10 status, +0x14 clear)
#define OFF_CONN_THERM_CTL    0x40000UL
#define OFF_CONN_AFE_CTL      0x41000UL
#define OFF_CONN_RF_SPI_MST   0x42000UL
#define OFF_CONN_BUS_CR       0x4B000UL
#define OFF_CONN_OFF_DBG_AO   0x4D000UL
#define OFF_CONN_SYSRAM       0x50000UL
#define OFF_CONN_SYSRAM_SW_CR 0x53800UL
#define OFF_CONN_HOST_CSR_TOP 0x60000UL
#define OFF_CONN_SEMAPHORE    0x70000UL

// Verified ConnInfra register offsets
#define REG_CFG_ON_PWRCTRL0   (OFF_CONN_CFG_ON + 0x200UL)       // 0x18001200
#define REG_CFG_ON_PWRCTRL1   (OFF_CONN_CFG_ON + 0x210UL)       // 0x18001210
#define REG_WAKEPU_BT         (OFF_CONN_HOST_CSR_TOP + 0x1A8UL) // 0x180601A8
#define REG_BT_LPCTL          (OFF_CONN_HOST_CSR_TOP + 0x30UL)  // 0x18060030
#define REG_BT_IRQ_STA_CLR    (OFF_CONN_HOST_CSR_TOP + 0x34UL)  // 0x18060034
#define REG_BT_MAILBOX_CLR    (OFF_CONN_HOST_CSR_TOP + 0x3CUL)  // 0x1806003C
#define REG_BT_DBG_PC         (OFF_CONN_DBG_CTL + 0x0A00UL)     // 0x18023A00
#define REG_BT_DBG_MAGIC      (OFF_CONN_DBG_CTL + 0x0A04UL)     // 0x18023A04 (NOT 0x3A04!)

// HW Semaphores
#define SEMA_RFSPI_ID         12UL
#define SEMA_SW_CR_ID         23UL

// CONNDRV_TYPE_BT = 0 -> BIT0 in SYSRAM_SW_CR + 0x34
#define SYSRAM_RADIO_BT_BIT   0x01UL

// Offsets inside BgfBase (0x18800000..0x1882FFFF)
#define OFF_BGF_CFG           0x00000UL
#define OFF_BGF_CFG_ON        0x12000UL
#define OFF_BGF_BUS_CTL       0x20000UL

// SPMI PMIF-M offsets (MT6899)
#define PMIF_ACC_OFF          0x0800UL
#define PMIF_WDATA_OFF        0x0804UL
#define PMIF_RDATA_OFF        0x0814UL
#define PMIF_VLD_CLR_OFF      0x0824UL
#define PMIF_STA_OFF          0x0828UL

// BEIF Shared EMI layout
#define BEIF_KEY_MAGIC        0x55665566UL
#define BEIF_MAGIC_TAIL       0xDEADBEEFUL
#define BEIF_H2C_OFFSET       0x0060UL
#define BEIF_BUF_SIZE         0x3FB0UL   // ((0x8000 - 0xA0) / 2) = 0x3FB0
#define BEIF_C2H_OFFSET       (BEIF_H2C_OFFSET + BEIF_BUF_SIZE + 0x20UL) // 0x4030

#define BT_MAX_PKT_SIZE       1040
#define BT_RX_QUEUE_CAP       64
#define BT_LOG_RING_SIZE      32768UL
#define BT_LOG_LINE_MAX       512UL
#define BT_HCI_LOG_LIMIT      40L

typedef struct _BT_RX_PACKET {
    UCHAR   Type;
    ULONG   Len;
    UCHAR   Data[BT_MAX_PKT_SIZE];
} BT_RX_PACKET, *PBT_RX_PACKET;

typedef struct _BT_RX_RING {
    BT_RX_PACKET Items[BT_RX_QUEUE_CAP];
    ULONG        Head;
    ULONG        Tail;
    ULONG        Count;
} BT_RX_RING;

typedef struct _BT_DEVICE_CONTEXT {
    WDFDEVICE    WdfDevice;
    WDFINTERRUPT Interrupt;
    WDFQUEUE     ReadEvtQueue;
    WDFQUEUE     ReadAclQueue;
    WDFSPINLOCK  IoLock;
    WDFSPINLOCK  TxSpinLock;

    // ACPI mapped regions
    PUCHAR       ConnSysBase;
    ULONG        ConnSysLen;
    PUCHAR       BgfBase;
    ULONG        BgfLen;

    // Extra shared SoC / EMI regions mapped via MmMapIoSpaceEx
    PUCHAR       TopCkGenBase;
    PUCHAR       InfraCfgAoBase;
    PUCHAR       GpioBase;
    PUCHAR       InfraBusProtBase;
    PUCHAR       IoCfgRtBase;
    PUCHAR       SpmBase;
    PUCHAR       SpmiBase;
    PUCHAR       BeifBase;

    BOOLEAN      RcMode;
    BOOLEAN      ConnInfraWarm;
    volatile BOOLEAN HwReady;

    // BEIF H4 stream reassembly state
    UCHAR        AsmBuf[BT_MAX_PKT_SIZE + 8];
    ULONG        AsmLen;
    ULONG        AsmExpected;

    // Buffered packets waiting for IOCTL_BTHX_READ_HCI
    BT_RX_RING   EvtRing;
    BT_RX_RING   AclRing;

    // Background RX thread
    KEVENT       RxWakeEvent;
    KEVENT       StopEvent;
    PKTHREAD     RxThread;

    // Diagnostics
    volatile LONG TxLogCount;
    volatile LONG RxLogCount;
    volatile LONG UnkIoctlLogCount;
} BT_DEVICE_CONTEXT, *PBT_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(BT_DEVICE_CONTEXT, GetBtContext);

//
// IRQL-safe ring buffer logger flushed to \SystemRoot\mt6899bt.log at PASSIVE_LEVEL
//
static KSPIN_LOCK    g_BtLogLock;
static KMUTEX        g_BtLogFileMutex;
static BOOLEAN       g_BtLogInit = FALSE;
static UCHAR         g_BtLogRing[BT_LOG_RING_SIZE];
static ULONG         g_BtLogWr = 0;
static ULONG         g_BtLogFlushed = 0;
static LARGE_INTEGER g_BtLogStartTick;
static ULONG         g_BtLogTickInc = 0;

static VOID BtLogInit(VOID) {
    if (!g_BtLogInit) {
        KeInitializeSpinLock(&g_BtLogLock);
        KeInitializeMutex(&g_BtLogFileMutex, 0);
        KeQueryTickCount(&g_BtLogStartTick);
        g_BtLogTickInc = KeQueryTimeIncrement();
        g_BtLogWr = 0;
        g_BtLogFlushed = 0;
        g_BtLogInit = TRUE;
    }
}

static VOID BtLogAppendBytes(_In_reads_bytes_(Len) const CHAR *Bytes, _In_ ULONG Len) {
    KIRQL oldIrql;
    KeAcquireSpinLock(&g_BtLogLock, &oldIrql);
    for (ULONG i = 0; i < Len; i++) {
        g_BtLogRing[g_BtLogWr] = (UCHAR)Bytes[i];
        g_BtLogWr = (g_BtLogWr + 1UL) % BT_LOG_RING_SIZE;
        if (g_BtLogWr == g_BtLogFlushed) {
            g_BtLogFlushed = (g_BtLogFlushed + 1UL) % BT_LOG_RING_SIZE;
        }
    }
    KeReleaseSpinLock(&g_BtLogLock, oldIrql);
}

static VOID BtLog(_In_z_ const CHAR *Fmt, ...) {
    if (!g_BtLogInit) return;

    CHAR line[BT_LOG_LINE_MAX];
    LARGE_INTEGER now;
    KeQueryTickCount(&now);
    LONGLONG elapsedMs = ((now.QuadPart - g_BtLogStartTick.QuadPart) * (LONGLONG)g_BtLogTickInc) / 10000LL;
    if (elapsedMs < 0) elapsedMs = 0;

    size_t hdrLen = 0;
    CHAR *p = line;
    size_t rem = sizeof(line) - 3; // reserve "\r\n\0"
    if (NT_SUCCESS(RtlStringCbPrintfExA(p, rem, &p, &rem, 0, "[+%06I64dms I=%u] ", elapsedMs, (ULONG)KeGetCurrentIrql()))) {
        va_list ap;
        va_start(ap, Fmt);
        (VOID)RtlStringCbVPrintfExA(p, rem, &p, &rem, 0, Fmt, ap);
        va_end(ap);
    }
    hdrLen = (size_t)(p - line);
    if (hdrLen > sizeof(line) - 3) hdrLen = sizeof(line) - 3;
    line[hdrLen++] = '\r';
    line[hdrLen++] = '\n';
    line[hdrLen] = '\0';

    BtLogAppendBytes(line, (ULONG)hdrLen);
}

static VOID BtLogHex(_In_z_ const CHAR *Prefix, _In_reads_bytes_(Len) const UCHAR *Data, _In_ ULONG Len) {
    CHAR hex[160];
    ULONG n = (Len > 32UL) ? 32UL : Len;
    CHAR *p = hex;
    size_t rem = sizeof(hex);
    p[0] = '\0';
    for (ULONG i = 0; i < n && rem > 4; i++) {
        if (!NT_SUCCESS(RtlStringCbPrintfExA(p, rem, &p, &rem, 0, "%02X ", Data[i]))) break;
    }
    BtLog("%s (len=%lu): %s%s", Prefix, Len, hex, (Len > 32UL) ? "..." : "");
}

static VOID BtLogFlushToFile(VOID) {
    if (!g_BtLogInit || KeGetCurrentIrql() != PASSIVE_LEVEL) return;

    KeWaitForSingleObject(&g_BtLogFileMutex, Executive, KernelMode, FALSE, NULL);

    UCHAR chunk[2048];
    ULONG totalCopied = 0;
    BOOLEAN more = TRUE;

    UNICODE_STRING path;
    RtlInitUnicodeString(&path, L"\\SystemRoot\\mt6899bt.log");
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    IO_STATUS_BLOCK iosb;
    HANDLE hFile = NULL;
    NTSTATUS st = ZwCreateFile(
        &hFile,
        FILE_APPEND_DATA | SYNCHRONIZE,
        &oa,
        &iosb,
        NULL,
        FILE_ATTRIBUTE_NORMAL,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        FILE_OPEN_IF,
        FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
        NULL,
        0
    );
    if (!NT_SUCCESS(st) || !hFile) {
        KeReleaseMutex(&g_BtLogFileMutex, FALSE);
        return;
    }

    while (more) {
        KIRQL oldIrql;
        ULONG n = 0;
        KeAcquireSpinLock(&g_BtLogLock, &oldIrql);
        while (g_BtLogFlushed != g_BtLogWr && n < sizeof(chunk)) {
            chunk[n++] = g_BtLogRing[g_BtLogFlushed];
            g_BtLogFlushed = (g_BtLogFlushed + 1UL) % BT_LOG_RING_SIZE;
        }
        more = (g_BtLogFlushed != g_BtLogWr);
        KeReleaseSpinLock(&g_BtLogLock, oldIrql);

        if (n == 0) break;
        LARGE_INTEGER byteOffset;
        byteOffset.QuadPart = -1; // FILE_WRITE_TO_END_OF_FILE
        st = ZwWriteFile(hFile, NULL, NULL, NULL, &iosb, chunk, n, &byteOffset, NULL);
        if (!NT_SUCCESS(st)) break;
        totalCopied += n;
        if (totalCopied >= BT_LOG_RING_SIZE * 2UL) break;
    }

    ZwClose(hFile);
    KeReleaseMutex(&g_BtLogFileMutex, FALSE);
}

//
// Low-level MMIO, DMA barrier & delay helpers
//
static __forceinline VOID BtDmaBarrier(VOID) {
    __asm__ __volatile__("dsb sy" ::: "memory");
}

static __forceinline ULONG RegRead32(_In_ PUCHAR Base, _In_ ULONG Offset) {
    return READ_REGISTER_ULONG((volatile ULONG *)(Base + Offset));
}

static __forceinline VOID RegWrite32(_In_ PUCHAR Base, _In_ ULONG Offset, _In_ ULONG Val) {
    WRITE_REGISTER_ULONG((volatile ULONG *)(Base + Offset), Val);
}

static __forceinline VOID RegModify32(_In_ PUCHAR Base, _In_ ULONG Offset, _In_ ULONG ClearMask, _In_ ULONG SetMask) {
    ULONG v = RegRead32(Base, Offset);
    v = (v & ~ClearMask) | SetMask;
    RegWrite32(Base, Offset, v);
}

static VOID BtDelayUs(_In_ ULONG Microseconds) {
    if (Microseconds < 1000 || KeGetCurrentIrql() > APC_LEVEL) {
        KeStallExecutionProcessor(Microseconds);
    } else {
        LARGE_INTEGER interval;
        interval.QuadPart = -(LONGLONG)Microseconds * 10LL;
        KeDelayExecutionThread(KernelMode, FALSE, &interval);
    }
}

static ULONGLONG MtkSmcCall(_In_ ULONGLONG a0, _In_ ULONGLONG a1) {
    register ULONGLONG x0 __asm__("x0") = a0;
    register ULONGLONG x1 __asm__("x1") = a1;
    register ULONGLONG x2 __asm__("x2") = 0;
    register ULONGLONG x3 __asm__("x3") = 0;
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
// SPMI PMIF-M 8-bit register read / write (Slaves: MT6363=4, MT6368=5)
//
static ULONG SpmiRead8(_In_ PUCHAR SpmiBase, _In_ UCHAR Slave, _In_ USHORT Reg) {
    if (!SpmiBase) return 0xFFFFFFFFUL;
    if ((RegRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0x0CUL) {
        RegWrite32(SpmiBase, PMIF_VLD_CLR_OFF, 1);
    }
    for (int i = 0; i < 4000; i++) {
        if ((RegRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0) break;
    }
    RegWrite32(SpmiBase, PMIF_ACC_OFF, 0xC0000000UL | ((ULONG)Slave << 24) | (ULONG)Reg);
    for (int i = 0; i < 6000; i++) {
        if ((RegRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0x0CUL) {
            ULONG val = RegRead32(SpmiBase, PMIF_RDATA_OFF) & 0xFFUL;
            RegWrite32(SpmiBase, PMIF_VLD_CLR_OFF, 1);
            for (int j = 0; j < 1000; j++) {
                if ((RegRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0) break;
            }
            return val;
        }
    }
    RegWrite32(SpmiBase, PMIF_VLD_CLR_OFF, 1);
    return 0xFFFFFFFFUL;
}

static VOID SpmiWrite8(_In_ PUCHAR SpmiBase, _In_ UCHAR Slave, _In_ USHORT Reg, _In_ UCHAR Val) {
    if (!SpmiBase) return;
    if ((RegRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0x0CUL) {
        RegWrite32(SpmiBase, PMIF_VLD_CLR_OFF, 1);
    }
    for (int i = 0; i < 4000; i++) {
        if ((RegRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0) break;
    }
    RegWrite32(SpmiBase, PMIF_WDATA_OFF, (ULONG)Val);
    RegWrite32(SpmiBase, PMIF_ACC_OFF, 0xE0000000UL | ((ULONG)Slave << 24) | (ULONG)Reg);
    for (int i = 0; i < 6000; i++) {
        ULONG st = RegRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL;
        if (st == 0) break;
        if (st == 0x0CUL) {
            RegWrite32(SpmiBase, PMIF_VLD_CLR_OFF, 1);
            break;
        }
    }
}

static VOID SpmiUpdateBits8(_In_ PUCHAR SpmiBase, _In_ UCHAR Slave, _In_ USHORT Reg, _In_ UCHAR Mask, _In_ UCHAR Val) {
    ULONG cur = SpmiRead8(SpmiBase, Slave, Reg);
    if (cur == 0xFFFFFFFFUL) return;
    UCHAR nxt = (UCHAR)(((cur & (ULONG)(UCHAR)(~Mask)) | (Val & Mask)) & 0xFFUL);
    SpmiWrite8(SpmiBase, Slave, Reg, nxt);
}

//
// ConnInfra HW Semaphore & A-Die RF SPI Master helpers
//
static BOOLEAN ConnSemaAcquire(_In_ PBT_DEVICE_CONTEXT Ctx, _In_ ULONG SemaId, _In_ ULONG Retries) {
    if (SemaId > 0x18UL) return FALSE;
    ULONG off = OFF_CONN_SEMAPHORE + 0x2000UL + (SemaId << 2);
    for (ULONG i = 0; i < Retries; i++) {
        if ((RegRead32(Ctx->ConnSysBase, off) & 1UL) != 0) {
            return TRUE;
        }
        BtDelayUs(100);
    }
    return FALSE;
}

static VOID ConnSemaRelease(_In_ PBT_DEVICE_CONTEXT Ctx, _In_ ULONG SemaId) {
    if (SemaId > 0x18UL) return;
    RegWrite32(Ctx->ConnSysBase, OFF_CONN_SEMAPHORE + 0x2200UL + (SemaId << 2), 1UL);
}

static BOOLEAN ConnSpiReadBt(_In_ PBT_DEVICE_CONTEXT Ctx, _In_ ULONG Reg, _Out_ PULONG Val) {
    // Subsys 5 (BT): bit=5, addr=0x50, read_hdr=0xB000, wdata=0x54, rdata=0x58
    ULONG busyMask = (1UL << 5);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(Ctx->ConnSysBase, OFF_CONN_RF_SPI_MST) & busyMask) == 0) break;
        BtDelayUs(50);
    }
    RegWrite32(Ctx->ConnSysBase, OFF_CONN_RF_SPI_MST + 0x50UL, 0xB000UL | (Reg & 0xFFFUL));
    RegWrite32(Ctx->ConnSysBase, OFF_CONN_RF_SPI_MST + 0x54UL, 0UL);
    BtDelayUs(10);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(Ctx->ConnSysBase, OFF_CONN_RF_SPI_MST) & busyMask) == 0) {
            *Val = RegRead32(Ctx->ConnSysBase, OFF_CONN_RF_SPI_MST + 0x58UL);
            return TRUE;
        }
        BtDelayUs(50);
    }
    *Val = 0;
    return FALSE;
}

static BOOLEAN ConnSpiWriteBt(_In_ PBT_DEVICE_CONTEXT Ctx, _In_ ULONG Reg, _In_ ULONG Val) {
    // Subsys 5 (BT): bit=5, addr=0x50, write_hdr=0xA000, wdata=0x54
    ULONG busyMask = (1UL << 5);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(Ctx->ConnSysBase, OFF_CONN_RF_SPI_MST) & busyMask) == 0) break;
        BtDelayUs(50);
    }
    RegWrite32(Ctx->ConnSysBase, OFF_CONN_RF_SPI_MST + 0x50UL, 0xA000UL | (Reg & 0xFFFUL));
    RegWrite32(Ctx->ConnSysBase, OFF_CONN_RF_SPI_MST + 0x54UL, Val);
    BtDelayUs(10);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(Ctx->ConnSysBase, OFF_CONN_RF_SPI_MST) & busyMask) == 0) {
            return TRUE;
        }
        BtDelayUs(50);
    }
    return FALSE;
}

static VOID ConnAdieTopCkEn(_In_ PBT_DEVICE_CONTEXT Ctx, _In_ BOOLEAN Enable) {
    if (Enable) {
        RegModify32(Ctx->ConnSysBase, OFF_CONN_WT_SLP + 0x120UL, 0, 1UL);
    } else {
        RegModify32(Ctx->ConnSysBase, OFF_CONN_WT_SLP + 0x120UL, 1UL, 0);
    }
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(Ctx->ConnSysBase, OFF_CONN_WT_SLP + 0x120UL) & 0x2UL) == 0) break;
        BtDelayUs(100);
    }
}

static VOID BtWakeConnInfra(_In_ PBT_DEVICE_CONTEXT Ctx) {
    RegModify32(Ctx->ConnSysBase, REG_WAKEPU_BT, 0UL, 1UL);
}

static VOID BtSleepConnInfra(_In_ PBT_DEVICE_CONTEXT Ctx) {
    RegModify32(Ctx->ConnSysBase, REG_WAKEPU_BT, 1UL, 0UL);
}

static VOID BtReadRoEmiFwVersion(VOID) {
    PHYSICAL_ADDRESS paPtr;
    paPtr.QuadPart = (LONGLONG)(BT_FW_VER_PTR_PHYS & ~0xFFFULL);
    PUCHAR mapPtr = (PUCHAR)MmMapIoSpaceEx(paPtr, 0x1000, PAGE_READONLY | PAGE_WRITECOMBINE);
    if (!mapPtr) {
        BtLog("RO-EMI FW ver ptr map failed");
        return;
    }
    ULONG verOff = *(volatile ULONG *)(mapPtr + (BT_FW_VER_PTR_PHYS & 0xFFFULL));
    MmUnmapIoSpace(mapPtr, 0x1000);
    BtLog("RO-EMI FW ver ptr @0x%I64X -> off=0x%08X", BT_FW_VER_PTR_PHYS, verOff);
    if (verOff == 0 || verOff >= CONNSYS_EMI_MAX_SIZE) {
        return;
    }
    PHYSICAL_ADDRESS paStr;
    ULONG pageOff = verOff & 0xFFFUL;
    paStr.QuadPart = (LONGLONG)(CONNSYS_EMI_BASE_PHYS + (verOff & ~0xFFFUL));
    PUCHAR mapStr = (PUCHAR)MmMapIoSpaceEx(paStr, 0x2000, PAGE_READONLY | PAGE_WRITECOMBINE);
    if (!mapStr) {
        return;
    }
    CHAR verStr[64];
    ULONG k = 0;
    for (; k < 63; k++) {
        UCHAR ch = mapStr[pageOff + k];
        if (ch == 0) break;
        verStr[k] = (ch >= 0x20 && ch < 0x7F) ? (CHAR)ch : '.';
    }
    verStr[k] = '\0';
    MmUnmapIoSpace(mapStr, 0x2000);
    BtLog("RO-EMI BT FW ver: '%s'", verStr);
}

static BOOLEAN ConnSpiModBt(_In_ PBT_DEVICE_CONTEXT Ctx, _In_ ULONG Reg, _In_ ULONG Clr, _In_ ULONG Set) {
    ULONG v = 0;
    if (!ConnSpiReadBt(Ctx, Reg, &v)) return FALSE;
    return ConnSpiWriteBt(Ctx, Reg, (v & ~Clr) | Set);
}

static ULONG BtAdieKickEfuse(_In_ PBT_DEVICE_CONTEXT Ctx, _In_ ULONG EfuseAddr, _Out_ PBOOLEAN OutValid) {
    *OutValid = FALSE;
    ULONG v = 0;
    (VOID)ConnSpiReadBt(Ctx, 0x108, &v);
    (VOID)ConnSpiWriteBt(Ctx, 0x108, v & ~0x40000000UL);
    (VOID)ConnSpiReadBt(Ctx, 0x108, &v);
    (VOID)ConnSpiWriteBt(Ctx, 0x108, (v & 0xBC00FF3FUL) | ((EfuseAddr & 0x3FFUL) << 16) | 0x40000000UL);
    for (int i = 0; i < 70; i++) {
        (VOID)ConnSpiReadBt(Ctx, 0x108, &v);
        if ((v & 0x40000000UL) == 0) break;
        BtDelayUs(100);
    }
    (VOID)ConnSpiReadBt(Ctx, 0x108, &v);
    *OutValid = ((v & 0x20000000UL) != 0);
    return v;
}

static VOID BtDumpCoredumpEmi(_In_ PBT_DEVICE_CONTEXT Ctx, _In_z_ const CHAR *Tag) {
    PHYSICAL_ADDRESS pa;

    pa.QuadPart = (LONGLONG)BT_RO_EMI_HDR_PHYS;
    PUCHAR hdr = (PUCHAR)MmMapIoSpaceEx(pa, 0x1000, PAGE_READONLY | PAGE_WRITECOMBINE);
    if (hdr) {
        volatile ULONG *dw = (volatile ULONG *)hdr;
        BtLog("ROEMI[%s] 0x88948000: %08X %08X %08X %08X %08X %08X %08X %08X",
            Tag, dw[0], dw[1], dw[2], dw[3], dw[4], dw[5], dw[6], dw[7]);
        BtLog("ROEMI[%s] 0x88948020: %08X %08X %08X %08X %08X %08X %08X %08X",
            Tag, dw[8], dw[9], dw[10], dw[11], dw[12], dw[13], dw[14], dw[15]);
        MmUnmapIoSpace(hdr, 0x1000);
    } else {
        BtLog("ROEMI[%s] map failed", Tag);
    }

    pa.QuadPart = (LONGLONG)BT_COREDUMP_EMI_PHYS;
    PUCHAR cd = (PUCHAR)MmMapIoSpaceEx(pa, 0x4000, PAGE_READONLY | PAGE_WRITECOMBINE);
    if (cd) {
        volatile ULONG *dw = (volatile ULONG *)cd;
        BtLog("CD[%s] 0x88958000: %08X %08X %08X %08X %08X %08X %08X %08X",
            Tag, dw[0], dw[1], dw[2], dw[3], dw[4], dw[5], dw[6], dw[7]);
        BtLog("CD[%s] 0x88958020: %08X %08X %08X %08X %08X %08X %08X %08X",
            Tag, dw[8], dw[9], dw[10], dw[11], dw[12], dw[13], dw[14], dw[15]);

        ULONG logged = 0;
        ULONG pos = 0;
        while (pos < 0x4000 && logged < 24) {
            while (pos < 0x4000) {
                UCHAR c = cd[pos];
                if (c >= 0x20 && c <= 0x7E) break;
                pos++;
            }
            ULONG start = pos;
            CHAR txt[121];
            ULONG len = 0;
            while (pos < 0x4000) {
                UCHAR c = cd[pos];
                if (c < 0x20 || c > 0x7E) break;
                if (len < 120) txt[len++] = (CHAR)c;
                pos++;
            }
            if ((pos - start) >= 6) {
                txt[len] = '\0';
                BtLog("CD[%s]+0x%04X: %s", Tag, start, txt);
                logged++;
            }
        }
        if (logged == 0) {
            BtLog("CD[%s] no printable ASCII strings (len>=6) in first 16 KiB", Tag);
        }
        MmUnmapIoSpace(cd, 0x4000);
    } else {
        BtLog("CD[%s] map failed", Tag);
    }

    if (Ctx->ConnSysBase) {
        PUCHAR cs = Ctx->ConnSysBase;
        BtLog("REG[%s] BUS_CR: 024=%08X 070=%08X 074=%08X 364=%08X 368=%08X 36C=%08X 370=%08X 374=%08X",
            Tag,
            RegRead32(cs, OFF_CONN_BUS_CR + 0x024UL),
            RegRead32(cs, OFF_CONN_BUS_CR + 0x070UL),
            RegRead32(cs, OFF_CONN_BUS_CR + 0x074UL),
            RegRead32(cs, OFF_CONN_BUS_CR + 0x364UL),
            RegRead32(cs, OFF_CONN_BUS_CR + 0x368UL),
            RegRead32(cs, OFF_CONN_BUS_CR + 0x36CUL),
            RegRead32(cs, OFF_CONN_BUS_CR + 0x370UL),
            RegRead32(cs, OFF_CONN_BUS_CR + 0x374UL));
        BtLog("REG[%s] BUS_CR_ON: 024=%08X 038=%08X 104=%08X 110=%08X 120=%08X | CONN_CFG: 000=%08X 050=%08X 100=%08X 114=%08X",
            Tag,
            RegRead32(cs, OFF_CONN_BUS_CR_ON + 0x024UL),
            RegRead32(cs, OFF_CONN_BUS_CR_ON + 0x038UL),
            RegRead32(cs, OFF_CONN_BUS_CR_ON + 0x104UL),
            RegRead32(cs, OFF_CONN_BUS_CR_ON + 0x110UL),
            RegRead32(cs, OFF_CONN_BUS_CR_ON + 0x120UL),
            RegRead32(cs, OFF_CONN_CFG + 0x000UL),
            RegRead32(cs, OFF_CONN_CFG + 0x050UL),
            RegRead32(cs, OFF_CONN_CFG + 0x100UL),
            RegRead32(cs, OFF_CONN_CFG + 0x114UL));
        BtLog("REG[%s] SYSRAM: 00=%08X 04=%08X 08=%08X 0C=%08X 10=%08X 34=%08X 3C=%08X 48=%08X 4C=%08X 50=%08X 54=%08X",
            Tag,
            RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x00UL),
            RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x04UL),
            RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x08UL),
            RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x0CUL),
            RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x10UL),
            RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x34UL),
            RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x3CUL),
            RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x48UL),
            RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x4CUL),
            RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x50UL),
            RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x54UL));
        BtLog("REG[%s] BEIF: 00=%08X 04=%08X 08=%08X 0C=%08X 10=%08X 14=%08X",
            Tag,
            RegRead32(cs, OFF_BEIF_REG + 0x00UL),
            RegRead32(cs, OFF_BEIF_REG + 0x04UL),
            RegRead32(cs, OFF_BEIF_REG + 0x08UL),
            RegRead32(cs, OFF_BEIF_REG + 0x0CUL),
            RegRead32(cs, OFF_BEIF_REG + 0x10UL),
            RegRead32(cs, OFF_BEIF_REG + 0x14UL));
        BtLog("REG[%s] HOST_CSR: 1A0=%08X 1A4=%08X 1A8=%08X 354=%08X 35C=%08X 360=%08X A10=%08X C00=%08X C04=%08X",
            Tag,
            RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0x1A0UL),
            RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0x1A4UL),
            RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0x1A8UL),
            RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0x354UL),
            RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0x35CUL),
            RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0x360UL),
            RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0xA10UL),
            RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0xC00UL),
            RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0xC04UL));
    }
}

//
// Cold ConnInfra init (ONLY called if SPM CONN domain is genuinely powered off)
//
static NTSTATUS BtConnInfraColdInit(_In_ PBT_DEVICE_CONTEXT Ctx) {
    PUCHAR cs = Ctx->ConnSysBase;
    BtLog("ConnInfra cold init starting (SPM CONN domain was off)");

    if (Ctx->SpmiBase) {
        SpmiUpdateBits8(Ctx->SpmiBase, 4, 0x1F2C, 0x0F, 11);
        SpmiWrite8(Ctx->SpmiBase, 4, 0x024C, 0x74);
        BtDelayUs(1000);
        SpmiWrite8(Ctx->SpmiBase, 4, 0x149B, 0x10);
        SpmiUpdateBits8(Ctx->SpmiBase, 4, 0x1B3F, 0x0F, 4);
        SpmiUpdateBits8(Ctx->SpmiBase, 4, 0x1F88, 0x0F, 5);

        SpmiUpdateBits8(Ctx->SpmiBase, 4, 0x1BD4, 0x80, 0x80);
        SpmiUpdateBits8(Ctx->SpmiBase, 4, 0x1BCD, 0x01, 0x01);
        SpmiUpdateBits8(Ctx->SpmiBase, 4, 0x1BD1, 0x04, 0x00);

        SpmiUpdateBits8(Ctx->SpmiBase, 4, 0x1D16, 0x80, 0x80);
        SpmiUpdateBits8(Ctx->SpmiBase, 4, 0x1D07, 0x01, 0x01);
        SpmiUpdateBits8(Ctx->SpmiBase, 4, 0x1D0B, 0x04, 0x00);

        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1DB1, 0x0F, 13);
        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1DB5, 0x0F, 13);
        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1E09, 0x0F, 12);

        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1CCC, 0x01, 0x00);
        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1CC6, 0x01, 0x01);
        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1CC9, 0x01, 0x00);
        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1CC0, 0x01, 0x01);

        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1CDA, 0x01, 0x00);
        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1CD4, 0x01, 0x01);
        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1CD7, 0x01, 0x00);
        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1CD5, 0x80, 0x80);
        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1CCE, 0x01, 0x01);

        SpmiUpdateBits8(Ctx->SpmiBase, 5, 0x1C23, 0x01, 0x01);
        BtDelayUs(1000);
    }

    if (Ctx->TopCkGenBase) {
        RegModify32(Ctx->TopCkGenBase, 0x1F8UL, 0, 0x00010000UL);
    }

    if (Ctx->GpioBase && Ctx->IoCfgRtBase) {
        RegModify32(Ctx->GpioBase, 0x480UL, 0x77777777UL, 0x11111111UL);
        RegModify32(Ctx->GpioBase, 0x490UL, 0x00000777UL, 0x00000111UL);
        RegModify32(Ctx->IoCfgRtBase, 0x00UL, 0x3FFF8FFFUL, 0x09248249UL);
        RegModify32(Ctx->IoCfgRtBase, 0x70UL, 0x0000000AUL, 0x00000000UL);
    }

    if (Ctx->SpmBase) {
        RegModify32(Ctx->SpmBase, 0x000UL, 0xFFFF0001UL, 0x0B160001UL); // CONSYS_GEN_POWERON_CONFIG_EN
        RegModify32(Ctx->SpmBase, 0xE04UL, 0, 0x04UL);
        for (int i = 0; i < 1000; i++) {
            if ((RegRead32(Ctx->SpmBase, 0xE04UL) & (1UL << 30)) != 0) break;
            BtDelayUs(10);
        }
        BtDelayUs(30);
        RegModify32(Ctx->SpmBase, 0xE04UL, 0, 0x08UL);
        for (int i = 0; i < 1000; i++) {
            if ((RegRead32(Ctx->SpmBase, 0xE04UL) & (1UL << 31)) != 0) break;
            BtDelayUs(10);
        }
        RegModify32(Ctx->SpmBase, 0xE04UL, 0x10UL, 0);
        RegModify32(Ctx->SpmBase, 0xE04UL, 0x02UL, 0);
        BtDelayUs(10);
        RegModify32(Ctx->SpmBase, 0xE04UL, 0, 0x01UL);
        BtDelayUs(50);

        if (Ctx->InfraBusProtBase) {
            RegWrite32(Ctx->InfraBusProtBase, 0x1C8UL, 0x00000001UL);
            for (int i = 0; i < 1000; i++) {
                if ((RegRead32(Ctx->InfraBusProtBase, 0x1CCUL) & 0x00000001UL) == 0) break;
                BtDelayUs(10);
            }
            RegWrite32(Ctx->InfraBusProtBase, 0x008UL, 0x04000000UL);
            for (int i = 0; i < 1000; i++) {
                if ((RegRead32(Ctx->InfraBusProtBase, 0x00CUL) & 0x04000000UL) == 0) break;
                BtDelayUs(10);
            }
            RegWrite32(Ctx->InfraBusProtBase, 0x1C8UL, 0x00000002UL);
            for (int i = 0; i < 1000; i++) {
                if ((RegRead32(Ctx->InfraBusProtBase, 0x1CCUL) & 0x00000002UL) == 0) break;
                BtDelayUs(10);
            }
            RegWrite32(Ctx->InfraBusProtBase, 0x008UL, 0x02000000UL);
            for (int i = 0; i < 1000; i++) {
                if ((RegRead32(Ctx->InfraBusProtBase, 0x00CUL) & 0x02000000UL) == 0) break;
                BtDelayUs(10);
            }
        }
    }

    BtWakeConnInfra(Ctx);
    BtDelayUs(200);
    BOOLEAN chipIdOk = FALSE;
    for (int i = 0; i < 20; i++) {
        if (RegRead32(cs, OFF_CONN_CFG) == 0x02050403UL) {
            chipIdOk = TRUE;
            break;
        }
        BtDelayUs(1500);
    }
    if (!chipIdOk) {
        BtLog("Cold init FAIL: chipId=0x%08X", RegRead32(cs, OFF_CONN_CFG));
        return STATUS_DEVICE_NOT_READY;
    }

    (VOID)MtkSmcCall(0xC2000534ULL, 0x46ULL);
    RegModify32(cs, OFF_CONN_BUS_CR_ON + 0x120UL, 0, 0x3UL);

    RegWrite32(cs, OFF_CONN_RGU_ON + 0x50UL, 0UL);
    RegWrite32(cs, OFF_CONN_RGU_ON + 0x54UL, 3UL);
    RegWrite32(cs, OFF_CONN_RGU_ON + 0x70UL, 0UL);
    RegWrite32(cs, OFF_CONN_RGU_ON + 0x74UL, 1UL);
    RegModify32(cs, OFF_CONN_RGU_ON + 0x00UL, 0xFFFF0040UL, 0x494E0000UL);

    RegModify32(cs, OFF_CONN_WT_SLP + 0x70UL, 0x0FFF0FFFUL, 0x0AF40A04UL);
    RegModify32(cs, OFF_CONN_WT_SLP + 0x74UL, 0x0FFF0FFFUL, 0x00A00090UL);
    RegModify32(cs, OFF_CONN_WT_SLP + 0x78UL, 0x0FFF0FFFUL, 0x009C008CUL);
    RegModify32(cs, OFF_CONN_WT_SLP + 0x7CUL, 0x00000FFFUL, 0x00000A08UL);
    RegModify32(cs, OFF_CONN_WT_SLP + 0x80UL, 0x00000FFFUL, 0x00000094UL);
    RegModify32(cs, OFF_CONN_WT_SLP + 0x84UL, 0x00000FFFUL, 0x00000A00UL);
    RegModify32(cs, OFF_CONN_WT_SLP + 0x88UL, 0x0FFF0FFFUL, 0x0AFC0A0CUL);
    RegModify32(cs, OFF_CONN_WT_SLP + 0x8CUL, 0x00000FFFUL, 0x000000F0UL);
    RegModify32(cs, OFF_CONN_WT_SLP + 0x90UL, 0x00000FFFUL, 0x000000F4UL);
    RegModify32(cs, OFF_CONN_WT_SLP + 0x94UL, 0x00000FFFUL, 0x000000FCUL);
    RegModify32(cs, OFF_CONN_WT_SLP + 0x98UL, 0x00000FFFUL, 0x000000F8UL);

    RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x3CUL, 2UL);
    if (Ctx->GpioBase) {
        RegModify32(Ctx->GpioBase, 0x480UL, 0x00700000UL, 0);
        RegModify32(Ctx->GpioBase, 0x160UL, 0, 0x20UL);
        RegModify32(Ctx->GpioBase, 0x060UL, 0, 0x20UL);
    }
    ConnAdieTopCkEn(Ctx, TRUE);
    RegModify32(cs, OFF_CONN_CFG_ON + 0x10UL, 0, 1UL);

    ULONG adieId = 0x66378A00UL;
    if (ConnSemaAcquire(Ctx, SEMA_RFSPI_ID, 1000)) {
        ULONG idVal = 0;
        if (ConnSpiReadBt(Ctx, 0x2C, &idVal) && ((idVal & 0xFFFF0000UL) == 0x66370000UL)) {
            adieId = idVal;
        }
        ConnSemaRelease(Ctx, SEMA_RFSPI_ID);
    }
    RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x00UL, adieId);

    if (ConnSemaAcquire(Ctx, SEMA_RFSPI_ID, 1000)) {
        ULONG ef0 = 0, ef1 = 0, ef2 = 0, ef3 = 0;
        ULONG ef4 = 0, ef5 = 0, ef6 = 0, ef7 = 0;
        BOOLEAN valid0 = FALSE, valid1 = FALSE;
        (VOID)ConnSpiWriteBt(Ctx, 0x64, 0x7700UL);
        (VOID)ConnSpiWriteBt(Ctx, 0xBC, 0x0021UL);
        RegModify32(cs, OFF_CONN_RF_SPI_MST + 0x0CUL, 0x8100UL, 0);
        RegWrite32(cs, OFF_CONN_THERM_CTL + 0x18UL, 0x50305A00UL);

        // Bank 0 (addr 0x000) -> SYSRAM_SW_CR + 0x04..0x10
        (VOID)BtAdieKickEfuse(Ctx, 0x000, &valid0);
        if (valid0) {
            (VOID)ConnSpiReadBt(Ctx, 0x130, &ef0);
            (VOID)ConnSpiReadBt(Ctx, 0x134, &ef1);
            (VOID)ConnSpiReadBt(Ctx, 0x138, &ef2);
            (VOID)ConnSpiReadBt(Ctx, 0x13C, &ef3);
        }
        RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x04UL, ef0);
        RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x08UL, ef1);
        RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x0CUL, ef2);
        RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x10UL, ef3);

        // Thermal cal (matches mt6899_wifi_hw.h)
        if (valid0) {
            if ((ef1 & (1UL << 7)) != 0) {
                (VOID)ConnSpiModBt(Ctx, 0x34, (0xFUL << 12), ((ef1 >> 3) & 0xFUL) << 12);
                (VOID)ConnSpiModBt(Ctx, 0x38, (0x7UL << 23), (ef1 & 0x7UL) << 23);
            }
            if ((ef1 & (1UL << 15)) != 0) {
                (VOID)ConnSpiModBt(Ctx, 0x38, (0x3UL << 26), ((ef1 >> 13) & 0x3UL) << 26);
            }
        }

        // Bank 1 (addr 0x1D0) -> SYSRAM_SW_CR + 0x48..0x54
        (VOID)BtAdieKickEfuse(Ctx, 0x1D0, &valid1);
        if (valid1) {
            (VOID)ConnSpiReadBt(Ctx, 0x130, &ef4);
            (VOID)ConnSpiReadBt(Ctx, 0x134, &ef5);
            (VOID)ConnSpiReadBt(Ctx, 0x138, &ef6);
            (VOID)ConnSpiReadBt(Ctx, 0x13C, &ef7);
        }
        RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x48UL, ef4);
        RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x4CUL, ef5);
        RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x50UL, ef6);
        RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x54UL, ef7);

        (VOID)ConnSpiWriteBt(Ctx, 0x380, 0x000E8002UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x390, 0x000E8002UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x384, 0x00002008UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x394, 0x00002008UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x358, 0x000F000BUL);
        (VOID)ConnSpiWriteBt(Ctx, 0xDF8, 0x000C000CUL);
        (VOID)ConnSpiWriteBt(Ctx, 0x304, 0x00020003UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x308, 0x0001000BUL);
        (VOID)ConnSpiWriteBt(Ctx, 0x430, 0x00010004UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x438, 0x00020003UL);
        (VOID)ConnSpiWriteBt(Ctx, 0xFFC, 0x00150008UL);
        (VOID)ConnSpiWriteBt(Ctx, 0xB04, 0x88000000UL);
        (VOID)ConnSpiWriteBt(Ctx, 0xB08, 0x00000000UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x070, 0x00000005UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x160, 0x00000035UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x00C, 0xA6AAAA44UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x344, 0x0000E008UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x374, 0x0000E008UL);
        (VOID)ConnSpiWriteBt(Ctx, 0x754, 0x000E440AUL);
        (VOID)ConnSpiWriteBt(Ctx, 0x758, 0x000E401AUL);
        ConnSemaRelease(Ctx, SEMA_RFSPI_ID);
        BtLog("Cold A-die eFuses B0(v=%u): %08X %08X %08X %08X | B1(v=%u): %08X %08X %08X %08X",
            valid0 ? 1 : 0, ef0, ef1, ef2, ef3,
            valid1 ? 1 : 0, ef4, ef5, ef6, ef7);
    }
    ConnAdieTopCkEn(Ctx, FALSE);
    if (Ctx->GpioBase) {
        RegModify32(Ctx->GpioBase, 0x480UL, 0x00700000UL, 0x00100000UL);
    }

    // WT_SLP sleep mode 3 (MT6637 E2, matches mt6899_wifi_hw.h)
    RegModify32(cs, OFF_CONN_WT_SLP + 0x04UL, 0x1FUL, 0x07UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x10UL, 0x0000A03CUL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x14UL, 0x0000A03CUL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x18UL, 0x0000AB00UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x1CUL, 0x0000AB00UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x20UL, 0x0000AB00UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x24UL, 0x0000A0C8UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x28UL, 0x0000AA00UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x30UL, 0x00000000UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x34UL, 0x00000000UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x38UL, 0xC0000000UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x3CUL, 0xF8000000UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x40UL, 0xFC000000UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x44UL, 0x00000000UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x48UL, 0xFFFFFFFFUL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x50UL, 0x57400000UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x54UL, 0x57400000UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x58UL, 0x00000000UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x5CUL, 0x00000000UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x60UL, 0xC4000000UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x64UL, 0x00000001UL);
    RegWrite32(cs, OFF_CONN_WT_SLP + 0x68UL, 0xFFFFFFFFUL);

    if (ConnSemaAcquire(Ctx, SEMA_RFSPI_ID, 1000)) {
        (VOID)ConnSpiWriteBt(Ctx, 0x070, 0x80000000UL);
        ConnSemaRelease(Ctx, SEMA_RFSPI_ID);
    }
    RegModify32(cs, OFF_CONN_AFE_CTL + 0x00UL, 0, 1UL);
    BtDelayUs(60);
    RegModify32(cs, OFF_CONN_AFE_CTL + 0x00UL, 1UL, 0);
    RegModify32(cs, OFF_CONN_AFE_CTL + 0x08UL, 0, 0x00200000UL);
    BtDelayUs(60);
    RegModify32(cs, OFF_CONN_AFE_CTL + 0x08UL, 0, 0x00100000UL);
    BtDelayUs(60);
    RegModify32(cs, OFF_CONN_AFE_CTL + 0x00UL, 0, 0x00380000UL);
    BtDelayUs(600);
    RegModify32(cs, OFF_CONN_AFE_CTL + 0x00UL, 0x00380000UL, 0);
    RegModify32(cs, OFF_CONN_AFE_CTL + 0x08UL, 0x00300000UL, 0);
    if (ConnSemaAcquire(Ctx, SEMA_RFSPI_ID, 1000)) {
        (VOID)ConnSpiWriteBt(Ctx, 0x070, 0x00000005UL);
        ConnSemaRelease(Ctx, SEMA_RFSPI_ID);
    }

    RegModify32(cs, OFF_CONN_AFE_CTL + 0xF4UL, 0x7FFF7FFFUL, 0x03140521UL);
    RegModify32(cs, OFF_CONN_AFE_CTL + 0x04UL, 0x000300CFUL, 0x00030047UL);
    RegModify32(cs, OFF_CONN_AFE_CTL + 0x0CUL, 0x00078000UL, (0x0DUL << 15));

    RegModify32(cs, REG_CFG_ON_PWRCTRL0, 0x000FF000UL, 0x000D1000UL);
    if (Ctx->RcMode) {
        RegWrite32(cs, OFF_CONN_CFG_ON + 0x354UL, 0x02080706UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x350UL, 0x8000UL, 0);
        RegWrite32(cs, OFF_CONN_CFG_ON + 0x364UL, 0x02080706UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x360UL, 0x8000UL, 0);
        RegWrite32(cs, OFF_CONN_CFG_ON + 0x374UL, 0x02080706UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x370UL, 0x8000UL, 0);
        RegWrite32(cs, OFF_CONN_CFG_ON + 0x384UL, 0x02080706UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x380UL, 0x8000UL, 0);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x388UL, 0, 0x4000UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x394UL, 0xFFUL, 6UL);
        RegWrite32(cs, OFF_CONN_CFG_ON + 0x390UL, 0x07080001UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x388UL, 0x100UL, 0);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x348UL, 0, 8UL);
        BtDelayUs(30);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x348UL, 0, 7UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x340UL, 0, 0x70UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x348UL, 0, 0x100000UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x340UL, 0x80000001UL, 0);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x300UL, 0x00FFFFFFUL, 0x00080706UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x304UL, 0x00010000UL, 0);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x340UL, 0, 0x40000000UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x348UL, 0, 0xF0UL);
    } else {
        RegModify32(cs, OFF_CONN_CFG_ON + 0x340UL, 0x80UL, 0);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x300UL, 0x00FFFFFFUL, 0x00080706UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x304UL, 0x00010000UL, 0);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x388UL, 0, 0x4000UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x394UL, 0xFFUL, 6UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x390UL, 0xFFFF0000UL, 0x07080000UL);
        RegModify32(cs, OFF_CONN_CFG_ON + 0x388UL, 0x100UL, 0);
    }

    RegModify32(cs, OFF_CONN_RGU_ON + 0x20UL, 0xFFFF0040UL, 0x42540000UL);
    RegModify32(cs, OFF_CONN_RGU_ON + 0x10UL, 0xFFFF0040UL, 0x57460000UL);
    RegModify32(cs, OFF_CONN_CFG + 0x100UL, 0, 0x40000UL);
    RegModify32(cs, OFF_CONN_CFG + 0x100UL, 0x00007FF0UL, 0x00003FF0UL);
    RegModify32(cs, OFF_CONN_CFG + 0x100UL, 0, 0x8000UL);
    RegModify32(cs, OFF_CONN_BUS_CR_ON + 0x110UL, 0, 0x14000UL);
    RegModify32(cs, OFF_CONN_BUS_CR_ON + 0x104UL, 0, 0x14000UL);
    RegModify32(cs, OFF_CONN_BUS_CR + 0x374UL, 0, 0x0C63UL);
    RegModify32(cs, OFF_CONN_BUS_CR + 0x24UL, (0xFFUL << 3), (0x4DUL << 3));
    RegModify32(cs, OFF_CONN_BUS_CR + 0x24UL, 0, 1UL);
    RegModify32(cs, OFF_CONN_BUS_CR_ON + 0x38UL, (0xFFUL << 3), (0x31UL << 3));
    RegModify32(cs, OFF_CONN_BUS_CR_ON + 0x38UL, 0, 1UL);
    RegModify32(cs, OFF_CONN_BUS_CR_ON + 0x24UL, (0xFFUL << 3), (0x93UL << 3));
    RegModify32(cs, OFF_CONN_BUS_CR_ON + 0x24UL, 0, 1UL);

    RegModify32(cs, OFF_CONN_OFF_DBG_AO + 0x00UL, 0, 0x200UL);
    RegModify32(cs, OFF_CONN_OFF_DBG_AO + 0x00UL, 0xFFFF0000UL, 0x11DF0000UL);
    RegModify32(cs, OFF_CONN_OFF_DBG_AO + 0x00UL, 0, 0x1CUL);
    RegModify32(cs, OFF_CONN_OFF_DBG_AO + 0x00UL, 0x200UL, 0);

    RegModify32(cs, OFF_CONN_CLKGEN_TOP + 0x00UL, 0, 1UL);
    RegModify32(cs, OFF_CONN_CLKGEN_TOP + 0x04UL, 0, 1UL);
    RegModify32(cs, OFF_CONN_CLKGEN_TOP + 0x08UL, 0, 1UL);
    RegModify32(cs, OFF_CONN_CLKGEN_TOP + 0x0CUL, 0, 1UL);
    RegModify32(cs, OFF_CONN_CLKGEN_TOP + 0x38UL, 0x80UL, 0x50UL);
    RegModify32(cs, OFF_CONN_RF_SPI_MST + 0x320UL, 0x3000UL, 0x1FFUL);
    RegModify32(cs, OFF_CONN_HOST_CSR_TOP + 0x380UL, 0, 0x80000001UL);
    RegWrite32(cs, OFF_CONN_CLKGEN_TOP + 0x64UL, 0xFFFFFFFFUL);
    RegModify32(cs, OFF_CONN_CLKGEN_TOP + 0x74UL, 0, 0xFFFFUL);
    RegModify32(cs, OFF_CONN_CLKGEN_TOP + 0x50UL, 1UL, 0);
    RegWrite32(cs, OFF_CONN_CFG + 0x50UL, 0x18050200UL);

    for (ULONG i = 0; i < 1024; i++) {
        RegWrite32(cs, OFF_CONN_SYSRAM + (i * 4UL), g_CmdbtDwnValueAryMt6899[i]);
    }
    RegModify32(cs, REG_CFG_ON_PWRCTRL0, 0, 0x41UL);
    RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x3CUL, 2UL);
    BtWakeConnInfra(Ctx);
    BtLog("ConnInfra cold init complete (adieId=0x%08X)", adieId);
    return STATUS_SUCCESS;
}

//
// Idempotent warm check: NEVER cold-reset ConnInfra when Wi-Fi already owns it!
//
static NTSTATUS BtEnsureConnInfraReady(_In_ PBT_DEVICE_CONTEXT Ctx) {
    PUCHAR cs = Ctx->ConnSysBase;
    ULONG spmE04 = Ctx->SpmBase ? RegRead32(Ctx->SpmBase, 0xE04UL) : 0UL;
    BOOLEAN spmOn = ((spmE04 & 0xC0000000UL) == 0xC0000000UL);
    BtLog("SPM E04=0x%08X spmOn=%u RcMode=%u", spmE04, spmOn ? 1 : 0, Ctx->RcMode ? 1 : 0);

    if (!spmOn) {
        return BtConnInfraColdInit(Ctx);
    }

    BtWakeConnInfra(Ctx);
    BtDelayUs(200);

    ULONG chipId = 0;
    for (int i = 0; i < 20; i++) {
        chipId = RegRead32(cs, OFF_CONN_CFG);
        if (chipId == 0x02050403UL) break;
        BtDelayUs(1000);
    }

    ULONG pwrRdy = 0;
    for (int i = 0; i < 20; i++) {
        pwrRdy = RegRead32(cs, REG_CFG_ON_PWRCTRL1);
        if ((pwrRdy & (1UL << 16)) != 0) break;
        BtDelayUs(500);
    }
    ULONG pwrCtrl0 = RegRead32(cs, REG_CFG_ON_PWRCTRL0);
    ULONG sysramAdieId = RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x00UL);
    ULONG sysramCoClk = RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x3CUL);
    ULONG radioSta = RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x34UL);

    BOOLEAN fullyInit =
        (chipId == 0x02050403UL) &&
        ((pwrRdy & (1UL << 16)) != 0) &&
        ((pwrCtrl0 & 0x000FF041UL) == 0x000D1041UL) &&
        ((sysramAdieId & 0xFFFF0000UL) == 0x66370000UL) &&
        (sysramCoClk == 1UL || sysramCoClk == 2UL);

    BtLog("ConnInfra warm-check: chipId=0x%08X pwrCtrl0=0x%08X pwrCtrl1=0x%08X adieId=0x%08X coClk=0x%08X radioSta=0x%08X fullyInit=%u",
        chipId, pwrCtrl0, pwrRdy, sysramAdieId, sysramCoClk, radioSta, fullyInit ? 1 : 0);

    if (!fullyInit) {
        // SPM CONN domain is already up (likely owned by Wi-Fi) — refuse to clobber it!
        BtLog("ERROR: SPM CONN is on but ConnInfra warm check failed; refusing cold reset to protect Wi-Fi");
        BtSleepConnInfra(Ctx);
        return STATUS_DEVICE_NOT_READY;
    }

    // Match mt6899_wifi_hw.h warm path (idempotent and safe while Wi-Fi is running)
    ULONG emiCtl0 = RegRead32(cs, OFF_CONN_CFG + 0x100UL);
    if ((emiCtl0 & 0x48000UL) != 0x48000UL) {
        RegModify32(cs, OFF_CONN_CFG + 0x100UL, 0, 0x40000UL);
        RegModify32(cs, OFF_CONN_CFG + 0x100UL, 0x00007FF0UL, 0x00003FF0UL);
        RegModify32(cs, OFF_CONN_CFG + 0x100UL, 0, 0x8000UL);
        BtLog("EMI_CTL_0 patched (warm) 0x%08X -> 0x%08X", emiCtl0, RegRead32(cs, OFF_CONN_CFG + 0x100UL));
    }
    RegModify32(cs, OFF_CONN_BUS_CR_ON + 0x120UL, 0, 0x3UL);
    RegModify32(cs, OFF_CONN_BUS_CR_ON + 0x104UL, 0, 0x14000UL);
    RegModify32(cs, OFF_CONN_BUS_CR_ON + 0x110UL, 0, 0x14000UL);

    Ctx->ConnInfraWarm = TRUE;
    BtLog("ConnInfra warm path active (skipping PMIC/SPM/GPIO/A-die/AFE/PLL/CMDBT/WFSYS init)");
    return STATUS_SUCCESS;
}

//
// Enable MT6637 BT XO_BUF (0xB18 = 7) under sema 12 (DO NOT touch 0xB04/0xB08!)
// and set CONNDRV_TYPE_BT (BIT0) in SYSRAM_SW_CR + 0x34 under sema 23.
//
static NTSTATUS BtEnableXoBufAndStatus(_In_ PBT_DEVICE_CONTEXT Ctx) {
    PUCHAR cs = Ctx->ConnSysBase;

    ConnAdieTopCkEn(Ctx, TRUE);
    if (!ConnSemaAcquire(Ctx, SEMA_RFSPI_ID, 2000)) {
        ConnAdieTopCkEn(Ctx, FALSE);
        BtLog("ERROR: failed to acquire HW sema %lu for A-die 0xB18", SEMA_RFSPI_ID);
        return STATUS_DEVICE_BUSY;
    }

    ULONG b18Old = 0, b18New = 0, b04 = 0, b08 = 0;
    BOOLEAN rdOld = ConnSpiReadBt(Ctx, 0xB18, &b18Old);
    BOOLEAN wrOk = ConnSpiWriteBt(Ctx, 0xB18, 0x00000007UL);
    BOOLEAN rdNew = ConnSpiReadBt(Ctx, 0xB18, &b18New);
    (VOID)ConnSpiReadBt(Ctx, 0xB04, &b04);
    (VOID)ConnSpiReadBt(Ctx, 0xB08, &b08);
    ConnSemaRelease(Ctx, SEMA_RFSPI_ID);
    ConnAdieTopCkEn(Ctx, FALSE);

    BtLog("MT6637 BT XO_BUF 0xB18: 0x%08X (rd=%u) -> wr=%u -> 0x%08X (rd=%u) [0xB04=0x%08X 0xB08=0x%08X untouched]",
        b18Old, rdOld ? 1 : 0, wrOk ? 1 : 0, b18New, rdNew ? 1 : 0, b04, b08);

    if (!wrOk) {
        return STATUS_IO_DEVICE_ERROR;
    }

    if (!ConnSemaAcquire(Ctx, SEMA_SW_CR_ID, 2000)) {
        BtLog("ERROR: failed to acquire HW sema %lu for SYSRAM_SW_CR+0x34", SEMA_SW_CR_ID);
        return STATUS_DEVICE_BUSY;
    }
    ULONG oldSta = RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x34UL);
    ULONG newSta = oldSta | SYSRAM_RADIO_BT_BIT;
    RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x34UL, newSta);
    ConnSemaRelease(Ctx, SEMA_SW_CR_ID);

    BtLog("SYSRAM_SW_CR+0x34: 0x%08X -> 0x%08X (BT=BIT0)", oldSta, newSta);
    return STATUS_SUCCESS;
}

//
// BGFSYS-only warm power-off (matches bgfsys_power_off; NEVER touches PMIC/ConnInfra/WFSYS!)
//
static VOID BtBgfPowerOff(_In_ PBT_DEVICE_CONTEXT Ctx) {
    PUCHAR cs = Ctx->ConnSysBase;
    if (!cs) return;

    BtLog("BtBgfPowerOff enter (rgu20=0x%08X rgu124=0x%08X csrA10=0x%08X)",
        RegRead32(cs, OFF_CONN_RGU_ON + 0x20UL),
        RegRead32(cs, OFF_CONN_RGU_ON + 0x124UL),
        RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0xA10UL));

    // Stock bgfsys_power_off: pulse 0x1883401C bit 8 before asserting sleep protects
    {
        PHYSICAL_ADDRESS paOff;
        paOff.QuadPart = (LONGLONG)BGF_POWER_OFF_CR_PHYS;
        PUCHAR pOffCr = (PUCHAR)MmMapIoSpaceEx(paOff, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
        if (pOffCr) {
            RegModify32(pOffCr, 0x1CUL, 0UL, 0x100UL);
            BtDelayUs(20);
            RegModify32(pOffCr, 0x1CUL, 0x100UL, 0UL);
            MmUnmapIoSpace(pOffCr, 0x1000);
        }
    }

    // Assert sleep protects (+0x460 then +0x450)
    RegModify32(cs, OFF_CONN_CFG_ON + 0x460UL, 0UL, 0x01UL);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(cs, OFF_CONN_CFG_ON + 0x464UL) & 0x00800000UL) != 0) break;
        BtDelayUs(200);
    }
    RegModify32(cs, OFF_CONN_CFG_ON + 0x460UL, 0UL, 0x10UL);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(cs, OFF_CONN_CFG_ON + 0x464UL) & 0x00400000UL) != 0) break;
        BtDelayUs(200);
    }
    RegModify32(cs, OFF_CONN_CFG_ON + 0x450UL, 0UL, 0x01UL);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(cs, OFF_CONN_CFG_ON + 0x454UL) & 0x00800000UL) != 0) break;
        BtDelayUs(200);
    }
    RegModify32(cs, OFF_CONN_CFG_ON + 0x450UL, 0UL, 0x10UL);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(cs, OFF_CONN_CFG_ON + 0x454UL) & 0x00400000UL) != 0) break;
        BtDelayUs(200);
    }

    // Power off BGFSYS & hold BGF CPU reset
    RegModify32(cs, OFF_CONN_RGU_ON + 0x20UL, 0xFFFF0080UL, 0x42540000UL);
    RegModify32(cs, OFF_CONN_RGU_ON + 0x124UL, 1UL, 0UL);

    // Release BT-owned semaphores (0x18071200..0x1807125C |= 1) & pulse CONN_RGU_ON+0x15C 0->1
    for (ULONG i = 0; i < 24UL; i++) {
        RegModify32(cs, OFF_CONN_SEMAPHORE + 0x1200UL + (i * 4UL), 0UL, 1UL);
    }
    RegModify32(cs, OFF_CONN_RGU_ON + 0x15CUL, 1UL, 0UL);
    BtDelayUs(10);
    RegModify32(cs, OFF_CONN_RGU_ON + 0x15CUL, 0UL, 1UL);

    // Clear BT status BIT0 in SYSRAM_SW_CR + 0x34 under HW sema 23
    if (ConnSemaAcquire(Ctx, SEMA_SW_CR_ID, 1000)) {
        ULONG oldSta = RegRead32(cs, OFF_CONN_SYSRAM_SW_CR + 0x34UL);
        ULONG newSta = oldSta & ~SYSRAM_RADIO_BT_BIT;
        RegWrite32(cs, OFF_CONN_SYSRAM_SW_CR + 0x34UL, newSta);
        ConnSemaRelease(Ctx, SEMA_SW_CR_ID);
        BtLog("SYSRAM_SW_CR+0x34 cleared BT: 0x%08X -> 0x%08X", oldSta, newSta);
    }

    // Clear WAKEPU_BT (dedicated BT wakeup bit only)
    BtSleepConnInfra(Ctx);
    BtLog("BtBgfPowerOff done");
}

//
// BGFSYS Power-On (matches btmtk_set_power_on with corrected registers)
//
static NTSTATUS BtBgfPowerOn(_In_ PBT_DEVICE_CONTEXT Ctx) {
    PUCHAR cs = Ctx->ConnSysBase;

    ULONG rgu20Before = RegRead32(cs, OFF_CONN_RGU_ON + 0x20UL);
    ULONG csrA10Before = RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0xA10UL);
    if ((rgu20Before & 0x80UL) != 0 || (csrA10Before & 0xC0000UL) == 0x40000UL) {
        BtLog("BGFSYS already powered on (rgu20=0x%08X csrA10=0x%08X); warm-cycling first", rgu20Before, csrA10Before);
        BtBgfPowerOff(Ctx);
        BtDelayUs(2000);
        BtWakeConnInfra(Ctx);
        BtDelayUs(500);
    }

    NTSTATUS st = BtEnableXoBufAndStatus(Ctx);
    if (!NT_SUCCESS(st)) {
        return st;
    }

    if (Ctx->InfraCfgAoBase) {
        RegWrite32(Ctx->InfraCfgAoBase, 0xBF0UL, 0xFF000000UL);
    }

    RegModify32(cs, OFF_CONN_RGU_ON + 0x124UL, 1UL, 0UL);
    RegModify32(cs, OFF_CONN_RGU_ON + 0x020UL, 0xFFFF0000UL, 0x42540080UL);

    BOOLEAN pwrOk = FALSE;
    ULONG csrA10 = 0;
    for (int i = 0; i < 100; i++) {
        csrA10 = RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0xA10UL);
        if ((csrA10 & 0xC0000UL) == 0x40000UL) {
            pwrOk = TRUE;
            break;
        }
        BtDelayUs(500);
    }
    if (!pwrOk) {
        BtLog("ERROR: BGFSYS pwr ack timeout csrA10=0x%08X", csrA10);
        return STATUS_DEVICE_NOT_READY;
    }

    RegModify32(cs, OFF_CONN_CFG_ON + 0x208UL, 0UL, 1UL);

    pwrOk = FALSE;
    ULONG rgu424 = 0;
    for (int i = 0; i < 100; i++) {
        rgu424 = RegRead32(cs, OFF_CONN_RGU_ON + 0x424UL);
        if ((rgu424 & 0x01000000UL) != 0) {
            pwrOk = TRUE;
            break;
        }
        BtDelayUs(500);
    }
    if (!pwrOk) {
        BtLog("ERROR: RGU+0x424 bit24 timeout val=0x%08X", rgu424);
        return STATUS_DEVICE_NOT_READY;
    }

    pwrOk = FALSE;
    for (int i = 0; i < 100; i++) {
        rgu424 = RegRead32(cs, OFF_CONN_RGU_ON + 0x424UL);
        if ((rgu424 & 0x00000001UL) != 0) {
            pwrOk = TRUE;
            break;
        }
        BtDelayUs(500);
    }
    if (!pwrOk) {
        BtLog("ERROR: RGU+0x424 bit0 timeout val=0x%08X", rgu424);
        return STATUS_DEVICE_NOT_READY;
    }

    // Sleep protect disable (conn2bt RX/TX, bt2conn RX/TX)
    RegModify32(cs, OFF_CONN_CFG_ON + 0x450UL, 0x10UL, 0UL);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(cs, OFF_CONN_CFG_ON + 0x454UL) & 0x00400000UL) == 0) break;
        BtDelayUs(500);
    }
    RegModify32(cs, OFF_CONN_CFG_ON + 0x450UL, 0x01UL, 0UL);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(cs, OFF_CONN_CFG_ON + 0x454UL) & 0x00800000UL) == 0) break;
        BtDelayUs(500);
    }
    RegModify32(cs, OFF_CONN_CFG_ON + 0x460UL, 0x10UL, 0UL);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(cs, OFF_CONN_CFG_ON + 0x464UL) & 0x00400000UL) == 0) break;
        BtDelayUs(500);
    }
    RegModify32(cs, OFF_CONN_CFG_ON + 0x460UL, 0x01UL, 0UL);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(cs, OFF_CONN_CFG_ON + 0x464UL) & 0x00800000UL) == 0) break;
        BtDelayUs(500);
    }
    BtDelayUs(400);

    // Check BGFSYS Version ID == 0x020A0000
    ULONG bgfVer = RegRead32(Ctx->BgfBase, OFF_BGF_CFG_ON);
    BtLog("BGF_CFG_ON=0x%08X (expect 0x020A0000) slp454=0x%08X slp464=0x%08X",
        bgfVer, RegRead32(cs, OFF_CONN_CFG_ON + 0x454UL), RegRead32(cs, OFF_CONN_CFG_ON + 0x464UL));
    if (bgfVer != 0x020A0000UL) {
        return STATUS_DEVICE_NOT_READY;
    }

    // Release MCU & configure BGFSYS bus/CSR
    RegModify32(Ctx->BgfBase, OFF_BGF_CFG + 0x100UL, 0x80000000UL, 0UL);
    RegWrite32(Ctx->BgfBase, OFF_BGF_CFG + 0x104UL, 0x0304UL);
    RegModify32(Ctx->BgfBase, OFF_BGF_BUS_CTL + 0x0284UL, 0x000F0000UL, 0x00080000UL);
    RegModify32(Ctx->BgfBase, OFF_BGF_CFG_ON + 0x100UL, 0UL, 0x04UL);

    RegModify32(cs, OFF_CONN_HOST_CSR_TOP + 0xC04UL, 0x003FFFFFUL, 0x00300001UL);
    for (int i = 0; i < 100; i++) {
        if ((RegRead32(cs, OFF_CONN_HOST_CSR_TOP + 0xC00UL) & 0x8000UL) != 0) break;
        BtDelayUs(500);
    }

    // FIX #5: Clear BT host-own & mailbox in CONN_HOST_CSR_TOP (+0x34/+0x3C), NOT OFF_BEIF_REG!
    RegWrite32(cs, REG_BT_IRQ_STA_CLR, 1UL);
    RegWrite32(cs, REG_BT_MAILBOX_CLR, 1UL);
    RegWrite32(cs, OFF_CCIF_BGF2AP_SWIRQ + 0x14UL, 0xFFUL);

    ULONG preBeifSta = RegRead32(cs, OFF_BEIF_REG + 0x10UL);
    BtLog("Pre-reset BEIF_STA(0x1803F010)=0x%08X (clearing bits 0..3)", preBeifSta);
    RegWrite32(cs, OFF_BEIF_REG + 0x14UL, 0x0FUL);

    // Release BGF CPU reset
    RegModify32(cs, OFF_CONN_RGU_ON + 0x124UL, 0UL, 1UL);
    RegModify32(cs, OFF_CONN_HOST_CSR_TOP + 0xC04UL, 0x003FFFFFUL, 0UL);

    // FIX #4: Write EMI magic ready to OFF_CONN_DBG_CTL + 0x0A04 (0x18023A04), NOT +0x3A04 (Wi-Fi DMASHDL)!
    RegWrite32(cs, REG_BT_DBG_MAGIC, 0xC0010D2AUL);

    // Poll MCU ready pattern (0x1D1E) in BGF_CFG + 0x16C (up to 200 x 5ms = 1000ms)
    BOOLEAN mcuReady = FALSE;
    ULONG readyVal = 0;
    int readyIter = 0;
    for (; readyIter < 200; readyIter++) {
        readyVal = RegRead32(Ctx->BgfBase, OFF_BGF_CFG + 0x16CUL);
        if (readyVal == 0x1D1EUL) {
            mcuReady = TRUE;
            break;
        }
        BtDelayUs(5000);
    }
    ULONG btPc = RegRead32(cs, REG_BT_DBG_PC);
    if (!mcuReady) {
        BtLog("ERROR: BGF_CFG+0x16C timeout val=0x%08X (expect 0x1D1E) btPC(0x18023A00)=0x%08X dbgMagic=0x%08X",
            readyVal, btPc, RegRead32(cs, REG_BT_DBG_MAGIC));
        return STATUS_DEVICE_NOT_READY;
    }

    // FIX #5: ACK bit 0 then bit 1 in OFF_BEIF_REG + 0x14 (0x1803F014), NOT OFF_CCIF_BGF2AP_SWIRQ!
    RegModify32(cs, OFF_BEIF_REG + 0x14UL, 0UL, 1UL);
    BtDelayUs(10);
    RegModify32(cs, OFF_BEIF_REG + 0x14UL, 0UL, 2UL);

    BtLog("BGFSYS ready! 0x1D1E at iter=%d (~%dms) btPC=0x%08X beifSta=0x%08X lpCtl=0x%08X",
        readyIter, readyIter * 5, btPc,
        RegRead32(cs, OFF_BEIF_REG + 0x10UL),
        RegRead32(cs, REG_BT_LPCTL));
    return STATUS_SUCCESS;
}

//
// FIX #6: BT DRV_OWN handshake (btmtk_tx_thread: 0x18060030 = 2, poll (val & 4) == 0, 0x18060034 = 1)
//
static NTSTATUS BtAcquireDriverOwn(_In_ PBT_DEVICE_CONTEXT Ctx) {
    PUCHAR cs = Ctx->ConnSysBase;
    ULONG before = RegRead32(cs, REG_BT_LPCTL);
    RegWrite32(cs, REG_BT_LPCTL, 2UL);

    for (int i = 0; i < 2000; i++) {
        ULONG val = RegRead32(cs, REG_BT_LPCTL);
        if ((val & 0x04UL) == 0) {
            RegWrite32(cs, REG_BT_IRQ_STA_CLR, 1UL);
            BtLog("DRV_OWN acquired (before=0x%08X after=0x%08X iter=%d)", before, val, i);
            return STATUS_SUCCESS;
        }
        if (((i + 1) & 0x0F) == 0) {
            RegWrite32(cs, REG_BT_LPCTL, 2UL);
        }
        BtDelayUs(500);
    }

    ULONG failVal = RegRead32(cs, REG_BT_LPCTL);
    BtLog("ERROR: DRV_OWN timeout (before=0x%08X last=0x%08X)", before, failVal);
    return STATUS_IO_TIMEOUT;
}

//
// BEIF Shared EMI Ring Buffer Transport (0x889A0000, Normal-NC / PAGE_WRITECOMBINE)
//
static VOID BtBeifReset(_In_ PBT_DEVICE_CONTEXT Ctx) {
    PUCHAR b = Ctx->BeifBase;
    RegWrite32(b, 0x00UL, BEIF_KEY_MAGIC);
    RegWrite32(b, 0x04UL, 0UL);
    RegWrite32(b, 0x08UL, 0x20UL);
    RegWrite32(b, 0x0CUL, 0x40UL);
    RegWrite32(b, 0x10UL, BEIF_H2C_OFFSET);
    RegWrite32(b, 0x14UL, BEIF_BUF_SIZE);
    RegWrite32(b, 0x18UL, BEIF_C2H_OFFSET);
    RegWrite32(b, 0x1CUL, BEIF_BUF_SIZE);

    RegWrite32(b, 0x20UL, 0UL); // h2c write_idx
    RegWrite32(b, 0x24UL, 0UL); // c2h read_idx
    RegWrite32(b, 0x3CUL, BEIF_MAGIC_TAIL);
    RtlZeroMemory(b + BEIF_H2C_OFFSET, BEIF_BUF_SIZE);
    for (ULONG i = 0; i < 8; i++) {
        RegWrite32(b, BEIF_H2C_OFFSET + BEIF_BUF_SIZE + i * 4UL, BEIF_MAGIC_TAIL);
    }

    RegWrite32(b, 0x40UL, 0UL); // c2h write_idx
    RegWrite32(b, 0x44UL, 0UL); // h2c read_idx
    RegWrite32(b, 0x5CUL, BEIF_MAGIC_TAIL);
    RtlZeroMemory(b + BEIF_C2H_OFFSET, BEIF_BUF_SIZE);
    for (ULONG i = 0; i < 8; i++) {
        RegWrite32(b, BEIF_C2H_OFFSET + BEIF_BUF_SIZE + i * 4UL, BEIF_MAGIC_TAIL);
    }
    BtDmaBarrier();
    BtLog("BEIF reset OK @0x%I64X len=0x%X (H2C=0x%X C2H=0x%X size=0x%X)",
        BEIF_EMI_PHYS, BEIF_EMI_LEN, BEIF_H2C_OFFSET, BEIF_C2H_OFFSET, BEIF_BUF_SIZE);
}

static VOID BtDumpFailureState(_In_ PBT_DEVICE_CONTEXT Ctx, _In_z_ const CHAR *Reason) {
    BtLog("=== FAILURE DUMP: %s ===", Reason);
    if (Ctx->ConnSysBase) {
        BtLog("  LP_CTL(0x18060030)=0x%08X BEIF_STA(0x1803F010)=0x%08X BT_PC(0x18023A00)=0x%08X WAKEPU_BT=0x%08X",
            RegRead32(Ctx->ConnSysBase, REG_BT_LPCTL),
            RegRead32(Ctx->ConnSysBase, OFF_BEIF_REG + 0x10UL),
            RegRead32(Ctx->ConnSysBase, REG_BT_DBG_PC),
            RegRead32(Ctx->ConnSysBase, REG_WAKEPU_BT));
    }
    if (Ctx->BgfBase) {
        BtLog("  BGF_CFG+0x16C=0x%08X BGF_CFG_ON=0x%08X",
            RegRead32(Ctx->BgfBase, OFF_BGF_CFG + 0x16CUL),
            RegRead32(Ctx->BgfBase, OFF_BGF_CFG_ON));
    }
    if (Ctx->BeifBase) {
        PUCHAR b = Ctx->BeifBase;
        BtLog("  BEIF hdr: 00=%08X 04=%08X 08=%08X 0C=%08X 10=%08X 14=%08X 18=%08X 1C=%08X",
            RegRead32(b, 0x00), RegRead32(b, 0x04), RegRead32(b, 0x08), RegRead32(b, 0x0C),
            RegRead32(b, 0x10), RegRead32(b, 0x14), RegRead32(b, 0x18), RegRead32(b, 0x1C));
        BtLog("  BEIF idx: h2c_wr(20)=%08X c2h_rd(24)=%08X c2h_wr(40)=%08X h2c_rd(44)=%08X tail2=%08X tail4=%08X",
            RegRead32(b, 0x20), RegRead32(b, 0x24), RegRead32(b, 0x40), RegRead32(b, 0x44),
            RegRead32(b, 0x3C), RegRead32(b, 0x5C));
    }
    BtDumpCoredumpEmi(Ctx, "FAIL");
}

static VOID BtBeifDoorbell(_In_ PBT_DEVICE_CONTEXT Ctx) {
    BtDmaBarrier();
    RegWrite32(Ctx->ConnSysBase, OFF_BEIF_REG + 0x0CUL, 3UL);
}

// FIX #10: IRQL-safe WDFSPINLOCK + KeStallExecutionProcessor(50) outside lock (no WaitLock / Delay at DISPATCH!)
static NTSTATUS BtBeifSendData(
    _In_ PBT_DEVICE_CONTEXT Ctx,
    _In_reads_bytes_(Len) const UCHAR *Data,
    _In_ ULONG Len
) {
    if (!Ctx->BeifBase || !Ctx->ConnSysBase || !Data || Len == 0 || Len >= BEIF_BUF_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }

    PUCHAR b = Ctx->BeifBase;
    for (int retry = 0; retry < 200; retry++) {
        WdfSpinLockAcquire(Ctx->TxSpinLock);
        ULONG wr = RegRead32(b, 0x20UL);
        ULONG rd = RegRead32(b, 0x44UL);
        if (wr >= BEIF_BUF_SIZE || rd >= BEIF_BUF_SIZE) {
            WdfSpinLockRelease(Ctx->TxSpinLock);
            BtLog("ERROR: corrupt BEIF H2C indices wr=%lu rd=%lu", wr, rd);
            return STATUS_DATA_ERROR;
        }
        ULONG freeBytes = (rd > wr) ? (rd - wr - 1UL) : (BEIF_BUF_SIZE - wr + rd - 1UL);
        if (freeBytes >= Len) {
            ULONG tailSpace = BEIF_BUF_SIZE - wr;
            if (Len <= tailSpace) {
                RtlCopyMemory(b + BEIF_H2C_OFFSET + wr, Data, Len);
                wr = (wr + Len) % BEIF_BUF_SIZE;
            } else {
                RtlCopyMemory(b + BEIF_H2C_OFFSET + wr, Data, tailSpace);
                RtlCopyMemory(b + BEIF_H2C_OFFSET, Data + tailSpace, Len - tailSpace);
                wr = Len - tailSpace;
            }
            BtDmaBarrier();
            RegWrite32(b, 0x20UL, wr);
            BtBeifDoorbell(Ctx);
            WdfSpinLockRelease(Ctx->TxSpinLock);
            return STATUS_SUCCESS;
        }
        WdfSpinLockRelease(Ctx->TxSpinLock);
        KeStallExecutionProcessor(50);
    }

    return STATUS_DEVICE_BUSY;
}

static VOID BtPushRxPacket(_Inout_ BT_RX_RING *Ring, _In_ UCHAR Type, _In_reads_bytes_(Len) const UCHAR *Data, _In_ ULONG Len) {
    if (Len > BT_MAX_PKT_SIZE) return;
    if (Ring->Count >= BT_RX_QUEUE_CAP) {
        Ring->Head = (Ring->Head + 1) % BT_RX_QUEUE_CAP;
        Ring->Count--;
    }
    PBT_RX_PACKET dst = &Ring->Items[Ring->Tail];
    dst->Type = Type;
    dst->Len = Len;
    RtlCopyMemory(dst->Data, Data, Len);
    Ring->Tail = (Ring->Tail + 1) % BT_RX_QUEUE_CAP;
    Ring->Count++;
}

static BOOLEAN BtPopRxPacket(_Inout_ BT_RX_RING *Ring, _Out_ PBT_RX_PACKET OutPkt) {
    if (Ring->Count == 0) return FALSE;
    *OutPkt = Ring->Items[Ring->Head];
    Ring->Head = (Ring->Head + 1) % BT_RX_QUEUE_CAP;
    Ring->Count--;
    return TRUE;
}

static BOOLEAN BtCompleteReadRequest(
    _In_ WDFREQUEST Request,
    _In_ UCHAR Type,
    _In_reads_bytes_(Len) const UCHAR *Data,
    _In_ ULONG Len
) {
    PIRP irp = WdfRequestWdmGetIrp(Request);
    PIO_STACK_LOCATION irpSp = IoGetCurrentIrpStackLocation(irp);
    ULONG outLen = irpSp->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG needed = FIELD_OFFSET(BTHX_HCI_READ_WRITE_CONTEXT, Data) + Len;

    if (!irp->UserBuffer || outLen < needed) {
        WdfRequestCompleteWithInformation(Request, STATUS_BUFFER_TOO_SMALL, needed);
        return TRUE;
    }

    PBTHX_HCI_READ_WRITE_CONTEXT ctxOut = (PBTHX_HCI_READ_WRITE_CONTEXT)irp->UserBuffer;
    ctxOut->DataLen = Len;
    ctxOut->Type = Type;
    RtlCopyMemory(ctxOut->Data, Data, Len);
    WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, needed);
    return TRUE;
}

static VOID BtDispatchH4Packet(_In_ PBT_DEVICE_CONTEXT Ctx, _In_ UCHAR H4Type, _In_reads_bytes_(PayloadLen) const UCHAR *Payload, _In_ ULONG PayloadLen) {
    LONG rxIdx = InterlockedIncrement(&Ctx->RxLogCount);
    if (rxIdx <= BT_HCI_LOG_LIMIT) {
        CHAR pfx[32];
        (VOID)RtlStringCbPrintfA(pfx, sizeof(pfx), "HCI RX[%ld] type=%u", rxIdx, (ULONG)H4Type);
        BtLogHex(pfx, Payload, PayloadLen);
    }

    // Ignore proprietary MediaTek WMT 0xE4 events and ISO (0x05) packets during normal Windows HCI traffic
    if (H4Type == HciPacketEvent && PayloadLen >= 1 && Payload[0] == 0xE4U) {
        return;
    }
    if (H4Type == 0x05U) {
        return;
    }

    WDFQUEUE targetQ = (H4Type == HciPacketEvent) ? Ctx->ReadEvtQueue :
                       (H4Type == HciPacketAclData) ? Ctx->ReadAclQueue : NULL;
    if (!targetQ) return;

    WDFREQUEST pendingReq = NULL;
    WdfSpinLockAcquire(Ctx->IoLock);
    NTSTATUS st = WdfIoQueueRetrieveNextRequest(targetQ, &pendingReq);
    if (!NT_SUCCESS(st) || !pendingReq) {
        BT_RX_RING *ring = (H4Type == HciPacketEvent) ? &Ctx->EvtRing : &Ctx->AclRing;
        BtPushRxPacket(ring, H4Type, Payload, PayloadLen);
        WdfSpinLockRelease(Ctx->IoLock);
        return;
    }
    WdfSpinLockRelease(Ctx->IoLock);

    BtCompleteReadRequest(pendingReq, H4Type, Payload, PayloadLen);
}

static VOID BtFeedH4Stream(_In_ PBT_DEVICE_CONTEXT Ctx, _In_reads_bytes_(ChunkLen) const UCHAR *Chunk, _In_ ULONG ChunkLen) {
    for (ULONG i = 0; i < ChunkLen; i++) {
        if (Ctx->AsmLen >= sizeof(Ctx->AsmBuf)) {
            Ctx->AsmLen = 0;
            Ctx->AsmExpected = 0;
        }
        Ctx->AsmBuf[Ctx->AsmLen++] = Chunk[i];

        if (Ctx->AsmLen == 1) {
            UCHAR tp = Ctx->AsmBuf[0];
            if (tp == 0x04U) {
                Ctx->AsmExpected = 3; // H4 + EvtCode + ParamLen
            } else if (tp == 0x02U) {
                Ctx->AsmExpected = 5; // H4 + Handle(2) + DataLen(2)
            } else if (tp == 0x03U) {
                Ctx->AsmExpected = 4; // H4 + Handle(2) + DataLen(1)
            } else if (tp == 0x05U) {
                Ctx->AsmExpected = 5; // H4 ISO + Handle/Flags(2) + DataLen(2)
            } else {
                Ctx->AsmLen = 0;
                Ctx->AsmExpected = 0;
            }
        } else if (Ctx->AsmLen == Ctx->AsmExpected) {
            UCHAR tp = Ctx->AsmBuf[0];
            if (tp == 0x04U && Ctx->AsmExpected == 3) {
                Ctx->AsmExpected = 3UL + (ULONG)Ctx->AsmBuf[2];
            } else if (tp == 0x02U && Ctx->AsmExpected == 5) {
                ULONG dlen = (ULONG)Ctx->AsmBuf[3] | ((ULONG)Ctx->AsmBuf[4] << 8);
                Ctx->AsmExpected = 5UL + dlen;
            } else if (tp == 0x03U && Ctx->AsmExpected == 4) {
                Ctx->AsmExpected = 4UL + (ULONG)Ctx->AsmBuf[3];
            } else if (tp == 0x05U && Ctx->AsmExpected == 5) {
                ULONG dlen = ((ULONG)Ctx->AsmBuf[3] | ((ULONG)Ctx->AsmBuf[4] << 8)) & 0x3FFFUL;
                Ctx->AsmExpected = 5UL + dlen;
            }
            if (Ctx->AsmExpected > sizeof(Ctx->AsmBuf)) {
                Ctx->AsmLen = 0;
                Ctx->AsmExpected = 0;
                continue;
            }
            if (Ctx->AsmLen == Ctx->AsmExpected) {
                BtDispatchH4Packet(Ctx, tp, &Ctx->AsmBuf[1], Ctx->AsmLen - 1);
                Ctx->AsmLen = 0;
                Ctx->AsmExpected = 0;
            }
        }
    }
}

static ULONG BtDrainBeifC2h(_In_ PBT_DEVICE_CONTEXT Ctx, _In_ BOOLEAN RawInitMode, _Out_writes_opt_(MaxInitOut) PUCHAR InitOut, _In_ ULONG MaxInitOut) {
    PUCHAR b = Ctx->BeifBase;
    ULONG rd = RegRead32(b, 0x24UL);
    ULONG wr = RegRead32(b, 0x40UL);
    if (rd >= BEIF_BUF_SIZE || wr >= BEIF_BUF_SIZE) {
        BtLog("ERROR: corrupt BEIF C2H indices rd=%lu wr=%lu", rd, wr);
        return 0;
    }
    ULONG total = 0;
    UCHAR scratch[512];

    for (int iter = 0; iter < 16 && rd != wr; iter++) {
        BtDmaBarrier();
        ULONG chunk = (wr > rd) ? (wr - rd) : (BEIF_BUF_SIZE - rd);
        if (chunk > sizeof(scratch)) chunk = sizeof(scratch);

        RtlCopyMemory(scratch, b + BEIF_C2H_OFFSET + rd, chunk);
        BtDmaBarrier();
        rd = (rd + chunk) % BEIF_BUF_SIZE;
        RegWrite32(b, 0x24UL, rd);

        if (RawInitMode && InitOut) {
            if (total < MaxInitOut) {
                ULONG cp = min(chunk, MaxInitOut - total);
                if (cp > 0) RtlCopyMemory(InitOut + total, scratch, cp);
            }
        } else if (!RawInitMode) {
            BtFeedH4Stream(Ctx, scratch, chunk);
        }
        total += chunk;
        wr = RegRead32(b, 0x40UL);
        if (wr >= BEIF_BUF_SIZE) break;
    }
    return total;
}

static VOID BtAckBeifIrq(_In_ PBT_DEVICE_CONTEXT Ctx) {
    ULONG stReg = RegRead32(Ctx->ConnSysBase, OFF_BEIF_REG + 0x10UL);
    if (stReg != 0 && stReg != 0xDEADFEEDUL && stReg != 0xFFFFFFFFUL) {
        ULONG ack = stReg & 0x0FUL;
        if (ack != 0) {
            RegWrite32(Ctx->ConnSysBase, OFF_BEIF_REG + 0x14UL, ack);
        }
    }
}

static NTSTATUS BtSendWmtPowerCmd(_In_ PBT_DEVICE_CONTEXT Ctx, _In_ BOOLEAN PowerOn) {
    UCHAR cmd[10] = {
        0x01, 0x6F, 0xFC, 0x06, 0x01, 0x06, 0x02, 0x00, 0x00, PowerOn ? 0x01 : 0x00
    };
    int maxAttempts = PowerOn ? 20 : 2;
    for (int attempt = 0; attempt < maxAttempts; attempt++) {
        BtLog("WMT_POWER_%s TX attempt %d", PowerOn ? "ON" : "OFF", attempt + 1);
        NTSTATUS st = BtBeifSendData(Ctx, cmd, sizeof(cmd));
        if (!NT_SUCCESS(st)) {
            BtLog("WMT_POWER_%s TX failed: 0x%08X", PowerOn ? "ON" : "OFF", st);
            return st;
        }

        UCHAR rsp[128] = {0};
        ULONG rspLen = 0;
        for (int waitMs = 0; waitMs < (PowerOn ? 200 : 60); waitMs++) {
            BtAckBeifIrq(Ctx);
            ULONG got = BtDrainBeifC2h(Ctx, TRUE, rsp + rspLen, sizeof(rsp) - rspLen);
            rspLen += got;
            if (got > 0) {
                BtLogHex(PowerOn ? "WMT_POWER_ON RX" : "WMT_POWER_OFF RX", rsp, rspLen);
            }
            for (ULONG pos = 0; pos + 7 <= rspLen; pos++) {
                if (rsp[pos] == 0x04 && rsp[pos + 1] == 0xE4) {
                    UCHAR plen = rsp[pos + 2];
                    if (pos + 3UL + plen <= rspLen && plen >= 4) {
                        UCHAR status = rsp[pos + 6];
                        BtLog("WMT_POWER_%s event status=0x%02X", PowerOn ? "ON" : "OFF", status);
                        if (status == 0x00) {
                            return STATUS_SUCCESS;
                        }
                        if (status == 0x02 && PowerOn) {
                            goto next_attempt;
                        }
                        return STATUS_DEVICE_DATA_ERROR;
                    }
                }
            }
            BtDelayUs(5000);
        }
next_attempt:
        BtDelayUs(50000);
    }
    return STATUS_IO_TIMEOUT;
}

static NTSTATUS BtRawSendWaitCmdComplete(
    _In_ PBT_DEVICE_CONTEXT Ctx,
    _In_reads_bytes_(CmdLen) const UCHAR *Cmd,
    _In_ ULONG CmdLen,
    _In_ USHORT ExpectedOpcode,
    _Out_writes_bytes_(MaxEvt) PUCHAR OutEvt,
    _In_ ULONG MaxEvt,
    _Out_ PULONG OutEvtLen,
    _In_z_ const CHAR *Label
) {
    *OutEvtLen = 0;
    BtLogHex(Label, Cmd, CmdLen);
    NTSTATUS st = BtBeifSendData(Ctx, Cmd, CmdLen);
    if (!NT_SUCCESS(st)) {
        BtLog("%s TX failed: 0x%08X", Label, st);
        return st;
    }

    UCHAR buf[256] = {0};
    ULONG len = 0;
    for (int iter = 0; iter < 200; iter++) {
        BtAckBeifIrq(Ctx);
        if (len < sizeof(buf)) {
            ULONG got = BtDrainBeifC2h(Ctx, TRUE, buf + len, sizeof(buf) - len);
            len += got;
        }
        ULONG pos = 0;
        while (pos < len) {
            if (buf[pos] != 0x04U) {
                pos++;
                continue;
            }
            if (pos + 3 > len) break;
            ULONG pktLen = 3UL + (ULONG)buf[pos + 2];
            if (pos + pktLen > len) break;
            if (buf[pos + 1] == 0x0EU && pktLen >= 7) {
                USHORT op = (USHORT)buf[pos + 4] | ((USHORT)buf[pos + 5] << 8);
                if (op == ExpectedOpcode) {
                    ULONG cp = min(pktLen, MaxEvt);
                    RtlCopyMemory(OutEvt, buf + pos, cp);
                    *OutEvtLen = cp;
                    BtLogHex("  -> CC", OutEvt, cp);
                    return STATUS_SUCCESS;
                }
            } else {
                BtLogHex("  -> skip evt", buf + pos, pktLen);
            }
            pos += pktLen;
        }
        BtDelayUs(5000);
    }

    if (len > 0) BtLogHex("  -> timeout leftover", buf, len);
    BtLog("ERROR: %s timeout waiting for CC 0x%04X", Label, ExpectedOpcode);
    return STATUS_IO_TIMEOUT;
}

static NTSTATUS BtInitHciCheck(_In_ PBT_DEVICE_CONTEXT Ctx) {
    static const UCHAR kHciReset[4] = { 0x01, 0x03, 0x0C, 0x00 };
    static const UCHAR kReadBdAddr[4] = { 0x01, 0x09, 0x10, 0x00 };
    static const UCHAR kSetBdAddr[10] = { 0x01, 0x1A, 0xFC, 0x06, 0x36, 0xF2, 0x32, 0xB7, 0xAF, 0x3C };
    UCHAR evt[64];
    ULONG evtLen = 0;

    NTSTATUS st = BtRawSendWaitCmdComplete(Ctx, kHciReset, sizeof(kHciReset), 0x0C03, evt, sizeof(evt), &evtLen, "INIT HCI_Reset");
    if (!NT_SUCCESS(st) || evtLen < 7 || evt[6] != 0x00) {
        BtLog("ERROR: HCI_Reset failed st=0x%08X evtLen=%lu status=0x%02X", st, evtLen, (evtLen >= 7) ? evt[6] : 0xFF);
        return NT_SUCCESS(st) ? STATUS_DEVICE_DATA_ERROR : st;
    }

    st = BtRawSendWaitCmdComplete(Ctx, kReadBdAddr, sizeof(kReadBdAddr), 0x1009, evt, sizeof(evt), &evtLen, "INIT HCI_Read_BD_ADDR");
    if (!NT_SUCCESS(st) || evtLen < 13 || evt[6] != 0x00) {
        BtLog("ERROR: HCI_Read_BD_ADDR failed st=0x%08X evtLen=%lu status=0x%02X", st, evtLen, (evtLen >= 7) ? evt[6] : 0xFF);
        return NT_SUCCESS(st) ? STATUS_DEVICE_DATA_ERROR : st;
    }

    BOOLEAN isZeroAddr = (evt[7] | evt[8] | evt[9] | evt[10] | evt[11] | evt[12]) == 0;
    BOOLEAN isMtkDummyAddr = (evt[12] == 0x00 && evt[11] == 0x00 && evt[10] == 0x46 && evt[9] == 0x67);
    BtLog("Controller BD_ADDR: %02X:%02X:%02X:%02X:%02X:%02X (zero=%u mtkDummy=%u)",
        evt[12], evt[11], evt[10], evt[9], evt[8], evt[7], isZeroAddr ? 1 : 0, isMtkDummyAddr ? 1 : 0);

    if (isZeroAddr || isMtkDummyAddr) {
        st = BtRawSendWaitCmdComplete(Ctx, kSetBdAddr, sizeof(kSetBdAddr), 0xFC1A, evt, sizeof(evt), &evtLen, "INIT Set_BD_ADDR");
        if (!NT_SUCCESS(st) || evtLen < 7 || evt[6] != 0x00) {
            BtLog("WARNING: Set_BD_ADDR failed st=0x%08X evtLen=%lu status=0x%02X", st, evtLen, (evtLen >= 7) ? evt[6] : 0xFF);
        } else {
            BtLog("Programmed fallback BD_ADDR: 3C:AF:B7:32:F2:36");
        }
    }
    return STATUS_SUCCESS;
}

//
// FIX #7: DIRQL-safe ISR + DPC (NO KeSetEvent at DIRQL!)
//
static BOOLEAN BtEvtIsr(_In_ WDFINTERRUPT Interrupt, _In_ ULONG MessageID) {
    UNREFERENCED_PARAMETER(MessageID);
    PBT_DEVICE_CONTEXT ctx = GetBtContext(WdfInterruptGetDevice(Interrupt));
    if (!ctx->ConnSysBase || !ctx->HwReady) {
        return FALSE;
    }
    ULONG st = RegRead32(ctx->ConnSysBase, OFF_BEIF_REG + 0x10UL);
    if (st == 0 || st == 0xDEADFEEDUL || st == 0xFFFFFFFFUL) {
        return FALSE;
    }
    ULONG ack = st & 0x0FUL;
    if (ack == 0) {
        return FALSE;
    }
    RegWrite32(ctx->ConnSysBase, OFF_BEIF_REG + 0x14UL, ack);
    WdfInterruptQueueDpcForIsr(Interrupt);
    return TRUE;
}

static VOID BtEvtDpc(_In_ WDFINTERRUPT Interrupt, _In_ WDFOBJECT AssociatedObject) {
    UNREFERENCED_PARAMETER(AssociatedObject);
    PBT_DEVICE_CONTEXT ctx = GetBtContext(WdfInterruptGetDevice(Interrupt));
    KeSetEvent(&ctx->RxWakeEvent, IO_NO_INCREMENT, FALSE);
}

static VOID BtRxWorker(_In_ PVOID StartContext) {
    PBT_DEVICE_CONTEXT ctx = (PBT_DEVICE_CONTEXT)StartContext;
    PVOID waitObjs[2] = { &ctx->StopEvent, &ctx->RxWakeEvent };
    LARGE_INTEGER interval;
    interval.QuadPart = -20000LL; // 2 ms fallback poll + instant DPC wakeup
    ULONG tick = 0;

    while (TRUE) {
        NTSTATUS waitSt = KeWaitForMultipleObjects(
            2, waitObjs, WaitAny, Executive, KernelMode, FALSE, &interval, NULL
        );
        if (waitSt == STATUS_WAIT_0) {
            break;
        }

        if (ctx->ConnSysBase) {
            BtAckBeifIrq(ctx);
        }
        if (ctx->HwReady && ctx->BeifBase) {
            (VOID)BtDrainBeifC2h(ctx, FALSE, NULL, 0);
        }
        if (((++tick) & 0x1F) == 0 && g_BtLogFlushed != g_BtLogWr) {
            BtLogFlushToFile();
        }
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

//
// Windows BTHX LowerFilter IOCTL Dispatch (METHOD_NEITHER)
//
static VOID BtEvtIoDeviceControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    WDFDEVICE device = WdfIoQueueGetDevice(Queue);
    PBT_DEVICE_CONTEXT ctx = GetBtContext(device);
    PIRP irp = WdfRequestWdmGetIrp(Request);
    PIO_STACK_LOCATION irpSp = IoGetCurrentIrpStackLocation(irp);
    ULONG inLen = irpSp->Parameters.DeviceIoControl.InputBufferLength;
    ULONG outLen = irpSp->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID inBuf = irpSp->Parameters.DeviceIoControl.Type3InputBuffer;
    PVOID outBuf = irp->UserBuffer;

    switch (IoControlCode) {
    case IOCTL_BTHX_GET_VERSION: {
        BtLog("IOCTL_BTHX_GET_VERSION outLen=%lu", outLen);
        if (!outBuf || outLen < sizeof(BTHX_VERSION)) {
            WdfRequestCompleteWithInformation(Request, STATUS_BUFFER_TOO_SMALL, sizeof(BTHX_VERSION));
            return;
        }
        ((PBTHX_VERSION)outBuf)->Version = BTHX_DDI_VERSION_1;
        WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(BTHX_VERSION));
        return;
    }

    case IOCTL_BTHX_SET_VERSION: {
        if (!inBuf || inLen < sizeof(BTHX_VERSION)) {
            WdfRequestComplete(Request, STATUS_INVALID_PARAMETER);
            return;
        }
        PBTHX_VERSION ver = (PBTHX_VERSION)inBuf;
        BtLog("IOCTL_BTHX_SET_VERSION ver=0x%08X", ver->Version);
        if (ver->Version != BTHX_DDI_VERSION_1) {
            WdfRequestComplete(Request, STATUS_NOT_SUPPORTED);
            return;
        }
        WdfRequestComplete(Request, STATUS_SUCCESS);
        return;
    }

    case IOCTL_BTHX_QUERY_CAPABILITIES: {
        BtLog("IOCTL_BTHX_QUERY_CAPABILITIES outLen=%lu", outLen);
        if (!outBuf || outLen < sizeof(BTHX_CAPABILITIES)) {
            WdfRequestCompleteWithInformation(Request, STATUS_BUFFER_TOO_SMALL, sizeof(BTHX_CAPABILITIES));
            return;
        }
        PBTHX_CAPABILITIES caps = (PBTHX_CAPABILITIES)outBuf;
        RtlZeroMemory(caps, sizeof(*caps));
        caps->MaxAclTransferInSize = 1024;
        caps->ScoSupport = ScoSupportHCIBypass;
        caps->MaxScoChannels = 1;
        caps->IsDeviceIdleCapable = FALSE;
        caps->IsDeviceWakeCapable = FALSE;
        WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(BTHX_CAPABILITIES));
        return;
    }

    case IOCTL_BTHX_WRITE_HCI: {
        if (!inBuf || inLen < FIELD_OFFSET(BTHX_HCI_READ_WRITE_CONTEXT, Data)) {
            WdfRequestComplete(Request, STATUS_INVALID_PARAMETER);
            return;
        }
        // FIX #9: BthMini requires outBuf >= sizeof(ULONG), Information == 4, AND *(PULONG)outBuf == hciLen!
        if (!outBuf || outLen < sizeof(ULONG)) {
            WdfRequestCompleteWithInformation(Request, STATUS_BUFFER_TOO_SMALL, sizeof(ULONG));
            return;
        }
        PBTHX_HCI_READ_WRITE_CONTEXT wrCtx = (PBTHX_HCI_READ_WRITE_CONTEXT)inBuf;
        ULONG hciLen = wrCtx->DataLen;
        if (hciLen == 0 || hciLen > BT_MAX_PKT_SIZE ||
            inLen < FIELD_OFFSET(BTHX_HCI_READ_WRITE_CONTEXT, Data) + hciLen) {
            WdfRequestComplete(Request, STATUS_INVALID_PARAMETER);
            return;
        }

        UCHAR txFrame[BT_MAX_PKT_SIZE + 1];
        txFrame[0] = wrCtx->Type;
        RtlCopyMemory(&txFrame[1], wrCtx->Data, hciLen);

        LONG txIdx = InterlockedIncrement(&ctx->TxLogCount);
        if (txIdx <= BT_HCI_LOG_LIMIT) {
            CHAR pfx[32];
            (VOID)RtlStringCbPrintfA(pfx, sizeof(pfx), "HCI TX[%ld] type=%u", txIdx, (ULONG)wrCtx->Type);
            BtLogHex(pfx, wrCtx->Data, hciLen);
        }

        NTSTATUS st = BtBeifSendData(ctx, txFrame, hciLen + 1);
        ULONG info = 0;
        if (NT_SUCCESS(st)) {
            *(PULONG)outBuf = hciLen; // NOT hciLen + 1!
            info = sizeof(ULONG);
        }
        WdfRequestCompleteWithInformation(Request, st, info);
        return;
    }

    case IOCTL_BTHX_READ_HCI: {
        if (!inBuf || inLen < sizeof(ULONG)) {
            WdfRequestComplete(Request, STATUS_INVALID_PARAMETER);
            return;
        }
        ULONG pktType = *(PULONG)inBuf;
        BT_RX_RING *ring = (pktType == HciPacketEvent) ? &ctx->EvtRing :
                           (pktType == HciPacketAclData) ? &ctx->AclRing : NULL;
        WDFQUEUE q = (pktType == HciPacketEvent) ? ctx->ReadEvtQueue :
                     (pktType == HciPacketAclData) ? ctx->ReadAclQueue : NULL;
        if (!ring || !q) {
            WdfRequestComplete(Request, STATUS_INVALID_PARAMETER);
            return;
        }

        BT_RX_PACKET pkt;
        BOOLEAN havePkt = FALSE;
        WdfSpinLockAcquire(ctx->IoLock);
        havePkt = BtPopRxPacket(ring, &pkt);
        if (!havePkt) {
            NTSTATUS fwdSt = WdfRequestForwardToIoQueue(Request, q);
            WdfSpinLockRelease(ctx->IoLock);
            if (!NT_SUCCESS(fwdSt)) {
                WdfRequestComplete(Request, fwdSt);
            }
            return;
        }
        WdfSpinLockRelease(ctx->IoLock);

        BtCompleteReadRequest(Request, pkt.Type, pkt.Data, pkt.Len);
        return;
    }

    default: {
        LONG cnt = InterlockedIncrement(&ctx->UnkIoctlLogCount);
        if (cnt <= 20) {
            BtLog("Forward unknown IOCTL 0x%08X inLen=%lu outLen=%lu", IoControlCode, inLen, outLen);
        }
        WDF_REQUEST_SEND_OPTIONS opts;
        WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_SEND_AND_FORGET);
        if (!WdfRequestSend(Request, WdfDeviceGetIoTarget(device), &opts)) {
            WdfRequestComplete(Request, WdfRequestGetStatus(Request));
        }
        return;
    }
    }
}

//
// WDF PnP Hardware Bring-Up / Teardown
//
static PUCHAR MapExtraPhys(_In_ ULONGLONG Phys, _In_ ULONG Size, _In_ ULONG Protect) {
    PHYSICAL_ADDRESS pa;
    pa.QuadPart = (LONGLONG)Phys;
    return (PUCHAR)MmMapIoSpaceEx(pa, Size, Protect);
}

static VOID UnmapAll(_In_ PBT_DEVICE_CONTEXT Ctx) {
    if (Ctx->ConnSysBase)      { MmUnmapIoSpace(Ctx->ConnSysBase, Ctx->ConnSysLen); Ctx->ConnSysBase = NULL; }
    if (Ctx->BgfBase)          { MmUnmapIoSpace(Ctx->BgfBase, Ctx->BgfLen); Ctx->BgfBase = NULL; }
    if (Ctx->TopCkGenBase)     { MmUnmapIoSpace(Ctx->TopCkGenBase, 0x1000); Ctx->TopCkGenBase = NULL; }
    if (Ctx->InfraCfgAoBase)   { MmUnmapIoSpace(Ctx->InfraCfgAoBase, 0x1000); Ctx->InfraCfgAoBase = NULL; }
    if (Ctx->GpioBase)         { MmUnmapIoSpace(Ctx->GpioBase, 0x1000); Ctx->GpioBase = NULL; }
    if (Ctx->InfraBusProtBase) { MmUnmapIoSpace(Ctx->InfraBusProtBase, 0x1000); Ctx->InfraBusProtBase = NULL; }
    if (Ctx->IoCfgRtBase)      { MmUnmapIoSpace(Ctx->IoCfgRtBase, 0x1000); Ctx->IoCfgRtBase = NULL; }
    if (Ctx->SpmBase)          { MmUnmapIoSpace(Ctx->SpmBase, 0x1000); Ctx->SpmBase = NULL; }
    if (Ctx->SpmiBase)         { MmUnmapIoSpace(Ctx->SpmiBase, 0x1000); Ctx->SpmiBase = NULL; }
    if (Ctx->BeifBase)         { MmUnmapIoSpace(Ctx->BeifBase, BEIF_EMI_LEN); Ctx->BeifBase = NULL; }
}

static NTSTATUS BtEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesRaw);
    PBT_DEVICE_CONTEXT ctx = GetBtContext(Device);

    BtLog("==== mt6899bt v1.1.0.3 PrepareHardware ====");
    ctx->HwReady = FALSE;
    ctx->ConnInfraWarm = FALSE;
    ctx->TxLogCount = 0;
    ctx->RxLogCount = 0;
    ctx->UnkIoctlLogCount = 0;
    ctx->AsmLen = 0;
    ctx->AsmExpected = 0;
    RtlZeroMemory(&ctx->EvtRing, sizeof(ctx->EvtRing));
    RtlZeroMemory(&ctx->AclRing, sizeof(ctx->AclRing));

    ULONG memIdx = 0;
    ULONG count = WdfCmResourceListGetCount(ResourcesTranslated);
    for (ULONG i = 0; i < count; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeMemory) {
            PVOID mapped = MmMapIoSpaceEx(desc->u.Memory.Start, desc->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
            if (!mapped) {
                BtLog("ERROR: MmMapIoSpaceEx failed for resource %lu PA=0x%I64X len=0x%X",
                    memIdx, desc->u.Memory.Start.QuadPart, desc->u.Memory.Length);
                BtLogFlushToFile();
                UnmapAll(ctx);
                return STATUS_INSUFFICIENT_RESOURCES;
            }
            BtLog("MEM[%lu] PA=0x%I64X len=0x%X", memIdx, desc->u.Memory.Start.QuadPart, desc->u.Memory.Length);
            if (memIdx == 0) {
                ctx->ConnSysBase = (PUCHAR)mapped;
                ctx->ConnSysLen = desc->u.Memory.Length;
            } else if (memIdx == 1) {
                ctx->BgfBase = (PUCHAR)mapped;
                ctx->BgfLen = desc->u.Memory.Length;
            } else {
                MmUnmapIoSpace(mapped, desc->u.Memory.Length);
            }
            memIdx++;
        } else if (desc->Type == CmResourceTypeInterrupt) {
            BtLog("IRQ vector=0x%X level=%u", desc->u.Interrupt.Vector, desc->u.Interrupt.Level);
        }
    }

    if (!ctx->ConnSysBase || !ctx->BgfBase) {
        BtLog("ERROR: missing ConnSys or Bgf resource");
        BtLogFlushToFile();
        UnmapAll(ctx);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    ctx->TopCkGenBase     = MapExtraPhys(TOPCKGEN_PHYS, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    ctx->InfraCfgAoBase   = MapExtraPhys(INFRACFG_AO_PHYS, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    ctx->GpioBase         = MapExtraPhys(GPIO_PHYS, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    ctx->InfraBusProtBase = MapExtraPhys(INFRABUS_PROT_PHYS, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    ctx->IoCfgRtBase      = MapExtraPhys(IOCFG_RT_PHYS, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    ctx->SpmBase          = MapExtraPhys(SPM_PHYS, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    ctx->SpmiBase         = MapExtraPhys(SPMI_PMIF_PHYS, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    // FIX #8: Map BEIF DRAM as Normal-NC (PAGE_WRITECOMBINE) to avoid ARM64 alignment faults!
    ctx->BeifBase         = MapExtraPhys(BEIF_EMI_PHYS, BEIF_EMI_LEN, PAGE_READWRITE | PAGE_WRITECOMBINE);

    if (!ctx->BeifBase) {
        BtLog("ERROR: failed to map BEIF EMI @0x%I64X", BEIF_EMI_PHYS);
        BtLogFlushToFile();
        UnmapAll(ctx);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    PUCHAR rcBase = MapExtraPhys(RC_MODE_PHYS, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    if (rcBase) {
        ctx->RcMode = ((RegRead32(rcBase, 0x04UL) & 1UL) != 0);
        MmUnmapIoSpace(rcBase, 0x1000);
    }

    BtReadRoEmiFwVersion();

    NTSTATUS st = BtEnsureConnInfraReady(ctx);
    if (!NT_SUCCESS(st)) {
        BtDumpFailureState(ctx, "BtEnsureConnInfraReady failed");
        BtLogFlushToFile();
        UnmapAll(ctx);
        return st;
    }

    // Stock bt_drv_6899.ko initializes BEIF shared EMI header (0x889A0000) BEFORE BGFSYS power-on!
    // Otherwise connsys_bt asserts in uart_emi_enable() (driver/uart_emi.c #962) on cold boots.
    BtBeifReset(ctx);

    st = BtBgfPowerOn(ctx);
    if (!NT_SUCCESS(st)) {
        BtDumpFailureState(ctx, "BtBgfPowerOn failed");
        BtBgfPowerOff(ctx);
        BtLogFlushToFile();
        UnmapAll(ctx);
        return st;
    }

    st = BtAcquireDriverOwn(ctx);
    if (!NT_SUCCESS(st)) {
        BtDumpFailureState(ctx, "BtAcquireDriverOwn failed");
        BtBgfPowerOff(ctx);
        BtLogFlushToFile();
        UnmapAll(ctx);
        return st;
    }

    st = BtSendWmtPowerCmd(ctx, TRUE);
    if (!NT_SUCCESS(st)) {
        BtDumpFailureState(ctx, "WMT_POWER_ON failed");
        BtBgfPowerOff(ctx);
        BtLogFlushToFile();
        UnmapAll(ctx);
        return st;
    }

    st = BtInitHciCheck(ctx);
    if (!NT_SUCCESS(st)) {
        BtDumpFailureState(ctx, "BtInitHciCheck failed");
        BtBgfPowerOff(ctx);
        BtLogFlushToFile();
        UnmapAll(ctx);
        return st;
    }

    // Drain any residual init bytes before enabling H4 worker / BthMini
    (VOID)BtDrainBeifC2h(ctx, TRUE, NULL, 0);
    ctx->AsmLen = 0;
    ctx->AsmExpected = 0;

    KeClearEvent(&ctx->StopEvent);
    KeClearEvent(&ctx->RxWakeEvent);
    ctx->HwReady = TRUE;

    HANDLE hThread = NULL;
    st = PsCreateSystemThread(&hThread, THREAD_ALL_ACCESS, NULL, NULL, NULL, BtRxWorker, ctx);
    if (!NT_SUCCESS(st)) {
        ctx->HwReady = FALSE;
        BtLog("ERROR: PsCreateSystemThread failed 0x%08X", st);
        BtBgfPowerOff(ctx);
        BtLogFlushToFile();
        UnmapAll(ctx);
        return st;
    }
    ObReferenceObjectByHandle(hThread, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, (PVOID *)&ctx->RxThread, NULL);
    ZwClose(hThread);

    BtLog("==== PrepareHardware SUCCESS (RX worker started) ====");
    BtLogFlushToFile();
    return STATUS_SUCCESS;
}

static NTSTATUS BtEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PBT_DEVICE_CONTEXT ctx = GetBtContext(Device);

    BtLog("==== ReleaseHardware ====");
    BOOLEAN wasReady = ctx->HwReady;
    ctx->HwReady = FALSE;
    KeSetEvent(&ctx->StopEvent, IO_NO_INCREMENT, FALSE);
    if (ctx->RxThread) {
        KeWaitForSingleObject(ctx->RxThread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(ctx->RxThread);
        ctx->RxThread = NULL;
    }

    WdfIoQueuePurgeSynchronously(ctx->ReadEvtQueue);
    WdfIoQueuePurgeSynchronously(ctx->ReadAclQueue);

    if (wasReady && ctx->ConnSysBase && ctx->BeifBase) {
        if (NT_SUCCESS(BtAcquireDriverOwn(ctx))) {
            (VOID)BtSendWmtPowerCmd(ctx, FALSE);
        }
    }
    if (ctx->ConnSysBase) {
        BtAckBeifIrq(ctx);
        BtBgfPowerOff(ctx);
    }

    BtLog("==== ReleaseHardware complete ====");
    BtLogFlushToFile();
    UnmapAll(ctx);
    return STATUS_SUCCESS;
}

static NTSTATUS BtEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit
) {
    UNREFERENCED_PARAMETER(Driver);

    WdfFdoInitSetFilter(DeviceInit);

    WDF_PNPPOWER_EVENT_CALLBACKS pnpCb;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCb);
    pnpCb.EvtDevicePrepareHardware = BtEvtPrepareHardware;
    pnpCb.EvtDeviceReleaseHardware = BtEvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCb);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, BT_DEVICE_CONTEXT);

    WDFDEVICE device;
    NTSTATUS st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st)) return st;

    PBT_DEVICE_CONTEXT ctx = GetBtContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;
    KeInitializeEvent(&ctx->RxWakeEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&ctx->StopEvent, NotificationEvent, FALSE);

    st = WdfSpinLockCreate(WDF_NO_OBJECT_ATTRIBUTES, &ctx->IoLock);
    if (!NT_SUCCESS(st)) return st;
    st = WdfSpinLockCreate(WDF_NO_OBJECT_ATTRIBUTES, &ctx->TxSpinLock);
    if (!NT_SUCCESS(st)) return st;

    // Default parallel IOCTL queue (DeviceIoControl + InternalDeviceControl)
    WDF_IO_QUEUE_CONFIG defQCfg;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&defQCfg, WdfIoQueueDispatchParallel);
    defQCfg.EvtIoDeviceControl = BtEvtIoDeviceControl;
    defQCfg.EvtIoInternalDeviceControl = BtEvtIoDeviceControl;
    st = WdfIoQueueCreate(device, &defQCfg, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
    if (!NT_SUCCESS(st)) return st;

    // Manual queues for pending IOCTL_BTHX_READ_HCI
    WDF_IO_QUEUE_CONFIG manCfg;
    WDF_IO_QUEUE_CONFIG_INIT(&manCfg, WdfIoQueueDispatchManual);
    st = WdfIoQueueCreate(device, &manCfg, WDF_NO_OBJECT_ATTRIBUTES, &ctx->ReadEvtQueue);
    if (!NT_SUCCESS(st)) return st;

    WDF_IO_QUEUE_CONFIG_INIT(&manCfg, WdfIoQueueDispatchManual);
    st = WdfIoQueueCreate(device, &manCfg, WDF_NO_OBJECT_ATTRIBUTES, &ctx->ReadAclQueue);
    if (!NT_SUCCESS(st)) return st;

    // Connect ACPI Interrupt if assigned (ISR + DPC — never KeSetEvent at DIRQL!)
    WDF_INTERRUPT_CONFIG irqCfg;
    WDF_INTERRUPT_CONFIG_INIT(&irqCfg, BtEvtIsr, BtEvtDpc);
    (VOID)WdfInterruptCreate(device, &irqCfg, WDF_NO_OBJECT_ATTRIBUTES, &ctx->Interrupt);

    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath
) {
    BtLogInit();
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, BtEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
