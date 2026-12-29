#ifndef _MT6899_WFDMA_H_
#define _MT6899_WFDMA_H_

#include "mt6899_wifi_hw.h"

#ifdef __cplusplus
extern "C" {
#endif

//
// WFDMA Host DMA0 Register Offsets (Base: ConnSysBase + 0x24000 = 0x18024000)
//
#define WFDMA0_MCU2HOST_SW_INT_STA    0x1F0UL
#define WFDMA0_INT_STA                0x200UL
#define WFDMA0_INT_ENA                0x204UL
#define WFDMA0_GLO_CFG                0x208UL
#define WFDMA0_RST_DTX_PTR            0x20CUL
#define WFDMA0_INT_ENA_SET            0x228UL
#define WFDMA0_INT_ENA_CLR            0x22CUL
#define WFDMA0_RST_DRX_PTR            0x280UL
#define WFDMA0_INT_RX_PRI_SEL         0x298UL
#define WFDMA0_HIF_RST                0x100UL
#define WFDMA0_DUMMY_CR               0x120UL
#define WFDMA0_DBG_IDX                0x124UL
#define WFDMA0_DBG_PROBE              0x128UL
#define WFDMA0_PDA_CONFG              0x80CUL

#define WFDMA0_TX_RING_BASE(idx)      (0x300UL + ((ULONG)(idx) * 0x10UL))
#define WFDMA0_RX_RING_BASE(idx)      (0x500UL + ((ULONG)(idx) * 0x10UL))
#define WFDMA0_TX_EXT_CTRL(idx)       (0x600UL + ((ULONG)(idx) * 0x04UL))
#define WFDMA0_RX_EXT_CTRL(idx)       (0x680UL + ((ULONG)(idx) * 0x04UL))

// WPDMA_GLO_CFG bits (field_conn2x in mt66xx_reg.h:1352)
#define WPDMA_GLO_TX_DMA_EN           (1UL << 0)
#define WPDMA_GLO_TX_DMA_BUSY         (1UL << 1)
#define WPDMA_GLO_RX_DMA_EN           (1UL << 2)
#define WPDMA_GLO_RX_DMA_BUSY         (1UL << 3)
#define WPDMA_GLO_BT_SIZE_MASK        (3UL << 4)
#define WPDMA_GLO_BT_SIZE_3           (3UL << 4)
#define WPDMA_GLO_TX_WB_DDONE         (1UL << 6)
#define WPDMA_GLO_DUMMY_REG           (1UL << 10)
#define WPDMA_GLO_FIFO_LITTLE_ENDIAN  (1UL << 12)
#define WPDMA_GLO_DISP_CHAIN_EN       (1UL << 15)
#define WPDMA_GLO_OMIT_RX_INFO_PFET2  (1UL << 21)
#define WPDMA_GLO_ADDR_EXT_EN         (1UL << 26)
#define WPDMA_GLO_OMIT_RX_INFO        (1UL << 27)
#define WPDMA_GLO_OMIT_TX_INFO        (1UL << 28)
#define WPDMA_GLO_CLK_GATE_DIS        (1UL << 30)

// WPDMA_INT_STA / ENA bits (field_conn2x_single in mt66xx_reg.h:621)
#define WFDMA_INT_RX_DONE_0           (1UL << 0)
#define WFDMA_INT_RX_DONE_1           (1UL << 1)
#define WFDMA_INT_RX_DONE_2           (1UL << 2)
#define WFDMA_INT_RX_DONE_3           (1UL << 3)
#define WFDMA_INT_TX_DONE_0           (1UL << 4)
#define WFDMA_INT_TX_DONE_1           (1UL << 5)
#define WFDMA_INT_TX_DONE_2           (1UL << 6)
#define WFDMA_INT_TX_DONE_3           (1UL << 7)
#define WFDMA_INT_TX_DONE_16          (1UL << 26)
#define WFDMA_INT_TX_DONE_17          (1UL << 27)
#define WFDMA_INT_MCU2HOST_SW         (1UL << 29)

// RX-only mask so unhandled TX_DONE / MCU2HOST_SW level bits cannot trigger an IRQ storm
#define WFDMA_INT_ALL_TRX_MASK ( \
    WFDMA_INT_RX_DONE_0 | WFDMA_INT_RX_DONE_1 | WFDMA_INT_RX_DONE_2 | WFDMA_INT_RX_DONE_3 )

// Hardware Ring Indices (soc7_0)
#define HW_TX_RING_DATA0              0
#define HW_TX_RING_DATA1              1
#define HW_TX_RING_DATA_PRIO          2
#define HW_TX_RING_CMD                15
#define HW_TX_RING_FWDL               16

#define HW_RX_RING_DATA0              0
#define HW_RX_RING_DATA1              1
#define HW_RX_RING_EVT                2
#define HW_RX_RING_TXDONE0            3

// Ring Sizing (32-bit < 3 GiB non-cached contiguous DMA)
#define WF_TX_DATA0_RING_SIZE         512
#define WF_TX_DATA0_SLOT_SIZE         64
#define WF_TX_TOKEN_COUNT             512
#define WF_TX_DATA1_RING_SIZE         32
#define WF_TX_PRIO_RING_SIZE          32
#define WF_TX_CMD_RING_SIZE           64
#define WF_TX_FWDL_RING_SIZE          32

#define WF_RX_DATA0_RING_SIZE         512
#define WF_RX_DATA1_RING_SIZE         64
#define WF_RX_EVT_RING_SIZE           128
#define WF_RX_TXDONE0_RING_SIZE       256

#define WF_DMA_BUF_SIZE               2048

// DMASHDL Offsets (Base: ConnSysBase + 0x26000 = 0x18026000)
#define DMASHDL_OPTIONAL_CTRL         0x008UL
#define DMASHDL_PAGE_SETTING          0x00CUL
#define DMASHDL_REFILL_CTRL           0x010UL
#define DMASHDL_PKT_MAX_SIZE          0x01CUL
#define DMASHDL_GROUP_CTRL(g)         (0x020UL + ((ULONG)(g) * 0x04UL))
#define DMASHDL_SCHEDULER_SETTING(i)  (0x070UL + ((ULONG)(i) * 0x04UL))
#define DMASHDL_QUEUE_MAPPING(i)      (0x060UL + ((ULONG)(i) * 0x04UL))
#define DMASHDL_STATUS_RD             0x100UL
#define DMASHDL_STATUS_RD_GP(g)       (0x140UL + ((ULONG)(g) * 0x04UL))
#define DMASHDL_PKT_CNT_GP(g)         (0x180UL + ((ULONG)(g) * 0x04UL))

//
// WFDMA TXD / RXD Descriptor Structures (16 bytes each)
//
#pragma pack(push, 1)
typedef struct _WF_WFDMA_TXD {
    UINT32 SDPtr0;
    UINT32 SDLen1    : 14;
    UINT32 LastSec1  : 1;
    UINT32 Burst     : 1;
    UINT32 SDLen0    : 14;
    UINT32 LastSec0  : 1;
    UINT32 DMADONE   : 1;
    UINT32 SDPtr1;
    UINT16 SDPtr0Ext;
    UINT16 SDPtr1Ext;
} WF_WFDMA_TXD;

typedef struct _WF_WFDMA_RXD {
    UINT32 SDPtr0;
    UINT32 SDLen1    : 14;
    UINT32 LastSec1  : 1;
    UINT32 Burst     : 1;
    UINT32 SDLen0    : 14;
    UINT32 LastSec0  : 1;
    UINT32 DMADONE   : 1;
    UINT32 SDPtr1;
    UINT32 RXINFO    : 28;
    UINT32 MagicCnt  : 4;
} WF_WFDMA_RXD;
#pragma pack(pop)

//
// DMA Ring Struct
//
typedef struct _WF_DMA_RING {
    ULONG            HwIdx;
    ULONG            Size;
    ULONG            BufSize;
    ULONG            CpuIdx;
    ULONG            SwUsedIdx;

    PUCHAR           DescVa;
    PHYSICAL_ADDRESS DescPa;
    ULONG            DescBytes;

    PUCHAR           BufPoolVa;
    PHYSICAL_ADDRESS BufPoolPa;
    ULONG            BufPoolBytes;

    KSPIN_LOCK       Lock;
} WF_DMA_RING;

typedef struct _WF_WFDMA_CTX {
    PWIFI_HW_REGS    Hw;
    PUCHAR           DmaBase;
    PUCHAR           DmashdlBase;

    PUCHAR           DmaPoolVa;
    ULONGLONG        DmaPoolPa;
    ULONG            DmaPoolSize;
    ULONG            DmaPoolUsed;
    BOOLEAN          DmaPoolWc;

    WF_DMA_RING      TxData0;
    WF_DMA_RING      TxData1;
    WF_DMA_RING      TxPrio;
    WF_DMA_RING      TxCmd;
    WF_DMA_RING      TxFwdl;

    WF_DMA_RING      RxData0;
    WF_DMA_RING      RxData1;
    WF_DMA_RING      RxEvt;
    WF_DMA_RING      RxTxDone0;

    // Cut-through TX Token Pool (512 x 2048 B in EMI-MPU DMA pool, freed by MSDU_REPORT)
    PUCHAR           TxTokenPoolVa;
    PHYSICAL_ADDRESS TxTokenPoolPa;
    ULONG            TxTokenPoolBytes;
    KSPIN_LOCK       TxTokenLock;
    UINT16           TxTokenFreeStack[WF_TX_TOKEN_COUNT];
    ULONG            TxTokenFreeCount;
    UCHAR            TxTokenInUse[WF_TX_TOKEN_COUNT];
    volatile LONG    TxTokenAllocCount;
    volatile LONG    TxTokenFreedCount;
    volatile LONG    TxTokenBusyCount;
    volatile LONG    TxTokenDupFreeCount;

    BOOLEAN          Initialized;
    ULONG            IrqCount;
    ULONG            LastSwIntSta;
} WF_WFDMA_CTX, *PWF_WFDMA_CTX;

static VOID WfPoolZero(_In_ PWF_WFDMA_CTX Dma, _Out_writes_bytes_(Bytes) PUCHAR Dst, _In_ ULONG Bytes) {
    if (Dma->DmaPoolWc) {
        RtlZeroMemory(Dst, Bytes);
        return;
    }
    ULONG i = 0;
    while (i + 4 <= Bytes && (((ULONG_PTR)(Dst + i)) & 3UL) == 0) {
        *(volatile ULONG *)(Dst + i) = 0;
        i += 4;
    }
    while (i < Bytes) {
        *(volatile UCHAR *)(Dst + i) = 0;
        i++;
    }
}

static VOID WfPoolCopy(_In_ PWF_WFDMA_CTX Dma, _Out_writes_bytes_(Bytes) PUCHAR Dst, _In_reads_bytes_(Bytes) const UCHAR *Src, _In_ ULONG Bytes) {
    if (Dma->DmaPoolWc) {
        RtlCopyMemory(Dst, Src, Bytes);
        return;
    }
    ULONG i = 0;
    while (i + 4 <= Bytes && (((ULONG_PTR)(Dst + i)) & 3UL) == 0 && (((ULONG_PTR)(Src + i)) & 3UL) == 0) {
        *(volatile ULONG *)(Dst + i) = *(const ULONG *)(Src + i);
        i += 4;
    }
    while (i < Bytes) {
        *(volatile UCHAR *)(Dst + i) = Src[i];
        i++;
    }
}

static PVOID WfPoolAlloc(_Inout_ PWF_WFDMA_CTX Dma, _In_ ULONG Bytes, _In_ ULONG Align, _Out_ PPHYSICAL_ADDRESS OutPa) {
    if (!Dma->DmaPoolVa || Bytes == 0) {
        OutPa->QuadPart = 0;
        return NULL;
    }
    if (Align < 64UL) Align = 64UL;
    ULONG alignedOff = (Dma->DmaPoolUsed + (Align - 1UL)) & ~(Align - 1UL);
    if (alignedOff < Dma->DmaPoolUsed || alignedOff > Dma->DmaPoolSize || Bytes > (Dma->DmaPoolSize - alignedOff)) {
        WifiLog("ERROR: EMI-MPU DMA pool exhausted! used=%lu req=%lu cap=%lu", Dma->DmaPoolUsed, Bytes, Dma->DmaPoolSize);
        OutPa->QuadPart = 0;
        return NULL;
    }
    PUCHAR va = Dma->DmaPoolVa + alignedOff;
    OutPa->QuadPart = (LONGLONG)(Dma->DmaPoolPa + alignedOff);
    Dma->DmaPoolUsed = alignedOff + Bytes;
    WfPoolZero(Dma, va, Bytes);
    WfDmaBarrier();
    return va;
}

static NTSTATUS WfAllocRing(_Inout_ PWF_WFDMA_CTX Dma, _Inout_ WF_DMA_RING *Ring, _In_ ULONG HwIdx, _In_ ULONG Size, _In_ ULONG BufSize) {
    RtlZeroMemory(Ring, sizeof(*Ring));
    Ring->HwIdx = HwIdx;
    Ring->Size = Size;
    Ring->BufSize = BufSize;
    KeInitializeSpinLock(&Ring->Lock);

    Ring->DescBytes = Size * sizeof(WF_WFDMA_TXD);
    Ring->DescVa = (PUCHAR)WfPoolAlloc(Dma, Ring->DescBytes, 64UL, &Ring->DescPa);
    if (!Ring->DescVa) return STATUS_INSUFFICIENT_RESOURCES;

    Ring->BufPoolBytes = Size * BufSize;
    Ring->BufPoolVa = (PUCHAR)WfPoolAlloc(Dma, Ring->BufPoolBytes, 64UL, &Ring->BufPoolPa);
    if (!Ring->BufPoolVa) {
        Ring->DescVa = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    return STATUS_SUCCESS;
}

static VOID WfFreeRing(_Inout_ WF_DMA_RING *Ring) {
    Ring->BufPoolVa = NULL;
    Ring->DescVa = NULL;
}

static __forceinline PUCHAR WfRingBufVa(_In_ WF_DMA_RING *Ring, _In_ ULONG Slot) {
    return Ring->BufPoolVa + (Slot * Ring->BufSize);
}

static __forceinline UINT32 WfRingBufPa32(_In_ WF_DMA_RING *Ring, _In_ ULONG Slot) {
    return (UINT32)((ULONGLONG)Ring->BufPoolPa.QuadPart + (ULONGLONG)(Slot * Ring->BufSize));
}

static VOID WfProgramTxRing(_In_ PWF_WFDMA_CTX Dma, _Inout_ WF_DMA_RING *Ring) {
    WF_WFDMA_TXD *txds = (WF_WFDMA_TXD *)Ring->DescVa;
    for (ULONG i = 0; i < Ring->Size; i++) {
        WF_WFDMA_TXD d;
        RtlZeroMemory(&d, sizeof(d));
        d.SDPtr0 = WfRingBufPa32(Ring, i);
        d.SDLen0 = 0;
        d.LastSec0 = 1;
        d.DMADONE = 1; // owned by host initially
        d.Burst = 0;
        d.LastSec1 = 0;
        const UINT32 *src = (const UINT32 *)&d;
        volatile UINT32 *dst = (volatile UINT32 *)&txds[i];
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = src[3];
    }
    WfDmaBarrier();
    Ring->CpuIdx = 0;
    Ring->SwUsedIdx = 0;

    ULONG regBase = WFDMA0_TX_RING_BASE(Ring->HwIdx);
    WfWr32(Dma->DmaBase, regBase + 0x00, (UINT32)Ring->DescPa.QuadPart);
    WfWr32(Dma->DmaBase, regBase + 0x08, 0);
    WfWr32(Dma->DmaBase, regBase + 0x04, Ring->Size & 0xFFFUL);
    WfWr32(Dma->DmaBase, WFDMA0_TX_EXT_CTRL(Ring->HwIdx), 0x00000004UL);
}

static VOID WfProgramRxRing(_In_ PWF_WFDMA_CTX Dma, _Inout_ WF_DMA_RING *Ring) {
    WF_WFDMA_RXD *rxds = (WF_WFDMA_RXD *)Ring->DescVa;
    for (ULONG i = 0; i < Ring->Size; i++) {
        WF_WFDMA_RXD d;
        RtlZeroMemory(&d, sizeof(d));
        d.SDPtr0 = WfRingBufPa32(Ring, i);
        d.SDLen0 = Ring->BufSize;
        d.LastSec0 = 0;
        d.DMADONE = 0; // owned by DMA initially
        d.Burst = 0;
        d.LastSec1 = 0;
        const UINT32 *src = (const UINT32 *)&d;
        volatile UINT32 *dst = (volatile UINT32 *)&rxds[i];
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = src[3];
    }
    WfDmaBarrier();
    Ring->CpuIdx = Ring->Size - 1;
    Ring->SwUsedIdx = 0;

    ULONG regBase = WFDMA0_RX_RING_BASE(Ring->HwIdx);
    WfWr32(Dma->DmaBase, regBase + 0x00, (UINT32)Ring->DescPa.QuadPart);
    WfWr32(Dma->DmaBase, regBase + 0x08, Ring->CpuIdx);
    WfWr32(Dma->DmaBase, regBase + 0x04, Ring->Size & 0xFFFUL);
    WfWr32(Dma->DmaBase, WFDMA0_RX_EXT_CTRL(Ring->HwIdx), 0x00000004UL);
}

static VOID WfDmashdlInit(_In_ PWF_WFDMA_CTX Dma) {
    // Exact constants and RMW semantics from hal_dmashdl_soc7_0.h & cmm_asic_connac2x.c
    PUCHAR b = Dma->DmashdlBase;

    WifiLog("DMASHDL pre: OPT=0x%08X PAGE=0x%08X REFILL=0x%08X STATUS=0x%08X GP15=0x%08X",
        WfRd32(b, DMASHDL_OPTIONAL_CTRL),
        WfRd32(b, DMASHDL_PAGE_SETTING),
        WfRd32(b, DMASHDL_REFILL_CTRL),
        WfRd32(b, DMASHDL_STATUS_RD),
        WfRd32(b, DMASHDL_STATUS_RD_GP(15)));

    // Packet max sizes: PLE max=0x1 [11:0], PSE max=0x18 [27:16]
    WfMod32(b, DMASHDL_PKT_MAX_SIZE, 0x0FFF0FFFUL, (0x1UL << 0) | (0x18UL << 16));

    // Refill disable bits [31:16]: groups 0..3 enabled (0), groups 4..15 disabled (1); preserve bits [15:0]!
    WfMod32(b, DMASHDL_REFILL_CTRL, 0xFFFF0000UL, 0xFFF00000UL);

    // Group quotas (RMW on [27:16] max | [11:0] min)
    WfMod32(b, DMASHDL_GROUP_CTRL(0),  0x0FFF0FFFUL, (0x200UL << 16) | 0x010UL);
    WfMod32(b, DMASHDL_GROUP_CTRL(1),  0x0FFF0FFFUL, (0x200UL << 16) | 0x010UL);
    WfMod32(b, DMASHDL_GROUP_CTRL(2),  0x0FFF0FFFUL, (0x200UL << 16) | 0x010UL);
    WfMod32(b, DMASHDL_GROUP_CTRL(3),  0x0FFF0FFFUL, (0x1FFUL << 16) | 0x010UL);
    for (ULONG g = 4; g < 15; g++) {
        WfMod32(b, DMASHDL_GROUP_CTRL(g), 0x0FFF0FFFUL, 0);
    }
    WfMod32(b, DMASHDL_GROUP_CTRL(15), 0x0FFF0FFFUL, (0x030UL << 16) | 0x030UL);

    // Queue-to-group mapping (queues 0..31, 4 bits per queue)
    static const UCHAR q2g[32] = {
        0,0,0,2, 1,1,1,2, 0,0,0,2, 1,1,1,2,
        0,0,0,1, 1,1,1,1, 0,0,0,1, 1,1,1,1
    };
    for (ULONG i = 0; i < 4; i++) {
        ULONG v = 0;
        for (ULONG j = 0; j < 8; j++) {
            v |= ((ULONG)q2g[i * 8 + j] << (j * 4));
        }
        WfWr32(b, DMASHDL_QUEUE_MAPPING(i), v);
    }

    // Priority 0..15 -> group 0..15
    WfWr32(b, DMASHDL_SCHEDULER_SETTING(0), 0x76543210UL);
    WfWr32(b, DMASHDL_SCHEDULER_SETTING(1), 0xFEDCBA98UL);

    // Slot arbiter disable: GROUP_SEQUENCE_ORDER_TYPE is BIT 16 (0x00010000), NOT bit 0!
    WfMod32(b, DMASHDL_PAGE_SETTING, 0x00010000UL, 0);

    // Optional control: HIF_ACK_CNT_TH = 4 [23:16], HIF_GUP_ACT_MAP = 0x8007 [15:0]; preserve bits [31:24]!
    WfMod32(b, DMASHDL_OPTIONAL_CTRL, 0x00FFFFFFUL, (0x0004UL << 16) | 0x8007UL);

    WifiLog("DMASHDL post: OPT=0x%08X PAGE=0x%08X REFILL=0x%08X PKT_MAX=0x%08X GP15_CTRL=0x%08X STATUS=0x%08X GP15_ST=0x%08X",
        WfRd32(b, DMASHDL_OPTIONAL_CTRL),
        WfRd32(b, DMASHDL_PAGE_SETTING),
        WfRd32(b, DMASHDL_REFILL_CTRL),
        WfRd32(b, DMASHDL_PKT_MAX_SIZE),
        WfRd32(b, DMASHDL_GROUP_CTRL(15)),
        WfRd32(b, DMASHDL_STATUS_RD),
        WfRd32(b, DMASHDL_STATUS_RD_GP(15)));
}

static VOID WfWfdmaManualPrefetch(_In_ PWF_WFDMA_CTX Dma) {
    PUCHAR d = Dma->DmaBase;
    WfMod32(d, WFDMA0_GLO_CFG, WPDMA_GLO_DISP_CHAIN_EN, 0);

    ULONG wrVal = 0x00000004UL;
    // RX ring 0..3
    for (ULONG i = 0; i <= 3; i++) { WfWr32(d, WFDMA0_RX_EXT_CTRL(i), wrVal); wrVal += 0x00400000UL; }
    // MD RX ring 4..7
    for (ULONG i = 4; i <= 7; i++) { WfWr32(d, WFDMA0_RX_EXT_CTRL(i), wrVal); wrVal += 0x00400000UL; }
    // TX ring 0..2
    for (ULONG i = 0; i <= 2; i++) { WfWr32(d, WFDMA0_TX_EXT_CTRL(i), wrVal); wrVal += 0x00400000UL; }
    // TX ring 15..16
    for (ULONG i = 15; i <= 16; i++) { WfWr32(d, WFDMA0_TX_EXT_CTRL(i), wrVal); wrVal += 0x00400000UL; }
    // MD TX ring 8..10, 14
    for (ULONG i = 8; i <= 10; i++) { WfWr32(d, WFDMA0_TX_EXT_CTRL(i), wrVal); wrVal += 0x00400000UL; }
    WfWr32(d, WFDMA0_TX_EXT_CTRL(14), wrVal);

    // MD RX ring priority interrupt select
    WfMod32(d, WFDMA0_INT_RX_PRI_SEL, 0, 0x000000F0UL);

    // Reset DMA TRX indices
    WfWr32(d, WFDMA0_RST_DTX_PTR, 0xFFFFFFFFUL);
    WfWr32(d, WFDMA0_RST_DRX_PTR, 0xFFFFFFFFUL);
}

static VOID WfWfdmaSetIrqMask(_In_ PWF_WFDMA_CTX Dma, _In_ BOOLEAN Enable) {
    if (!Dma->DmaBase) return;
    if (Enable) {
        WfWr32(Dma->DmaBase, WFDMA0_INT_ENA_SET, WFDMA_INT_ALL_TRX_MASK);
    } else {
        WfWr32(Dma->DmaBase, WFDMA0_INT_ENA_CLR, 0xFFFFFFFFUL);
    }
}

static VOID WfWfdmaDumpRings(_In_ PWF_WFDMA_CTX Dma, _In_z_ const CHAR *Tag) {
    if (!Dma || !Dma->DmaBase) return;
    PUCHAR d = Dma->DmaBase;

    ULONG txBase = WfRd32(d, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x00);
    ULONG txCnt  = WfRd32(d, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x04);
    ULONG txCidx = WfRd32(d, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x08);
    ULONG txDidx = WfRd32(d, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x0C);
    ULONG d0Ptr = 0, d0Dw1 = 0, d0Ptr1 = 0, d0Ext = 0, d1Ptr = 0, d1Dw1 = 0;
    if (Dma->TxCmd.DescVa && Dma->TxCmd.Size >= 2) {
        volatile UINT32 *tx0 = (volatile UINT32 *)Dma->TxCmd.DescVa;
        volatile UINT32 *tx1 = tx0 + 4;
        d0Ptr = tx0[0]; d0Dw1 = tx0[1]; d0Ptr1 = tx0[2]; d0Ext = tx0[3];
        d1Ptr = tx1[0]; d1Dw1 = tx1[1];
    }

    ULONG rxBase = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x00);
    ULONG rxCnt  = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x04);
    ULONG rxCidx = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x08);
    ULONG rxDidx = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x0C);
    ULONG r0Ptr = 0, r0Dw1 = 0;
    if (Dma->RxEvt.DescVa && Dma->RxEvt.Size >= 1) {
        volatile UINT32 *rx0 = (volatile UINT32 *)Dma->RxEvt.DescVa;
        r0Ptr = rx0[0]; r0Dw1 = rx0[1];
    }

    ULONG td0Cidx = WfRd32(d, WFDMA0_TX_RING_BASE(HW_TX_RING_DATA0) + 0x08);
    ULONG td0Didx = WfRd32(d, WFDMA0_TX_RING_BASE(HW_TX_RING_DATA0) + 0x0C);
    ULONG tpCidx  = WfRd32(d, WFDMA0_TX_RING_BASE(HW_TX_RING_DATA_PRIO) + 0x08);
    ULONG tpDidx  = WfRd32(d, WFDMA0_TX_RING_BASE(HW_TX_RING_DATA_PRIO) + 0x0C);
    ULONG rd0Cidx = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_DATA0) + 0x08);
    ULONG rd0Didx = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_DATA0) + 0x0C);
    ULONG rt0Cidx = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_TXDONE0) + 0x08);
    ULONG rt0Didx = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_TXDONE0) + 0x0C);

    WifiLog("RING[%s] TxCmd(15): BASE=0x%08X CNT=%lu CIDX=%lu DIDX=%lu D0=(0x%08X,0x%08X,0x%08X,0x%08X) D1=(0x%08X,0x%08X) TxData0=%lu/%lu TxPrio(2)=%lu/%lu",
        Tag, txBase, txCnt, txCidx, txDidx, d0Ptr, d0Dw1, d0Ptr1, d0Ext, d1Ptr, d1Dw1, td0Cidx, td0Didx, tpCidx, tpDidx);
    WifiLog("RING[%s] RxEvt(2): BASE=0x%08X CNT=%lu CIDX=%lu DIDX=%lu R0=(0x%08X,0x%08X) RxData0=%lu/%lu RxTxDone0=%lu/%lu",
        Tag, rxBase, rxCnt, rxCidx, rxDidx, r0Ptr, r0Dw1, rd0Cidx, rd0Didx, rt0Cidx, rt0Didx);
    WifiLog("WFDMA_CR[%s]: HIF_RST=0x%08X TX15_EXT=0x%08X RX2_EXT=0x%08X PRI_SEL=0x%08X",
        Tag,
        WfRd32(d, WFDMA0_HIF_RST),
        WfRd32(d, WFDMA0_TX_EXT_CTRL(HW_TX_RING_CMD)),
        WfRd32(d, WFDMA0_RX_EXT_CTRL(HW_RX_RING_EVT)),
        WfRd32(d, WFDMA0_INT_RX_PRI_SEL));

    if (Dma->DmashdlBase) {
        PUCHAR s = Dma->DmashdlBase;
        WifiLog("DMASHDL[%s]: OPT=0x%08X PAGE=0x%08X REFILL=0x%08X STATUS=0x%08X GP15_ST=0x%08X GP15_PKT=0x%08X",
            Tag,
            WfRd32(s, DMASHDL_OPTIONAL_CTRL),
            WfRd32(s, DMASHDL_PAGE_SETTING),
            WfRd32(s, DMASHDL_REFILL_CTRL),
            WfRd32(s, DMASHDL_STATUS_RD),
            WfRd32(s, DMASHDL_STATUS_RD_GP(15)),
            WfRd32(s, DMASHDL_PKT_CNT_GP(15)));
    }

    if (Dma->Hw && Dma->Hw->ConnSysBase) {
        PUCHAR w = Dma->Hw->ConnSysBase + WF_OFF_WFDMA_EXT_WRAP;
        WifiLog("AXI_WRAP[%s]: 044=0x%08X 050=0x%08X 078=0x%08X 07C=0x%08X 50C=0x%08X 510=0x%08X 520=0x%08X 524=0x%08X",
            Tag,
            WfRd32(w, 0x044UL), WfRd32(w, 0x050UL), WfRd32(w, 0x078UL), WfRd32(w, 0x07CUL),
            WfRd32(w, 0x50CUL), WfRd32(w, 0x510UL), WfRd32(w, 0x520UL), WfRd32(w, 0x524UL));
    }

    static const ULONG kProbeIdx[] = { 0x100, 0x101, 0x102, 0x103, 0x130, 0x105, 0x107, 0x10A, 0x10B, 0x10C };
    ULONG pv[10];
    for (ULONG i = 0; i < 10; i++) {
        WfWr32(d, WFDMA0_DBG_IDX, kProbeIdx[i]);
        pv[i] = WfRd32(d, WFDMA0_DBG_PROBE);
    }
    WifiLog("WFDMA_PROBE[%s]: 100=%08X 101=%08X 102=%08X 103=%08X 130=%08X 105=%08X 107=%08X 10A=%08X 10B=%08X 10C=%08X",
        Tag, pv[0], pv[1], pv[2], pv[3], pv[4], pv[5], pv[6], pv[7], pv[8], pv[9]);
}

static VOID WfWfdmaLogScanDiag(_In_ PWF_WFDMA_CTX Dma, _In_z_ const CHAR *Tag) {
    if (!Dma || !Dma->DmaBase) return;
    PUCHAR d = Dma->DmaBase;
    ULONG intSta = WfRd32(d, WFDMA0_INT_STA);
    ULONG intEna = WfRd32(d, WFDMA0_INT_ENA);
    ULONG swInt = WfRd32(d, WFDMA0_MCU2HOST_SW_INT_STA);
    ULONG lpctl = (Dma->Hw && Dma->Hw->ConnSysBase) ? WfRd32(Dma->Hw->ConnSysBase, WF_REG_LPCTL_BN0) : 0;
    ULONG gp15 = (Dma->DmashdlBase) ? WfRd32(Dma->DmashdlBase, DMASHDL_STATUS_RD_GP(15)) : 0;
    ULONG wmPc = (Dma->Hw && Dma->Hw->ConnSysBase) ? WfRd32(Dma->Hw->ConnSysBase, WF_REG_DBG_WM_PC) : 0;
    ULONG wmLp = (Dma->Hw && Dma->Hw->ConnSysBase) ? WfRd32(Dma->Hw->ConnSysBase, WF_REG_DBG_WM_GPR) : 0;
    ULONG txC = WfRd32(d, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x08);
    ULONG txD = WfRd32(d, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x0C);
    ULONG reC = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x08);
    ULONG reD = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x0C);
    ULONG r0C = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_DATA0) + 0x08);
    ULONG r0D = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_DATA0) + 0x0C);
    ULONG r1C = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_DATA1) + 0x08);
    ULONG r1D = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_DATA1) + 0x0C);
    ULONG rtC = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_TXDONE0) + 0x08);
    ULONG rtD = WfRd32(d, WFDMA0_RX_RING_BASE(HW_RX_RING_TXDONE0) + 0x0C);
    WifiLog("DIAG[%s]: irqs=%lu intSta=0x%08X intEna=0x%08X swInt=0x%08X(last=0x%08X) lpctl=0x%08X gp15=0x%08X wmPc=0x%08X wmLp=0x%08X TxCmd=%lu/%lu RxEvt=%lu/%lu RxData0=%lu/%lu RxData1=%lu/%lu RxTxd=%lu/%lu",
        Tag, Dma->IrqCount, intSta, intEna, swInt, Dma->LastSwIntSta, lpctl, gp15, wmPc, wmLp,
        txC, txD, reC, reD, r0C, r0D, r1C, r1D, rtC, rtD);
}

static NTSTATUS WfWfdmaInit(_Inout_ PWF_WFDMA_CTX Dma, _In_ PWIFI_HW_REGS Hw) {
    RtlZeroMemory(Dma, sizeof(*Dma));
    Dma->Hw = Hw;
    Dma->DmaBase = Hw->ConnSysBase + WF_OFF_WFDMA_HOST_DMA0;
    Dma->DmashdlBase = Hw->ConnSysBase + WF_OFF_HIF_DMASHDL_TOP;

    PHYSICAL_ADDRESS poolPa;
    poolPa.QuadPart = (LONGLONG)WIFI_DMA_POOL_PHYS_BASE;
    Dma->DmaPoolPa = WIFI_DMA_POOL_PHYS_BASE;
    Dma->DmaPoolSize = WIFI_DMA_POOL_LEN;
    Dma->DmaPoolUsed = 0;
    Dma->DmaPoolWc = TRUE;
    Dma->DmaPoolVa = (PUCHAR)MmMapIoSpaceEx(poolPa, WIFI_DMA_POOL_LEN, PAGE_READWRITE | PAGE_WRITECOMBINE);
    if (!Dma->DmaPoolVa) {
        Dma->DmaPoolWc = FALSE;
        Dma->DmaPoolVa = (PUCHAR)MmMapIoSpaceEx(poolPa, WIFI_DMA_POOL_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    }
    if (!Dma->DmaPoolVa) {
        WifiLog("ERROR: Failed to map EMI-MPU WiFi DMA pool @ 0x%08llX (len=0x%X)",
            WIFI_DMA_POOL_PHYS_BASE, WIFI_DMA_POOL_LEN);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    WifiLog("EMI-MPU DMA pool mapped: PA=0x%08llX len=0x%X VA=%p mode=%s",
        Dma->DmaPoolPa, Dma->DmaPoolSize, Dma->DmaPoolVa, Dma->DmaPoolWc ? "WC(Normal-NC)" : "NC(Device)");

    NTSTATUS st = STATUS_SUCCESS;
    ULONG glo = 0;
    st = WfAllocRing(Dma, &Dma->TxData0,   HW_TX_RING_DATA0,     WF_TX_DATA0_RING_SIZE,   WF_TX_DATA0_SLOT_SIZE); if (!NT_SUCCESS(st)) goto fail;
    st = WfAllocRing(Dma, &Dma->TxData1,   HW_TX_RING_DATA1,     WF_TX_DATA1_RING_SIZE,   WF_DMA_BUF_SIZE); if (!NT_SUCCESS(st)) goto fail;
    st = WfAllocRing(Dma, &Dma->TxPrio,    HW_TX_RING_DATA_PRIO, WF_TX_PRIO_RING_SIZE,    WF_DMA_BUF_SIZE); if (!NT_SUCCESS(st)) goto fail;
    st = WfAllocRing(Dma, &Dma->TxCmd,     HW_TX_RING_CMD,       WF_TX_CMD_RING_SIZE,     WF_DMA_BUF_SIZE); if (!NT_SUCCESS(st)) goto fail;
    st = WfAllocRing(Dma, &Dma->TxFwdl,    HW_TX_RING_FWDL,      WF_TX_FWDL_RING_SIZE,    WF_DMA_BUF_SIZE); if (!NT_SUCCESS(st)) goto fail;

    st = WfAllocRing(Dma, &Dma->RxData0,   HW_RX_RING_DATA0,     WF_RX_DATA0_RING_SIZE,   WF_DMA_BUF_SIZE); if (!NT_SUCCESS(st)) goto fail;
    st = WfAllocRing(Dma, &Dma->RxData1,   HW_RX_RING_DATA1,     WF_RX_DATA1_RING_SIZE,   WF_DMA_BUF_SIZE); if (!NT_SUCCESS(st)) goto fail;
    st = WfAllocRing(Dma, &Dma->RxEvt,     HW_RX_RING_EVT,       WF_RX_EVT_RING_SIZE,     WF_DMA_BUF_SIZE); if (!NT_SUCCESS(st)) goto fail;
    st = WfAllocRing(Dma, &Dma->RxTxDone0, HW_RX_RING_TXDONE0,   WF_RX_TXDONE0_RING_SIZE, WF_DMA_BUF_SIZE); if (!NT_SUCCESS(st)) goto fail;

    KeInitializeSpinLock(&Dma->TxTokenLock);
    Dma->TxTokenPoolBytes = WF_TX_TOKEN_COUNT * WF_DMA_BUF_SIZE;
    Dma->TxTokenPoolVa = (PUCHAR)WfPoolAlloc(Dma, Dma->TxTokenPoolBytes, 64UL, &Dma->TxTokenPoolPa);
    if (!Dma->TxTokenPoolVa) {
        st = STATUS_INSUFFICIENT_RESOURCES;
        goto fail;
    }
    for (ULONG ti = 0; ti < WF_TX_TOKEN_COUNT; ti++) {
        Dma->TxTokenFreeStack[ti] = (UINT16)(WF_TX_TOKEN_COUNT - 1 - ti);
        Dma->TxTokenInUse[ti] = 0;
    }
    Dma->TxTokenFreeCount = WF_TX_TOKEN_COUNT;

    WifiLog("WFDMA rings in EMI-MPU pool [0x%08llX, used=%lu/%lu B]: TxCmdPA=0x%08X RxEvtPA=0x%08X TxData0PA=0x%08X RxData0PA=0x%08X TxTokPA=0x%08X(%u)",
        Dma->DmaPoolPa, Dma->DmaPoolUsed, Dma->DmaPoolSize,
        (UINT32)Dma->TxCmd.DescPa.QuadPart, (UINT32)Dma->RxEvt.DescPa.QuadPart,
        (UINT32)Dma->TxData0.DescPa.QuadPart, (UINT32)Dma->RxData0.DescPa.QuadPart,
        (UINT32)Dma->TxTokenPoolPa.QuadPart, WF_TX_TOKEN_COUNT);

    // 0. Log pre-init WFDMA0 state (DO NOT call WFDMA0_HIF_RST — CONNAC2x/soc7_0 never calls it!)
    WifiLog("WFDMA0 pre-init: HIF_RST=0x%08X GLO_CFG=0x%08X",
        WfRd32(Dma->DmaBase, WFDMA0_HIF_RST),
        WfRd32(Dma->DmaBase, WFDMA0_GLO_CFG));

    // 1. DMASHDL init FIRST (matches halHifSwInfoInit in hal_pdma.c:1907-1935)
    WfDmashdlInit(Dma);

    // 2. Disable DMA + clear/mask IRQs + wait idle (pdmaSetup(FALSE))
    WfWfdmaSetIrqMask(Dma, FALSE);
    WfWr32(Dma->DmaBase, WFDMA0_INT_STA, 0xFFFFFFFFUL);
    WfMod32(Dma->DmaBase, WFDMA0_GLO_CFG,
        WPDMA_GLO_TX_DMA_EN | WPDMA_GLO_RX_DMA_EN | WPDMA_GLO_DISP_CHAIN_EN |
        WPDMA_GLO_OMIT_TX_INFO | WPDMA_GLO_OMIT_RX_INFO | WPDMA_GLO_OMIT_RX_INFO_PFET2, 0);
    for (int i = 0; i < 100; i++) {
        if ((WfRd32(Dma->DmaBase, WFDMA0_GLO_CFG) & (WPDMA_GLO_TX_DMA_BUSY | WPDMA_GLO_RX_DMA_BUSY)) == 0) {
            break;
        }
        MtkDelayMs(1);
    }

    // 3. Program TX/RX ring base, cidx, count, ext_ctrl
    WfProgramTxRing(Dma, &Dma->TxData0);
    WfProgramTxRing(Dma, &Dma->TxData1);
    WfProgramTxRing(Dma, &Dma->TxPrio);
    WfProgramTxRing(Dma, &Dma->TxCmd);
    WfProgramTxRing(Dma, &Dma->TxFwdl);

    WfProgramRxRing(Dma, &Dma->RxData0);
    WfProgramRxRing(Dma, &Dma->RxData1);
    WfProgramRxRing(Dma, &Dma->RxEvt);
    WfProgramRxRing(Dma, &Dma->RxTxDone0);

    // Zero unused MD rings (RX 4..7 and TX 8..10, 14) before manual prefetch
    for (ULONG i = 4; i <= 7; i++) {
        ULONG rb = WFDMA0_RX_RING_BASE(i);
        WfWr32(Dma->DmaBase, rb + 0x00, 0);
        WfWr32(Dma->DmaBase, rb + 0x04, 0);
        WfWr32(Dma->DmaBase, rb + 0x08, 0);
    }
    for (ULONG i = 8; i <= 10; i++) {
        ULONG tb = WFDMA0_TX_RING_BASE(i);
        WfWr32(Dma->DmaBase, tb + 0x00, 0);
        WfWr32(Dma->DmaBase, tb + 0x04, 0);
        WfWr32(Dma->DmaBase, tb + 0x08, 0);
    }
    {
        ULONG tb = WFDMA0_TX_RING_BASE(14);
        WfWr32(Dma->DmaBase, tb + 0x00, 0);
        WfWr32(Dma->DmaBase, tb + 0x04, 0);
        WfWr32(Dma->DmaBase, tb + 0x08, 0);
    }

    // 4. Manual prefetch + pointer reset
    WfWfdmaManualPrefetch(Dma);

    // 5a. Configure WFDMA0 (matches asicConnac2xWfdmaControl(0, TRUE))
    glo = WfRd32(Dma->DmaBase, WFDMA0_GLO_CFG);
    glo &= ~(WPDMA_GLO_BT_SIZE_MASK | WPDMA_GLO_OMIT_RX_INFO);
    glo |= WPDMA_GLO_BT_SIZE_3 |
           WPDMA_GLO_TX_WB_DDONE |
           WPDMA_GLO_FIFO_LITTLE_ENDIAN |
           WPDMA_GLO_CLK_GATE_DIS |
           WPDMA_GLO_OMIT_TX_INFO |
           WPDMA_GLO_DISP_CHAIN_EN |
           WPDMA_GLO_OMIT_RX_INFO_PFET2;
    WfWr32(Dma->DmaBase, WFDMA0_GLO_CFG, glo);

    // 6b. Flush descriptor writes and enable TX/RX DMA + dummy reg + addr_ext_en (matches soc7_0asicConnac2xWpdmaConfig(TRUE))
    WfDmaBarrier();
    glo = WfRd32(Dma->DmaBase, WFDMA0_GLO_CFG);
    glo |= WPDMA_GLO_TX_DMA_EN |
           WPDMA_GLO_RX_DMA_EN |
           WPDMA_GLO_DUMMY_REG |
           WPDMA_GLO_ADDR_EXT_EN;
    WfWr32(Dma->DmaBase, WFDMA0_GLO_CFG, glo);

    // 6b2. Match asicConnac2xWfdmaDummyCrWrite (CONNAC2X_WFDMA_DUMMY_CR |= BIT(1))
    WfMod32(Dma->DmaBase, WFDMA0_DUMMY_CR, 0, (1UL << 1));

    // 6c. Enable BN0 host LPCR IRQ (cmm_asic_connac2x.c:178-180)
    WfWr32(Hw->ConnSysBase, WF_REG_IRQ_ENA_BN0, 1UL);

    Dma->Initialized = TRUE;
    MtkDelayMs(1);
    WifiLog("WFDMA0 enabled (1ms): GLO_CFG=0x%08X DUMMY=0x%08X PDA=0x%08X busHangIrq=0x%08X",
        WfRd32(Dma->DmaBase, WFDMA0_GLO_CFG),
        WfRd32(Dma->DmaBase, WFDMA0_DUMMY_CR),
        WfRd32(Dma->DmaBase, WFDMA0_PDA_CONFG),
        WfRd32(Hw->ConnSysBase, WF_REG_DBG_BUS_HANG_IRQ));
    {
        PUCHAR w = Hw->ConnSysBase + WF_OFF_WFDMA_EXT_WRAP;
        WifiLog("AXI_WRAP[POST_INIT]: 044=0x%08X 050=0x%08X 054=0x%08X 078=0x%08X 07C=0x%08X 510=0x%08X 520=0x%08X",
            WfRd32(w, 0x044UL), WfRd32(w, 0x050UL), WfRd32(w, 0x054UL),
            WfRd32(w, 0x078UL), WfRd32(w, 0x07CUL), WfRd32(w, 0x510UL), WfRd32(w, 0x520UL));
    }
    return STATUS_SUCCESS;

fail:
    WifiLog("ERROR: WfWfdmaInit alloc failed: 0x%08X", st);
    Dma->TxTokenPoolVa = NULL;
    Dma->TxTokenFreeCount = 0;
    WfFreeRing(&Dma->RxTxDone0); WfFreeRing(&Dma->RxEvt); WfFreeRing(&Dma->RxData1); WfFreeRing(&Dma->RxData0);
    WfFreeRing(&Dma->TxFwdl); WfFreeRing(&Dma->TxCmd); WfFreeRing(&Dma->TxPrio); WfFreeRing(&Dma->TxData1); WfFreeRing(&Dma->TxData0);
    if (Dma->DmaPoolVa) {
        MmUnmapIoSpace(Dma->DmaPoolVa, Dma->DmaPoolSize);
        Dma->DmaPoolVa = NULL;
    }
    return st;
}

static VOID WfWfdmaCleanup(_Inout_ PWF_WFDMA_CTX Dma) {
    if (Dma->DmaBase) {
        WfWfdmaSetIrqMask(Dma, FALSE);
        WfMod32(Dma->DmaBase, WFDMA0_GLO_CFG, WPDMA_GLO_TX_DMA_EN | WPDMA_GLO_RX_DMA_EN, 0);
        MtkDelayMs(2);
    }
    Dma->TxTokenPoolVa = NULL;
    Dma->TxTokenFreeCount = 0;
    WfFreeRing(&Dma->RxTxDone0); WfFreeRing(&Dma->RxEvt); WfFreeRing(&Dma->RxData1); WfFreeRing(&Dma->RxData0);
    WfFreeRing(&Dma->TxFwdl); WfFreeRing(&Dma->TxCmd); WfFreeRing(&Dma->TxPrio); WfFreeRing(&Dma->TxData1); WfFreeRing(&Dma->TxData0);
    if (Dma->DmaPoolVa) {
        MmUnmapIoSpace(Dma->DmaPoolVa, Dma->DmaPoolSize);
        Dma->DmaPoolVa = NULL;
    }
    Dma->Initialized = FALSE;
}

static BOOLEAN WfWfdmaAllocTxToken(_Inout_ PWF_WFDMA_CTX Dma, _Out_ PUINT16 OutTokenId) {
    KIRQL oldIrql;
    KeAcquireSpinLock(&Dma->TxTokenLock, &oldIrql);
    if (Dma->TxTokenFreeCount == 0) {
        KeReleaseSpinLock(&Dma->TxTokenLock, oldIrql);
        InterlockedIncrement(&Dma->TxTokenBusyCount);
        *OutTokenId = 0xFFFFU;
        return FALSE;
    }
    UINT16 tok = Dma->TxTokenFreeStack[--Dma->TxTokenFreeCount];
    Dma->TxTokenInUse[tok] = 1;
    KeReleaseSpinLock(&Dma->TxTokenLock, oldIrql);
    InterlockedIncrement(&Dma->TxTokenAllocCount);
    *OutTokenId = tok;
    return TRUE;
}

static BOOLEAN WfWfdmaFreeTxToken(_Inout_ PWF_WFDMA_CTX Dma, _In_ UINT16 TokenId) {
    if (TokenId >= WF_TX_TOKEN_COUNT) {
        return FALSE;
    }
    KIRQL oldIrql;
    KeAcquireSpinLock(&Dma->TxTokenLock, &oldIrql);
    if (Dma->TxTokenInUse[TokenId] == 0) {
        KeReleaseSpinLock(&Dma->TxTokenLock, oldIrql);
        InterlockedIncrement(&Dma->TxTokenDupFreeCount);
        return FALSE;
    }
    Dma->TxTokenInUse[TokenId] = 0;
    Dma->TxTokenFreeStack[Dma->TxTokenFreeCount++] = TokenId;
    KeReleaseSpinLock(&Dma->TxTokenLock, oldIrql);
    InterlockedIncrement(&Dma->TxTokenFreedCount);
    return TRUE;
}

static ULONG WfWfdmaFreeTxTokenCount(_In_ PWF_WFDMA_CTX Dma) {
    KIRQL oldIrql;
    KeAcquireSpinLock(&Dma->TxTokenLock, &oldIrql);
    ULONG cnt = Dma->TxTokenFreeCount;
    KeReleaseSpinLock(&Dma->TxTokenLock, oldIrql);
    return cnt;
}

static VOID WfWfdmaResetTxTokens(_Inout_ PWF_WFDMA_CTX Dma) {
    if (!Dma || !Dma->TxTokenPoolVa) return;
    KIRQL oldIrql;
    KeAcquireSpinLock(&Dma->TxTokenLock, &oldIrql);
    for (ULONG ti = 0; ti < WF_TX_TOKEN_COUNT; ti++) {
        Dma->TxTokenFreeStack[ti] = (UINT16)(WF_TX_TOKEN_COUNT - 1 - ti);
        Dma->TxTokenInUse[ti] = 0;
    }
    Dma->TxTokenFreeCount = WF_TX_TOKEN_COUNT;
    KeReleaseSpinLock(&Dma->TxTokenLock, oldIrql);
}

static NTSTATUS WfWfdmaSubmitTx(
    _In_ PWF_WFDMA_CTX Dma,
    _Inout_ WF_DMA_RING *Ring,
    _In_reads_bytes_(Len) const UCHAR *Data,
    _In_ ULONG Len
) {
    if (!Dma->Initialized || Len == 0 || Len > Ring->BufSize) {
        return STATUS_INVALID_PARAMETER;
    }

    KIRQL oldIrql;
    KeAcquireSpinLock(&Ring->Lock, &oldIrql);

    ULONG didx = WfRd32(Dma->DmaBase, WFDMA0_TX_RING_BASE(Ring->HwIdx) + 0x0C) & 0xFFFUL;
    ULONG nextIdx = (Ring->CpuIdx + 1) % Ring->Size;
    if (nextIdx == didx) {
        KeReleaseSpinLock(&Ring->Lock, oldIrql);
        return STATUS_DEVICE_BUSY;
    }

    ULONG slot = Ring->CpuIdx;
    PUCHAR buf = WfRingBufVa(Ring, slot);
    WfPoolCopy(Dma, buf, Data, Len);
    WfDmaBarrier();

    WF_WFDMA_TXD d;
    RtlZeroMemory(&d, sizeof(d));
    d.SDPtr0 = WfRingBufPa32(Ring, slot);
    d.SDLen0 = (Len & 0x3FFFUL);
    d.LastSec0 = 1;
    d.DMADONE = 0; // hand to hardware
    d.SDPtr1 = 0;
    d.SDLen1 = 0;
    d.LastSec1 = 0;
    d.Burst = 0;
    d.SDPtr0Ext = 0;
    d.SDPtr1Ext = 0;
    const UINT32 *src = (const UINT32 *)&d;
    volatile UINT32 *dst = (volatile UINT32 *)(((WF_WFDMA_TXD *)Ring->DescVa) + slot);
    dst[0] = src[0];
    dst[2] = src[2];
    dst[3] = src[3];
    WfDmaBarrier();
    dst[1] = src[1]; // publish DMADONE=0 last

    WfDmaBarrier();
    Ring->CpuIdx = nextIdx;
    WfWr32(Dma->DmaBase, WFDMA0_TX_RING_BASE(Ring->HwIdx) + 0x08, Ring->CpuIdx);

    KeReleaseSpinLock(&Ring->Lock, oldIrql);
    return STATUS_SUCCESS;
}

//
// Cut-through TX submit for Data (TxData0) ring on soc7_0.
// Ring slot holds 64 B only (32 B TXD + 32 B CONNAC_APPEND); payload lives in
// a dedicated 2048 B buffer in TxTokenPool indexed by tokenId (0..511), freed
// ONLY when firmware returns tokenId in MSDU_REPORT (PKT_TYPE == 6).
// WFDMA TXD_STRUCT sets SDPtr0 = PA(slot), SDLen0 = 64 ONLY.
//
static NTSTATUS WfWfdmaSubmitCutThroughTx(
    _Inout_ PWF_WFDMA_CTX Dma,
    _Inout_ WF_DMA_RING *Ring,
    _In_reads_bytes_(32) const UCHAR *Txd32,
    _In_reads_bytes_(PayloadLen) const UCHAR *Payload,
    _In_ ULONG PayloadLen
) {
    if (!Dma->Initialized || !Dma->TxTokenPoolVa || !Txd32 || !Payload ||
        PayloadLen == 0 || PayloadLen > WF_DMA_BUF_SIZE || Ring->BufSize < 64UL) {
        return STATUS_INVALID_PARAMETER;
    }

    UINT16 tokenId = 0;
    if (!WfWfdmaAllocTxToken(Dma, &tokenId)) {
        return STATUS_DEVICE_BUSY;
    }

    KIRQL oldIrql;
    KeAcquireSpinLock(&Ring->Lock, &oldIrql);

    ULONG didx = WfRd32(Dma->DmaBase, WFDMA0_TX_RING_BASE(Ring->HwIdx) + 0x0C) & 0xFFFUL;
    ULONG nextIdx = (Ring->CpuIdx + 1) % Ring->Size;
    if (nextIdx == didx) {
        KeReleaseSpinLock(&Ring->Lock, oldIrql);
        (VOID)WfWfdmaFreeTxToken(Dma, tokenId);
        InterlockedIncrement(&Dma->TxTokenBusyCount);
        return STATUS_DEVICE_BUSY;
    }

    PUCHAR payVa = Dma->TxTokenPoolVa + ((ULONG)tokenId * WF_DMA_BUF_SIZE);
    UINT32 payPa32 = (UINT32)((ULONGLONG)Dma->TxTokenPoolPa.QuadPart + ((ULONGLONG)tokenId * WF_DMA_BUF_SIZE));
    WfPoolCopy(Dma, payVa, Payload, PayloadLen);

    ULONG slot = Ring->CpuIdx;
    PUCHAR slotBuf = WfRingBufVa(Ring, slot);
    WfPoolCopy(Dma, slotBuf, Txd32, 32);
    WfPoolZero(Dma, slotBuf + 32, 32);
    WfDmaBarrier();

    // Fill CONNAC_APPEND (nic_tx.h:945-968, fillTxDescAppendByHostV2) using volatile stores
    volatile UINT16 *msduIds = (volatile UINT16 *)(slotBuf + 32);
    msduIds[0] = (UINT16)((tokenId & 0x7FFFU) | 0x8000U); // TXD_MSDU_ID_VLD
    // arPtrLen[0] at offset +40: { UINT32 u4Ptr0; UINT16 u2Len0; UINT16 u2Len1; UINT32 u4Ptr1; }
    UINT16 len0 = (UINT16)((PayloadLen & 0x0FFFU) | 0x8000U); // TXD_LEN_ML_V2
    *(volatile UINT32 *)(slotBuf + 40) = payPa32;
    *(volatile UINT16 *)(slotBuf + 44) = len0;
    *(volatile UINT16 *)(slotBuf + 46) = 0;
    *(volatile UINT32 *)(slotBuf + 48) = 0;
    WfDmaBarrier();

    WF_WFDMA_TXD d;
    RtlZeroMemory(&d, sizeof(d));
    d.SDPtr0 = WfRingBufPa32(Ring, slot);
    d.SDLen0 = 64;
    d.LastSec0 = 1;
    d.DMADONE = 0;
    d.SDPtr1 = 0;
    d.SDLen1 = 0;
    d.LastSec1 = 0;
    d.Burst = 0;
    d.SDPtr0Ext = 0;
    d.SDPtr1Ext = 0;
    const UINT32 *src = (const UINT32 *)&d;
    volatile UINT32 *dst = (volatile UINT32 *)(((WF_WFDMA_TXD *)Ring->DescVa) + slot);
    dst[0] = src[0];
    dst[2] = src[2];
    dst[3] = src[3];
    WfDmaBarrier();
    dst[1] = src[1]; // publish DMADONE=0 last

    WfDmaBarrier();
    Ring->CpuIdx = nextIdx;
    WfWr32(Dma->DmaBase, WFDMA0_TX_RING_BASE(Ring->HwIdx) + 0x08, Ring->CpuIdx);

    KeReleaseSpinLock(&Ring->Lock, oldIrql);
    return STATUS_SUCCESS;
}

typedef VOID (*PFN_WF_RX_CALLBACK)(_In_ PVOID Context, _In_ ULONG RingHwIdx, _In_reads_bytes_(Len) const UCHAR *Data, _In_ ULONG Len);

static ULONG WfWfdmaDrainRx(
    _In_ PWF_WFDMA_CTX Dma,
    _Inout_ WF_DMA_RING *Ring,
    _In_ PFN_WF_RX_CALLBACK Callback,
    _In_ PVOID CbCtx,
    _In_ ULONG MaxCount
) {
    ULONG processed = 0;
    UCHAR localBuf[WF_DMA_BUF_SIZE];
    while (processed < MaxCount) {
        KIRQL oldIrql;
        ULONG rxLen = 0;
        KeAcquireSpinLock(&Ring->Lock, &oldIrql);

        ULONG idx = (Ring->CpuIdx + 1) % Ring->Size;
        volatile UINT32 *rxdWords = (volatile UINT32 *)(((WF_WFDMA_RXD *)Ring->DescVa) + idx);
        WfDmaBarrier();
        UINT32 dw1 = rxdWords[1];
        if ((dw1 & 0x80000000UL) == 0) { // DMADONE bit 31
            KeReleaseSpinLock(&Ring->Lock, oldIrql);
            break;
        }
        WfDmaBarrier();
        rxLen = (dw1 >> 16) & 0x3FFFUL; // SDLen0 bits [29:16]
        if (rxLen > 0 && rxLen <= Ring->BufSize && rxLen <= sizeof(localBuf) && Callback) {
            PUCHAR srcBuf = WfRingBufVa(Ring, idx);
            if (Dma->DmaPoolWc) {
                RtlCopyMemory(localBuf, srcBuf, rxLen);
            } else {
                ULONG bi = 0;
                while (bi + 4 <= rxLen && (((ULONG_PTR)(srcBuf + bi)) & 3UL) == 0) {
                    *(ULONG *)(localBuf + bi) = *(volatile ULONG *)(srcBuf + bi);
                    bi += 4;
                }
                while (bi < rxLen) {
                    localBuf[bi] = *(volatile UCHAR *)(srcBuf + bi);
                    bi++;
                }
            }
        }
        // Return descriptor to DMA
        WF_WFDMA_RXD d;
        RtlZeroMemory(&d, sizeof(d));
        d.SDPtr0 = WfRingBufPa32(Ring, idx);
        d.SDLen0 = Ring->BufSize;
        d.LastSec0 = 0;
        d.DMADONE = 0;
        d.Burst = 0;
        d.LastSec1 = 0;
        const UINT32 *src = (const UINT32 *)&d;
        rxdWords[0] = src[0];
        rxdWords[2] = src[2];
        rxdWords[3] = src[3];
        WfDmaBarrier();
        rxdWords[1] = src[1];
        WfDmaBarrier();
        Ring->CpuIdx = idx;
        WfWr32(Dma->DmaBase, WFDMA0_RX_RING_BASE(Ring->HwIdx) + 0x08, Ring->CpuIdx);

        KeReleaseSpinLock(&Ring->Lock, oldIrql);

        if (rxLen > 0 && rxLen <= Ring->BufSize && rxLen <= sizeof(localBuf) && Callback) {
            Callback(CbCtx, Ring->HwIdx, localBuf, rxLen);
        }
        processed++;
    }
    return processed;
}

#ifdef __cplusplus
}
#endif

#endif // _MT6899_WFDMA_H_
