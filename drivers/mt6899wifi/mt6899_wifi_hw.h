#ifndef _MT6899_WIFI_HW_H_
#define _MT6899_WIFI_HW_H_

#include <ntddk.h>
#include <wdf.h>
#include <ntstrsafe.h>
#include "../common/mt6899_hw.h"
#include "../mt6899bt/mt6899_cmdbt.h"

#ifdef __cplusplus
extern "C" {
#endif

//
// MT6899 Physical Addresses (CONNAC2x soc7_0 AXI + MT6637 A-die)
//
#define WIFI_CONNSYS_PHYS_BASE        0x18000000ULL
#define WIFI_CONNSYS_PHYS_LEN         0x00080000UL
#define WIFI_WFSYS_CRS_PHYS_BASE      0x18080000ULL
#define WIFI_WFSYS_CRS_PHYS_LEN       0x00680000UL // 0x18080000..0x186FFFFF

#define WIFI_TOPCKGEN_PHYS            0x10000000ULL
#define WIFI_INFRACFG_AO_PHYS         0x10001000ULL
#define WIFI_GPIO_PHYS                0x10005000ULL
#define WIFI_INFRABUS_PROT_PHYS       0x1002C000ULL
#define WIFI_IOCFG_RT_PHYS            0x11B50000ULL
#define WIFI_SPM_PHYS                 0x1C001000ULL
#define WIFI_RC_MODE_PHYS             0x1C00D000ULL
#define WIFI_SPMI_PMIF_PHYS           0x1CC04000ULL

#define WIFI_RO_EMI_PHYS_BASE         0x87E00000ULL
#define WIFI_RO_EMI_MAP_LEN           0x00200000UL // first 2 MiB for MKIMG/manifest check

// Offsets inside ConnSysBase (0x18000000..0x1807FFFF)
#define WF_OFF_CONN_RGU_ON            0x00000UL
#define WF_OFF_CONN_CFG_ON            0x01000UL
#define WF_OFF_CONN_WT_SLP            0x03000UL
#define WF_OFF_CONN_BUS_CR_ON         0x0E000UL
#define WF_OFF_CONN_CFG               0x11000UL
#define WF_OFF_CONN_CLKGEN_TOP        0x12000UL
#define WF_OFF_CONN_DBG_CTL           0x23000UL
#define WF_OFF_WFDMA_HOST_DMA0        0x24000UL // 0x18024000
#define WF_OFF_HIF_DMASHDL_TOP        0x26000UL // 0x18026000
#define WF_OFF_WFDMA_EXT_WRAP         0x27000UL // 0x18027000
#define WF_OFF_CONN_THERM_CTL         0x40000UL
#define WF_OFF_CONN_AFE_CTL           0x41000UL
#define WF_OFF_CONN_RF_SPI_MST        0x42000UL
#define WF_OFF_CONN_BUS_CR            0x4B000UL
#define WF_OFF_CONN_OFF_DBG_AO        0x4D000UL
#define WF_OFF_CONN_SYSRAM            0x50000UL
#define WF_OFF_CONN_SYSRAM_SW_CR      0x53800UL
#define WF_OFF_CONN_HOST_CSR_TOP      0x60000UL
#define WF_OFF_CONN_SEMAPHORE         0x70000UL

// Offsets inside WfsysBase (_CRS 0x18080000..0x186FFFFF)
#define WF_OFF_MCU_BUS_CR             (0x18400000UL - 0x18080000UL) // 0x380000
#define WF_OFF_PLE_TOP                (0x18408000UL - 0x18080000UL)
#define WF_OFF_PSE_TOP                (0x1840C000UL - 0x18080000UL)
#define WF_OFF_TOP_CFG                (0x184B0000UL - 0x18080000UL) // 0x430000
#define WF_OFF_TOP_CFG_ON             (0x184C1000UL - 0x18080000UL) // 0x441000
#define WF_OFF_TOP_SLPPROT_ON         (0x184C3000UL - 0x18080000UL) // 0x443000
#define WF_OFF_MCU_CONFG_LS           (0x184F0000UL - 0x18080000UL) // 0x470000
#define WF_OFF_REMAP0                 (0x18500000UL - 0x18080000UL) // 0x480000
#define WF_OFF_WFSYS_WFDMA_CLK        (0x184BE008UL - 0x18080000UL) // 0x43E008
#define WF_OFF_WFSYS_WFDMA_RST        (0x184C0800UL - 0x18080000UL) // 0x440800

// Specific register offsets
#define WF_CONN_INFRA_CHIP_ID         0x02050403UL
#define WF_WFSYS_IP_VERSION           0x02040400UL
#define WF_CONNSYS_ROM_DONE_CHECK     0x00001D1EUL

#define WF_REG_RGU_WFSYS_PWR_CTL      (WF_OFF_CONN_RGU_ON + 0x010UL)      // 0x18000010
#define WF_REG_RGU_WFSYS_CPU_RST_B    (WF_OFF_CONN_RGU_ON + 0x120UL)      // 0x18000120
#define WF_REG_RGU_SEMA_M0_SW_RST_B   (WF_OFF_CONN_RGU_ON + 0x158UL)      // 0x18000158
#define WF_REG_CFG_ON_PWRCTRL0        (WF_OFF_CONN_CFG_ON + 0x200UL)      // 0x18001200
#define WF_REG_CFG_ON_PWRCTRL1        (WF_OFF_CONN_CFG_ON + 0x210UL)      // 0x18001210
#define WF_REG_CFG_ON_WF_SLP_CTRL     (WF_OFF_CONN_CFG_ON + 0x440UL)      // 0x18001440
#define WF_REG_CFG_ON_WF_SLP_STATUS   (WF_OFF_CONN_CFG_ON + 0x444UL)      // 0x18001444
#define WF_REG_WT_SLP_TOP_CK_1        (WF_OFF_CONN_WT_SLP + 0x124UL)      // 0x18003124
#define WF_REG_CONN_IP_VER            (WF_OFF_CONN_CFG + 0x000UL)         // 0x18011000
#define WF_REG_EMI_CTL_0              (WF_OFF_CONN_CFG + 0x100UL)         // 0x18011100
#define WF_REG_EMI_CTL_WF             (WF_OFF_CONN_CFG + 0x114UL)         // 0x18011114
#define WF_REG_CLKGEN_COEX0_SET       (WF_OFF_CONN_CLKGEN_TOP + 0x064UL)  // 0x18012064
#define WF_REG_CLKGEN_COEX0_CLR       (WF_OFF_CONN_CLKGEN_TOP + 0x068UL)  // 0x18012068
#define WF_REG_CLKGEN_COEX1_SET       (WF_OFF_CONN_CLKGEN_TOP + 0x074UL)  // 0x18012074
#define WF_REG_CLKGEN_COEX1_CLR       (WF_OFF_CONN_CLKGEN_TOP + 0x078UL)  // 0x18012078
#define WF_REG_CCIF4_AP2WF_ACK        0x3D014UL                           // 0x1803D014
#define WF_REG_DBG_WM_PC              (WF_OFF_CONN_DBG_CTL + 0x610UL)     // 0x18023610
#define WF_REG_DBG_WM_GPR             (WF_OFF_CONN_DBG_CTL + 0x608UL)     // 0x18023608
#define WF_REG_DBG_BUS_HANG_IRQ       (WF_OFF_CONN_DBG_CTL + 0x62CUL)     // 0x1802362C
#define WF_REG_SYSRAM_RADIO_STATUS    (WF_OFF_CONN_SYSRAM_SW_CR + 0x034UL)// 0x18053834

// CONN_HOST_CSR_TOP (0x18060000)
#define WF_REG_LPCTL_BN0              (WF_OFF_CONN_HOST_CSR_TOP + 0x010UL)// 0x18060010
#define WF_REG_IRQ_STAT_BN0           (WF_OFF_CONN_HOST_CSR_TOP + 0x014UL)// 0x18060014
#define WF_REG_IRQ_ENA_BN0            (WF_OFF_CONN_HOST_CSR_TOP + 0x018UL)// 0x18060018
#define WF_REG_CONN_ON_MISC           (WF_OFF_CONN_HOST_CSR_TOP + 0x0F0UL)// 0x180600F0
#define WF_REG_CSR_DEADFEED_EN        (WF_OFF_CONN_HOST_CSR_TOP + 0x124UL)// 0x18060124
#define WF_REG_WAKEPU_TOP             (WF_OFF_CONN_HOST_CSR_TOP + 0x1A0UL)// 0x180601A0
#define WF_REG_WAKEPU_WF              (WF_OFF_CONN_HOST_CSR_TOP + 0x1A4UL)// 0x180601A4
#define WF_REG_WAKEPU_BT              (WF_OFF_CONN_HOST_CSR_TOP + 0x1A8UL)// 0x180601A8
#define WF_REG_CONN2AP_REMAP_MCU_EMI  (WF_OFF_CONN_HOST_CSR_TOP + 0x354UL)// 0x18060354
#define WF_REG_CONN2AP_REMAP_MD_EMI   (WF_OFF_CONN_HOST_CSR_TOP + 0x35CUL)// 0x1806035C
#define WF_REG_CONN2AP_REMAP_WF_PERI  (WF_OFF_CONN_BUS_CR + 0x364UL)      // 0x1804B364
#define WF_REG_CONNSYS_PWR_STATES     (WF_OFF_CONN_HOST_CSR_TOP + 0xA10UL)// 0x18060A10
#define WF_REG_WF_MONFLG_EN           (WF_OFF_CONN_HOST_CSR_TOP + 0xB00UL)// 0x18060B00
#define WF_REG_WF_MONFLG_SEL          (WF_OFF_CONN_HOST_CSR_TOP + 0xB04UL)// 0x18060B04
#define WF_REG_WF_MONFLG_OUT          (WF_OFF_CONN_HOST_CSR_TOP + 0xB10UL)// 0x18060B10

#define WIFI_DMA_POOL_PHYS_BASE       0x88B00000ULL
#define WIFI_DMA_POOL_LEN             0x00400000UL // 4 MiB inside 20 MiB LK EMI-MPU WiFi DMA pool (0x88B00000..0x89EFFFFF)

// LPCTL bits (CFG_PCIE_LPCR_HOST)
#define WF_LPCR_HOST_SET_OWN          (1UL << 0)
#define WF_LPCR_HOST_CLR_OWN          (1UL << 1)
#define WF_LPCR_OWNER_STATE_SYNC      (1UL << 2)

// CONN_ON_MISC ready bits (WIFI_FUNC_NO_CR4_READY_BITS = BITS(0,1))
#define WF_FUNC_NO_CR4_READY_BITS     0x00000003UL

// CONN_SEMAPHORE IDs (mt6899.h)
#define WF_SEMA_RFSPI_INDEX           12UL
#define WF_SEMA_COMMON_SYSRAM_INDEX   23UL

// CONNDRV_TYPE_WIFI bit (mt6899_pos.c)
#define WF_CONNDRV_TYPE_WIFI_BIT      (1UL << 3)

// A-Die MT6637 TOP XO registers (mt6899_pos_gen.h)
#define WF_ATOP_RG_TOP_XO_2           0xB04UL
#define WF_ATOP_RG_TOP_XO_3           0xB08UL

//
// Persistent File Logger (\SystemRoot\mt6899wifi.log)
//
#define WIFI_LOG_RING_SIZE            16384

typedef struct _WIFI_LOG_STATE {
    BOOLEAN      Initialized;
    KMUTEX       Lock;
    LARGE_INTEGER StartTick;
    ULONG        PerfFreq;
    ULONG        BytesWritten;
} WIFI_LOG_STATE;

static WIFI_LOG_STATE g_WifiLog = { 0 };

static VOID WifiLogInit(VOID) {
    if (g_WifiLog.Initialized) {
        return;
    }
    KeInitializeMutex(&g_WifiLog.Lock, 0);
    LARGE_INTEGER freq;
    g_WifiLog.StartTick = KeQueryPerformanceCounter(&freq);
    g_WifiLog.PerfFreq = (freq.QuadPart > 0) ? (ULONG)(freq.QuadPart / 1000ULL) : 1000UL;
    g_WifiLog.BytesWritten = 0;
    g_WifiLog.Initialized = TRUE;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL || KeAreAllApcsDisabled()) {
        return;
    }

    UNICODE_STRING path;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK iosb;
    RtlInitUnicodeString(&path, L"\\SystemRoot\\mt6899wifi.log");
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    HANDLE hFile = NULL;
    NTSTATUS st = ZwCreateFile(
        &hFile,
        GENERIC_WRITE | SYNCHRONIZE,
        &oa,
        &iosb,
        NULL,
        FILE_ATTRIBUTE_NORMAL,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        FILE_OVERWRITE_IF,
        FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
        NULL,
        0
    );
    if (NT_SUCCESS(st) && hFile) {
        ZwClose(hFile);
    }
}

static VOID WifiLogClose(VOID) {
    g_WifiLog.Initialized = FALSE;
}

static VOID WifiLogWriteRaw(_In_reads_bytes_(Len) const CHAR *Text, _In_ ULONG Len) {
    if (!Text || Len == 0) return;
    if (!g_WifiLog.Initialized) return;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || KeAreAllApcsDisabled()) {
        DbgPrintEx(DPFLTR_IHVNETWORK_ID, DPFLTR_INFO_LEVEL, "mt6899wifi: %.*s", (int)Len, Text);
        return;
    }

    KeWaitForSingleObject(&g_WifiLog.Lock, Executive, KernelMode, FALSE, NULL);
    if (g_WifiLog.BytesWritten < (2UL * 1024UL * 1024UL)) {
        UNICODE_STRING path;
        OBJECT_ATTRIBUTES oa;
        IO_STATUS_BLOCK iosb;
        RtlInitUnicodeString(&path, L"\\SystemRoot\\mt6899wifi.log");
        InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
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
        if (NT_SUCCESS(st) && hFile) {
            ZwWriteFile(hFile, NULL, NULL, NULL, &iosb, (PVOID)Text, Len, NULL, NULL);
            ZwClose(hFile);
            g_WifiLog.BytesWritten += Len;
        }
    }
    KeReleaseMutex(&g_WifiLog.Lock, FALSE);
}

static VOID WifiLog(_In_z_ _Printf_format_string_ const CHAR *Fmt, ...) {
    CHAR buf[512];
    ULONG ms = 0;
    if (g_WifiLog.Initialized && g_WifiLog.PerfFreq > 0) {
        LARGE_INTEGER now = KeQueryPerformanceCounter(NULL);
        ms = (ULONG)((now.QuadPart - g_WifiLog.StartTick.QuadPart) / (LONGLONG)g_WifiLog.PerfFreq);
    }

    SIZE_T prefixLen = 0;
    if (NT_SUCCESS(RtlStringCbPrintfExA(buf, sizeof(buf), NULL, NULL, 0, "[%8lu ms] ", ms))) {
        prefixLen = strlen(buf);
    }

    va_list args;
    va_start(args, Fmt);
    size_t bodyRem = (prefixLen < sizeof(buf) - 3) ? (sizeof(buf) - prefixLen - 2) : 0;
    if (bodyRem > 0) {
        NTSTATUS st = RtlStringCbVPrintfA(buf + prefixLen, bodyRem, Fmt, args);
        if (!NT_SUCCESS(st) && st != STATUS_BUFFER_OVERFLOW) {
            buf[prefixLen] = '\0';
        }
    }
    va_end(args);

    SIZE_T total = strlen(buf);
    if (total < sizeof(buf) - 2) {
        buf[total++] = '\r';
        buf[total++] = '\n';
        buf[total] = '\0';
    }
    WifiLogWriteRaw(buf, (ULONG)total);
    DbgPrintEx(DPFLTR_IHVNETWORK_ID, DPFLTR_INFO_LEVEL, "mt6899wifi: %s", buf);
}

static VOID WifiLogHex(_In_z_ const CHAR *Label, _In_reads_bytes_(Len) const UCHAR *Data, _In_ ULONG Len) {
    ULONG dump = (Len > 64) ? 64 : Len;
    CHAR line[256];
    SIZE_T pos = 0;
    if (!NT_SUCCESS(RtlStringCbPrintfA(line, sizeof(line), "%s (%lu B): ", Label, Len))) return;
    pos = strlen(line);
    for (ULONG i = 0; i < dump && pos + 4 < sizeof(line); i++) {
        CHAR tmp[4];
        if (NT_SUCCESS(RtlStringCbPrintfA(tmp, sizeof(tmp), "%02X ", Data[i]))) {
            RtlCopyMemory(line + pos, tmp, 3);
            pos += 3;
        }
    }
    line[pos] = '\0';
    WifiLog("%s", line);
}

//
// Hardware Register Context
//
typedef struct _WIFI_HW_REGS {
    PUCHAR   ConnSysBase;        // 0x18000000 (0x80000) via MmMapIoSpaceEx
    PUCHAR   WfsysBase;          // 0x18080000 (0x680000) via _CRS
    ULONG    WfsysLen;

    PUCHAR   TopCkGenBase;       // 0x10000000
    PUCHAR   InfraCfgAoBase;     // 0x10001000
    PUCHAR   GpioBase;           // 0x10005000
    PUCHAR   InfraBusProtBase;   // 0x1002C000
    PUCHAR   IoCfgRtBase;        // 0x11B50000
    PUCHAR   SpmBase;            // 0x1C001000
    PUCHAR   RcModeBase;         // 0x1C00D000
    PUCHAR   SpmiBase;           // 0x1CC04000
    PUCHAR   RoEmiBase;          // 0x87E00000 (read-only verify)

    BOOLEAN  RcMode;
    BOOLEAN  ConnInfraPowered;
    BOOLEAN  WfsysPowered;
    BOOLEAN  DriverOwned;
    ULONG    AdieChipId;
    ULONG    WfIpVersion;
} WIFI_HW_REGS, *PWIFI_HW_REGS;

static __forceinline ULONG WfRd32(_In_ PUCHAR Base, _In_ ULONG Offset) {
    return READ_REGISTER_ULONG((volatile ULONG *)(Base + Offset));
}

static __forceinline VOID WfWr32(_In_ PUCHAR Base, _In_ ULONG Offset, _In_ ULONG Val) {
    WRITE_REGISTER_ULONG((volatile ULONG *)(Base + Offset), Val);
}

static __forceinline VOID WfMod32(_In_ PUCHAR Base, _In_ ULONG Offset, _In_ ULONG Clr, _In_ ULONG Set) {
    ULONG v = WfRd32(Base, Offset);
    v = (v & ~Clr) | Set;
    WfWr32(Base, Offset, v);
}

static __forceinline VOID WfDmaBarrier(VOID) {
#if defined(_M_ARM64) || defined(_ARM64_)
    _DataSynchronizationBarrier();
#else
    KeMemoryBarrier();
#endif
}

//
// ConnInfra HW Semaphore & A-Die RF SPI Master (SYS_SPI_TOP)
//
static BOOLEAN WfSemaAcquire(_In_ PWIFI_HW_REGS Hw, _In_ ULONG SemaId, _In_ ULONG Retries) {
    if (!Hw->ConnSysBase || SemaId > 0x18UL) return FALSE;
    ULONG off = WF_OFF_CONN_SEMAPHORE + 0x2000UL + (SemaId << 2);
    for (ULONG i = 0; i < Retries; i++) {
        if ((WfRd32(Hw->ConnSysBase, off) & 1UL) != 0) {
            return TRUE;
        }
        MtkDelayUs(100);
    }
    return FALSE;
}

static VOID WfSemaRelease(_In_ PWIFI_HW_REGS Hw, _In_ ULONG SemaId) {
    if (!Hw->ConnSysBase || SemaId > 0x18UL) return;
    WfWr32(Hw->ConnSysBase, WF_OFF_CONN_SEMAPHORE + 0x2200UL + (SemaId << 2), 1UL);
}

static BOOLEAN WfSpiTopRead(_In_ PWIFI_HW_REGS Hw, _In_ ULONG Reg, _Out_ PULONG Val) {
    ULONG busyMask = (1UL << 5);
    for (int i = 0; i < 100; i++) {
        if ((WfRd32(Hw->ConnSysBase, WF_OFF_CONN_RF_SPI_MST) & busyMask) == 0) break;
        MtkDelayUs(50);
    }
    WfWr32(Hw->ConnSysBase, WF_OFF_CONN_RF_SPI_MST + 0x50UL, 0xB000UL | (Reg & 0xFFFUL));
    WfWr32(Hw->ConnSysBase, WF_OFF_CONN_RF_SPI_MST + 0x54UL, 0UL);
    MtkDelayUs(10);
    for (int i = 0; i < 100; i++) {
        if ((WfRd32(Hw->ConnSysBase, WF_OFF_CONN_RF_SPI_MST) & busyMask) == 0) {
            *Val = WfRd32(Hw->ConnSysBase, WF_OFF_CONN_RF_SPI_MST + 0x58UL);
            return TRUE;
        }
        MtkDelayUs(50);
    }
    *Val = 0;
    return FALSE;
}

static BOOLEAN WfSpiTopWrite(_In_ PWIFI_HW_REGS Hw, _In_ ULONG Reg, _In_ ULONG Val) {
    ULONG busyMask = (1UL << 5);
    for (int i = 0; i < 100; i++) {
        if ((WfRd32(Hw->ConnSysBase, WF_OFF_CONN_RF_SPI_MST) & busyMask) == 0) break;
        MtkDelayUs(50);
    }
    WfWr32(Hw->ConnSysBase, WF_OFF_CONN_RF_SPI_MST + 0x50UL, 0xA000UL | (Reg & 0xFFFUL));
    WfWr32(Hw->ConnSysBase, WF_OFF_CONN_RF_SPI_MST + 0x54UL, Val);
    MtkDelayUs(10);
    for (int i = 0; i < 100; i++) {
        if ((WfRd32(Hw->ConnSysBase, WF_OFF_CONN_RF_SPI_MST) & busyMask) == 0) {
            return TRUE;
        }
        MtkDelayUs(50);
    }
    return FALSE;
}

static VOID WfAdieTopCkEn(_In_ PWIFI_HW_REGS Hw, _In_ BOOLEAN Enable) {
    if (Enable) {
        WfMod32(Hw->ConnSysBase, WF_OFF_CONN_WT_SLP + 0x120UL, 0, 1UL);
    } else {
        WfMod32(Hw->ConnSysBase, WF_OFF_CONN_WT_SLP + 0x120UL, 1UL, 0);
    }
    for (int i = 0; i < 100; i++) {
        if ((WfRd32(Hw->ConnSysBase, WF_OFF_CONN_WT_SLP + 0x120UL) & 0x2UL) == 0) break;
        MtkDelayUs(100);
    }
}

static PUCHAR WfMapPhys(_In_ ULONGLONG Phys, _In_ ULONG Len, _In_ ULONG Protect) {
    PHYSICAL_ADDRESS pa;
    pa.QuadPart = (LONGLONG)Phys;
    return (PUCHAR)MmMapIoSpaceEx(pa, Len, Protect);
}

static NTSTATUS WfHwMapAuxRegions(_Inout_ PWIFI_HW_REGS Hw) {
    Hw->ConnSysBase      = WfMapPhys(WIFI_CONNSYS_PHYS_BASE,  WIFI_CONNSYS_PHYS_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    Hw->TopCkGenBase     = WfMapPhys(WIFI_TOPCKGEN_PHYS,      0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    Hw->InfraCfgAoBase   = WfMapPhys(WIFI_INFRACFG_AO_PHYS,   0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    Hw->GpioBase         = WfMapPhys(WIFI_GPIO_PHYS,          0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    Hw->InfraBusProtBase = WfMapPhys(WIFI_INFRABUS_PROT_PHYS, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    Hw->IoCfgRtBase      = WfMapPhys(WIFI_IOCFG_RT_PHYS,      0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    Hw->SpmBase          = WfMapPhys(WIFI_SPM_PHYS,           0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    Hw->RcModeBase       = WfMapPhys(WIFI_RC_MODE_PHYS,       0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    Hw->SpmiBase         = WfMapPhys(WIFI_SPMI_PMIF_PHYS,     0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    Hw->RoEmiBase        = WfMapPhys(WIFI_RO_EMI_PHYS_BASE,   WIFI_RO_EMI_MAP_LEN, PAGE_READONLY);

    if (Hw->RcModeBase) {
        Hw->RcMode = ((WfRd32(Hw->RcModeBase, 0x004UL) & 1UL) != 0);
    }

    WifiLog("MapAux: ConnSys=%p Wfsys=%p TopCk=%p InfraAo=%p Gpio=%p BusProt=%p Spm=%p Spmi=%p RoEmi=%p RcMode=%u",
        Hw->ConnSysBase, Hw->WfsysBase, Hw->TopCkGenBase, Hw->InfraCfgAoBase,
        Hw->GpioBase, Hw->InfraBusProtBase, Hw->SpmBase, Hw->SpmiBase, Hw->RoEmiBase,
        Hw->RcMode ? 1 : 0);

    if (!Hw->ConnSysBase || !Hw->WfsysBase) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    return STATUS_SUCCESS;
}

static VOID WfHwUnmapAuxRegions(_Inout_ PWIFI_HW_REGS Hw) {
    if (Hw->RoEmiBase)        { MmUnmapIoSpace(Hw->RoEmiBase, WIFI_RO_EMI_MAP_LEN); Hw->RoEmiBase = NULL; }
    if (Hw->SpmiBase)         { MmUnmapIoSpace(Hw->SpmiBase, 0x1000); Hw->SpmiBase = NULL; }
    if (Hw->RcModeBase)       { MmUnmapIoSpace(Hw->RcModeBase, 0x1000); Hw->RcModeBase = NULL; }
    if (Hw->SpmBase)          { MmUnmapIoSpace(Hw->SpmBase, 0x1000); Hw->SpmBase = NULL; }
    if (Hw->IoCfgRtBase)      { MmUnmapIoSpace(Hw->IoCfgRtBase, 0x1000); Hw->IoCfgRtBase = NULL; }
    if (Hw->InfraBusProtBase) { MmUnmapIoSpace(Hw->InfraBusProtBase, 0x1000); Hw->InfraBusProtBase = NULL; }
    if (Hw->GpioBase)         { MmUnmapIoSpace(Hw->GpioBase, 0x1000); Hw->GpioBase = NULL; }
    if (Hw->InfraCfgAoBase)   { MmUnmapIoSpace(Hw->InfraCfgAoBase, 0x1000); Hw->InfraCfgAoBase = NULL; }
    if (Hw->TopCkGenBase)     { MmUnmapIoSpace(Hw->TopCkGenBase, 0x1000); Hw->TopCkGenBase = NULL; }
    if (Hw->ConnSysBase)      { MmUnmapIoSpace(Hw->ConnSysBase, WIFI_CONNSYS_PHYS_LEN); Hw->ConnSysBase = NULL; }
}

static VOID WfHwDumpDebug(_In_ PWIFI_HW_REGS Hw, _In_z_ const CHAR *Tag) {
    if (!Hw->ConnSysBase) return;
    ULONG connId = WfRd32(Hw->ConnSysBase, WF_REG_CONN_IP_VER);
    ULONG pwrCtl = WfRd32(Hw->ConnSysBase, WF_REG_RGU_WFSYS_PWR_CTL);
    ULONG pwrSt  = WfRd32(Hw->ConnSysBase, WF_REG_CONNSYS_PWR_STATES);
    ULONG slpSt  = WfRd32(Hw->ConnSysBase, WF_REG_CFG_ON_WF_SLP_STATUS);
    ULONG onMisc = WfRd32(Hw->ConnSysBase, WF_REG_CONN_ON_MISC);
    ULONG lpctl  = WfRd32(Hw->ConnSysBase, WF_REG_LPCTL_BN0);
    ULONG wmPc   = WfRd32(Hw->ConnSysBase, WF_REG_DBG_WM_PC);
    ULONG intSta = WfRd32(Hw->ConnSysBase, WF_OFF_WFDMA_HOST_DMA0 + 0x200UL);
    ULONG gloCfg = WfRd32(Hw->ConnSysBase, WF_OFF_WFDMA_HOST_DMA0 + 0x208UL);
    ULONG wfVer  = Hw->WfsysBase ? WfRd32(Hw->WfsysBase, WF_OFF_TOP_CFG + 0x10UL) : 0;
    ULONG romIdx = Hw->WfsysBase ? WfRd32(Hw->WfsysBase, WF_OFF_TOP_CFG_ON + 0x604UL) : 0;
    ULONG emiRemap   = WfRd32(Hw->ConnSysBase, WF_REG_CONN2AP_REMAP_MCU_EMI);
    ULONG wfPeri     = WfRd32(Hw->ConnSysBase, WF_REG_CONN2AP_REMAP_WF_PERI);
    ULONG emiCtl0    = WfRd32(Hw->ConnSysBase, WF_REG_EMI_CTL_0);
    ULONG pdaCfg     = WfRd32(Hw->ConnSysBase, WF_OFF_WFDMA_HOST_DMA0 + 0x80CUL);
    ULONG intEna     = WfRd32(Hw->ConnSysBase, WF_OFF_WFDMA_HOST_DMA0 + 0x204UL);
    ULONG busHangIrq = WfRd32(Hw->ConnSysBase, WF_REG_DBG_BUS_HANG_IRQ);
    ULONG wfdmaClk   = Hw->WfsysBase ? WfRd32(Hw->WfsysBase, WF_OFF_WFSYS_WFDMA_CLK) : 0;
    ULONG wfdmaRst   = Hw->WfsysBase ? WfRd32(Hw->WfsysBase, WF_OFF_WFSYS_WFDMA_RST) : 0;
    WifiLog("DBG[%s]: connId=0x%08X wfVer=0x%08X pwrCtl=0x%08X pwrSt=0x%08X slpSt=0x%08X onMisc=0x%08X lpctl=0x%08X wmPc=0x%08X romIdx=0x%08X intSta=0x%08X gloCfg=0x%08X",
        Tag, connId, wfVer, pwrCtl, pwrSt, slpSt, onMisc, lpctl, wmPc, romIdx, intSta, gloCfg);
    WifiLog("DBG2[%s]: emiRemap=0x%08X wfPeri=0x%08X emiCtl0=0x%08X pdaCfg=0x%08X intEna=0x%08X busHangIrq=0x%08X wfdmaClk=0x%08X wfdmaRst=0x%08X",
        Tag, emiRemap, wfPeri, emiCtl0, pdaCfg, intEna, busHangIrq, wfdmaClk, wfdmaRst);
    ULONG dummyCr = WfRd32(Hw->ConnSysBase, WF_OFF_WFDMA_HOST_DMA0 + 0x120UL);
    ULONG wrapVio = WfRd32(Hw->ConnSysBase, WF_OFF_WFDMA_EXT_WRAP + 0x054UL);
    ULONG b070    = WfRd32(Hw->ConnSysBase, WF_OFF_CONN_BUS_CR + 0x070UL);
    ULONG b074    = WfRd32(Hw->ConnSysBase, WF_OFF_CONN_BUS_CR + 0x074UL);
    ULONG b374    = WfRd32(Hw->ConnSysBase, WF_OFF_CONN_BUS_CR + 0x374UL);
    ULONG e120    = WfRd32(Hw->ConnSysBase, WF_OFF_CONN_BUS_CR_ON + 0x120UL);
    WifiLog("DBG3[%s]: dummyCr=0x%08X wrapVio=0x%08X B070=0x%08X B074=0x%08X B374=0x%08X E120=0x%08X",
        Tag, dummyCr, wrapVio, b070, b074, b374, e120);
    if (busHangIrq != 0) {
        if (Hw->WfsysBase) {
            PUCHAR ls = Hw->WfsysBase + WF_OFF_MCU_CONFG_LS;
            WifiLog("BUSHANG_LS[%s]: 440=0x%08X 444=0x%08X 430=0x%08X 44C=0x%08X 450=0x%08X",
                Tag,
                WfRd32(ls, 0x440UL), WfRd32(ls, 0x444UL), WfRd32(ls, 0x430UL),
                WfRd32(ls, 0x44CUL), WfRd32(ls, 0x450UL));
        }
        PUCHAR bc = Hw->ConnSysBase + WF_OFF_CONN_BUS_CR;
        WifiLog("BUSHANG_AXI[%s]: 04C=0x%08X 050=0x%08X 054=0x%08X 058=0x%08X 05C=0x%08X 060=0x%08X 064=0x%08X",
            Tag,
            WfRd32(bc, 0x04CUL), WfRd32(bc, 0x050UL), WfRd32(bc, 0x054UL),
            WfRd32(bc, 0x058UL), WfRd32(bc, 0x05CUL), WfRd32(bc, 0x060UL), WfRd32(bc, 0x064UL));
    }
}

static VOID WfHwVerifyRoEmi(_In_ PWIFI_HW_REGS Hw) {
    if (!Hw->RoEmiBase) {
        WifiLog("RO-EMI: not mapped");
        return;
    }
    ULONG magic = *(volatile ULONG *)(Hw->RoEmiBase + 0x00);
    ULONG size  = *(volatile ULONG *)(Hw->RoEmiBase + 0x04);
    CHAR name[17] = { 0 };
    for (int i = 0; i < 16; i++) {
        UCHAR ch = Hw->RoEmiBase[0x08 + i];
        name[i] = (ch >= 0x20 && ch <= 0x7E) ? (CHAR)ch : '.';
    }
    WifiLog("RO-EMI[0x87E00000]: magic=0x%08X size=0x%08X name=\"%s\"", magic, size, name);

    // Search for "t-neptune" release manifest string in first 1.8 MiB
    const CHAR needle[] = "t-neptune";
    ULONG limit = (WIFI_RO_EMI_MAP_LEN > 0x1C0000) ? 0x1C0000 : WIFI_RO_EMI_MAP_LEN;
    for (ULONG off = 0; off + 64 < limit; off++) {
        if (Hw->RoEmiBase[off] == 't' && Hw->RoEmiBase[off + 1] == '-' &&
            RtlCompareMemory(Hw->RoEmiBase + off, needle, 9) == 9) {
            CHAR manifest[96] = { 0 };
            for (int k = 0; k < 95; k++) {
                UCHAR ch = Hw->RoEmiBase[off + k];
                if (ch < 0x20 || ch > 0x7E) break;
                manifest[k] = (CHAR)ch;
            }
            WifiLog("RO-EMI manifest @ +0x%X: %s", off, manifest);
            break;
        }
    }
}

static BOOLEAN WfSpiTopMod(_In_ PWIFI_HW_REGS Hw, _In_ ULONG Reg, _In_ ULONG Clr, _In_ ULONG Set) {
    ULONG v = 0;
    if (!WfSpiTopRead(Hw, Reg, &v)) return FALSE;
    return WfSpiTopWrite(Hw, Reg, (v & ~Clr) | Set);
}

static ULONG WfAdieKickEfuse(_In_ PWIFI_HW_REGS Hw, _In_ ULONG EfuseAddr, _Out_ PBOOLEAN OutValid) {
    *OutValid = FALSE;
    ULONG v = 0;
    (VOID)WfSpiTopRead(Hw, 0x108, &v);
    (VOID)WfSpiTopWrite(Hw, 0x108, v & ~0x40000000UL);
    (VOID)WfSpiTopRead(Hw, 0x108, &v);
    (VOID)WfSpiTopWrite(Hw, 0x108, (v & 0xBC00FF3FUL) | ((EfuseAddr & 0x3FFUL) << 16) | 0x40000000UL);
    for (int i = 0; i < 70; i++) {
        (VOID)WfSpiTopRead(Hw, 0x108, &v);
        if ((v & 0x40000000UL) == 0) break;
        MtkDelayUs(100);
    }
    (VOID)WfSpiTopRead(Hw, 0x108, &v);
    *OutValid = ((v & 0x20000000UL) != 0);
    return v;
}

static NTSTATUS WfHwWakeUpConnInfraOff(_In_ PWIFI_HW_REGS Hw);

static NTSTATUS WfHwConnInfraPowerOn(_Inout_ PWIFI_HW_REGS Hw) {
    PUCHAR cs = Hw->ConnSysBase;

    // Idempotent check: confirm SPM CONN power domain is UP and released BEFORE touching ConnSys MMIO,
    // and assert WAKEPU_WF BEFORE reading OFF-domain registers (0x18011000 / 0x18001210) so ConnInfra
    // wakes from hardware dsleep instead of returning 0xDEADFEED.
    ULONG curId = 0;
    ULONG pwrRdy = 0;
    ULONG spmE04 = Hw->SpmBase ? WfRd32(Hw->SpmBase, 0xE04UL) : 0;
    ULONG bp1CC  = Hw->InfraBusProtBase ? WfRd32(Hw->InfraBusProtBase, 0x1CCUL) : 0;
    ULONG bp00C  = Hw->InfraBusProtBase ? WfRd32(Hw->InfraBusProtBase, 0x00CUL) : 0;
    ULONG aoC4C  = Hw->InfraCfgAoBase ? WfRd32(Hw->InfraCfgAoBase, 0xC4CUL) : 0;
    ULONG aoC9C  = Hw->InfraCfgAoBase ? WfRd32(Hw->InfraCfgAoBase, 0xC9CUL) : 0;
    BOOLEAN spmConnUp = (Hw->SpmBase != NULL) && ((spmE04 & 0xC0000000UL) == 0xC0000000UL);
    BOOLEAN spmReleased = spmConnUp && ((spmE04 & 0x12UL) == 0) && ((spmE04 & 0x01UL) != 0);
    if (spmReleased) {
        ULONG deadfeed = WfRd32(cs, WF_REG_CSR_DEADFEED_EN);
        ULONG wkTop    = WfRd32(cs, WF_REG_WAKEPU_TOP);
        ULONG wkWf     = WfRd32(cs, WF_REG_WAKEPU_WF);
        ULONG wkBt     = WfRd32(cs, WF_REG_WAKEPU_BT);
        ULONG pwrSt    = WfRd32(cs, WF_REG_CONNSYS_PWR_STATES);
        WifiLog("ConnInfra pre-wake (SPM=UP): spmE04=0x%08X bp1CC=0x%08X bp00C=0x%08X aoC4C=0x%08X aoC9C=0x%08X deadfeed=0x%08X wkTop=%u wkWf=%u wkBt=%u pwrSt=0x%08X",
            spmE04, bp1CC, bp00C, aoC4C, aoC9C, deadfeed, wkTop & 1UL, wkWf & 1UL, wkBt & 1UL, pwrSt);

        // Wake ConnInfra OFF domain via WAKEPU_WF BEFORE reading 0x18011000 / 0x18001210
        WfMod32(cs, WF_REG_WAKEPU_WF, 0, 1UL);
        MtkDelayUs(200);
        for (int i = 0; i < 20; i++) {
            curId = WfRd32(cs, WF_REG_CONN_IP_VER);
            if (curId == WF_CONN_INFRA_CHIP_ID) break;
            MtkDelayUs(1000);
        }
        if (curId != WF_CONN_INFRA_CHIP_ID) {
            deadfeed = WfRd32(cs, WF_REG_CSR_DEADFEED_EN);
            wkWf     = WfRd32(cs, WF_REG_WAKEPU_WF);
            pwrSt    = WfRd32(cs, WF_REG_CONNSYS_PWR_STATES);
            WifiLog("WARN: WAKEPU_WF did not wake ConnInfra: id=0x%08X deadfeed=0x%08X wkWf=0x%08X pwrSt=0x%08X -> trying WAKEPU_TOP",
                curId, deadfeed, wkWf, pwrSt);

            WfMod32(cs, WF_REG_WAKEPU_TOP, 0, 1UL);
            MtkDelayUs(200);
            for (int i = 0; i < 10; i++) {
                curId = WfRd32(cs, WF_REG_CONN_IP_VER);
                if (curId == WF_CONN_INFRA_CHIP_ID) break;
                MtkDelayUs(1000);
            }
            deadfeed = WfRd32(cs, WF_REG_CSR_DEADFEED_EN);
            wkTop    = WfRd32(cs, WF_REG_WAKEPU_TOP);
            wkWf     = WfRd32(cs, WF_REG_WAKEPU_WF);
            pwrSt    = WfRd32(cs, WF_REG_CONNSYS_PWR_STATES);
            WifiLog("Post-WAKEPU_TOP check: woke=%u id=0x%08X deadfeed=0x%08X wkTop=0x%08X wkWf=0x%08X pwrSt=0x%08X",
                (curId == WF_CONN_INFRA_CHIP_ID) ? 1 : 0, curId, deadfeed, wkTop, wkWf, pwrSt);
            WfMod32(cs, WF_REG_WAKEPU_TOP, 1UL, 0);
        }

        if (curId == WF_CONN_INFRA_CHIP_ID) {
            for (int i = 0; i < 20; i++) {
                pwrRdy = WfRd32(cs, WF_REG_CFG_ON_PWRCTRL1);
                if ((pwrRdy & (1UL << 16)) != 0) break;
                MtkDelayUs(500);
            }
            ULONG pwrCtrl0 = WfRd32(cs, WF_REG_CFG_ON_PWRCTRL0);
            ULONG sysramAdieId = WfRd32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x00UL);
            ULONG sysramCoClk  = WfRd32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x3CUL);
            ULONG afe04 = WfRd32(cs, WF_OFF_CONN_AFE_CTL + 0x04UL);
            ULONG clk00 = WfRd32(cs, WF_OFF_CONN_CLKGEN_TOP + 0x00UL);
            WifiLog("ConnInfra warm-check: id=0x%08X pwrCtrl0=0x%08X pwrCtrl1=0x%08X sysramAdie=0x%08X coClk=0x%08X afe04=0x%08X clk00=0x%08X",
                curId, pwrCtrl0, pwrRdy, sysramAdieId, sysramCoClk, afe04, clk00);
            BOOLEAN fullyInit = ((pwrRdy & (1UL << 16)) != 0) &&
                                ((pwrCtrl0 & 0x000FF041UL) == 0x000D1041UL) &&
                                ((sysramAdieId & 0xFFFF0000UL) == 0x66370000UL) &&
                                (sysramCoClk == 1UL || sysramCoClk == 2UL);
            if (fullyInit) {
                // Keep WAKEPU_WF=1 held until WfHwWfsysPowerOn finishes ROM ready (0x1D1E)
                ULONG mcuRemap = WfRd32(cs, WF_REG_CONN2AP_REMAP_MCU_EMI);
                ULONG wfPeri = WfRd32(cs, WF_REG_CONN2AP_REMAP_WF_PERI);
                ULONG emiCtl0 = WfRd32(cs, WF_REG_EMI_CTL_0);
                WifiLog("ConnInfra already powered & woken (id=0x%08X pwrCtrl0=0x%08X pwrCtrl1=0x%08X remapMcu=0x%08X wfPeri=0x%08X emiCtl0=0x%08X)",
                    curId, pwrCtrl0, pwrRdy, mcuRemap, wfPeri, emiCtl0);
                if ((emiCtl0 & 0x48000UL) != 0x48000UL) {
                    WfMod32(cs, WF_REG_EMI_CTL_0, 0, 0x40000UL);
                    WfMod32(cs, WF_REG_EMI_CTL_0, 0x7FF0UL, 0x3FF0UL);
                    WfMod32(cs, WF_REG_EMI_CTL_0, 0, 0x8000UL);
                    emiCtl0 = WfRd32(cs, WF_REG_EMI_CTL_0);
                    WifiLog("EMI_CTL_0 patched -> 0x%08X", emiCtl0);
                }
                WfMod32(cs, WF_OFF_CONN_BUS_CR_ON + 0x120UL, 0, 0x3UL);
                WfMod32(cs, WF_OFF_CONN_BUS_CR_ON + 0x104UL, 0, 0x14000UL);
                WfMod32(cs, WF_OFF_CONN_BUS_CR_ON + 0x110UL, 0, 0x14000UL);
                WifiLog("ConnBusCR(warm): B024=0x%08X B070=0x%08X B074=0x%08X B374=0x%08X E104=0x%08X E110=0x%08X E120=0x%08X",
                    WfRd32(cs, WF_OFF_CONN_BUS_CR + 0x024UL),
                    WfRd32(cs, WF_OFF_CONN_BUS_CR + 0x070UL),
                    WfRd32(cs, WF_OFF_CONN_BUS_CR + 0x074UL),
                    WfRd32(cs, WF_OFF_CONN_BUS_CR + 0x374UL),
                    WfRd32(cs, WF_OFF_CONN_BUS_CR_ON + 0x104UL),
                    WfRd32(cs, WF_OFF_CONN_BUS_CR_ON + 0x110UL),
                    WfRd32(cs, WF_OFF_CONN_BUS_CR_ON + 0x120UL));
                if ((mcuRemap & 0xFFFFFUL) == 0 || (wfPeri & 0xFFFFFUL) == 0) {
                    ULONGLONG smcRet = MtkSmcCall(0xC2000534ULL, 0x46ULL, 0ULL, 0ULL);
                    mcuRemap = WfRd32(cs, WF_REG_CONN2AP_REMAP_MCU_EMI);
                    wfPeri = WfRd32(cs, WF_REG_CONN2AP_REMAP_WF_PERI);
                    WifiLog("ATF SMC64 EMI remap (warm 0xC2000534) ret=0x%llX remapMcu=0x%08X wfPeri=0x%08X", smcRet, mcuRemap, wfPeri);
                    if ((wfPeri & 0xFFFFFUL) == 0) {
                        ULONGLONG smcRet32 = MtkSmcCall(0x82000534ULL, 0x46ULL, 0ULL, 0ULL);
                        mcuRemap = WfRd32(cs, WF_REG_CONN2AP_REMAP_MCU_EMI);
                        wfPeri = WfRd32(cs, WF_REG_CONN2AP_REMAP_WF_PERI);
                        WifiLog("ATF SMC32 EMI remap (warm 0x82000534) ret=0x%llX remapMcu=0x%08X wfPeri=0x%08X", smcRet32, mcuRemap, wfPeri);
                    }
                }
                Hw->ConnInfraPowered = TRUE;
                return STATUS_SUCCESS;
            }
            WifiLog("ConnInfra partially up (pwrCtrl0=0x%08X pwrCtrl1=0x%08X sysramAdie=0x%08X) -> running full PMIC/A-die/AFE/PLL/CMDBT init",
                pwrCtrl0, pwrRdy, sysramAdieId);
        }
    }

    WifiLog("ConnInfra cold power-on start (spmE04=0x%08X spmConnUp=%u bp1CC=0x%08X bp00C=0x%08X prev id=0x%08X pwrCtrl1=0x%08X)",
        spmE04, spmConnUp ? 1 : 0, bp1CC, bp00C, curId, pwrRdy);

    // 1. PMIC rails (MT6363 slave 4 + MT6368 slave 5)
    if (Hw->SpmiBase) {
        MtkSpmiUpdateBits8(Hw->SpmiBase, 4, 0x1F2C, 0x0F, 11); // VRFIO18 1.70V
        MtkSpmiWrite8(Hw->SpmiBase, 4, 0x024C, 0x74);          // VS2 1.45V
        MtkDelayUs(1000);
        MtkSpmiWrite8(Hw->SpmiBase, 4, 0x149B, 0x10);          // VS2 voter
        MtkSpmiUpdateBits8(Hw->SpmiBase, 4, 0x1B3F, 0x0F, 4);  // VCN13 1.35V
        MtkSpmiUpdateBits8(Hw->SpmiBase, 4, 0x1F88, 0x0F, 5);

        MtkSpmiUpdateBits8(Hw->SpmiBase, 4, 0x1BD4, 0x80, 0x80);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 4, 0x1BCD, 0x01, 0x01);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 4, 0x1BD1, 0x04, 0x00);

        MtkSpmiUpdateBits8(Hw->SpmiBase, 4, 0x1D16, 0x80, 0x80);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 4, 0x1D07, 0x01, 0x01);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 4, 0x1D0B, 0x04, 0x00);

        // MT6368: VCN33_1 (3.3V), VCN33_2 (3.3V), VANT18 (1.8V)
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1DB1, 0x0F, 13);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1DB5, 0x0F, 13);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1E09, 0x0F, 12);

        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CCC, 0x01, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CC6, 0x01, 0x01);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CC9, 0x01, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CCB, 0x80, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CC5, 0x80, 0x80);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CC8, 0x80, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CC7, 0x80, 0x80);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CC0, 0x01, 0x01);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CC4, 0x04, 0x00); // NORMAL mode

        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CDA, 0x01, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CD4, 0x01, 0x01);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CD7, 0x01, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CD5, 0x80, 0x80);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CCE, 0x01, 0x01);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1CD2, 0x04, 0x00); // NORMAL mode

        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1C23, 0x01, 0x01);
        MtkSpmiUpdateBits8(Hw->SpmiBase, 5, 0x1C27, 0x04, 0x00); // NORMAL mode
        MtkDelayUs(1000);

        ULONG pVcn13En  = MtkSpmiRead8(Hw->SpmiBase, 4, 0x1D07);
        ULONG pVcn13St  = MtkSpmiRead8(Hw->SpmiBase, 4, 0x1D0B);
        ULONG pVrf18En  = MtkSpmiRead8(Hw->SpmiBase, 4, 0x1BCD);
        ULONG pVrf18St  = MtkSpmiRead8(Hw->SpmiBase, 4, 0x1BD1);
        ULONG pVcn331En = MtkSpmiRead8(Hw->SpmiBase, 5, 0x1CC0);
        ULONG pVcn331St = MtkSpmiRead8(Hw->SpmiBase, 5, 0x1CC4);
        ULONG pVcn332En = MtkSpmiRead8(Hw->SpmiBase, 5, 0x1CCE);
        ULONG pVcn332St = MtkSpmiRead8(Hw->SpmiBase, 5, 0x1CD2);
        ULONG pVant18En = MtkSpmiRead8(Hw->SpmiBase, 5, 0x1C23);
        ULONG pVant18St = MtkSpmiRead8(Hw->SpmiBase, 5, 0x1C27);
        WifiLog("PMIC readback: VCN13=%02X/%02X VRFIO18=%02X/%02X VCN33_1=%02X/%02X VCN33_2=%02X/%02X VANT18=%02X/%02X",
            pVcn13En, pVcn13St, pVrf18En, pVrf18St, pVcn331En, pVcn331St, pVcn332En, pVcn332St, pVant18En, pVant18St);
    }

    // 2. Clock buffer
    if (Hw->TopCkGenBase) {
        WfMod32(Hw->TopCkGenBase, 0x1F8UL, 0, 0x00010000UL);
    }

    // 3. ConnSys IF pinmux
    if (Hw->GpioBase && Hw->IoCfgRtBase) {
        WfMod32(Hw->GpioBase, 0x480UL, 0x77777777UL, 0x11111111UL);
        WfMod32(Hw->GpioBase, 0x490UL, 0x00000777UL, 0x00000111UL);
        WfMod32(Hw->IoCfgRtBase, 0x00UL, 0x3FFF8FFFUL, 0x09248249UL);
        WfMod32(Hw->IoCfgRtBase, 0x70UL, 0x0000000AUL, 0x00000000UL);
    }

    // 4. SPM CONN domain power-on (0x1C001000 / 0x1C001E04)
    if (Hw->SpmBase && !spmReleased) {
        WfMod32(Hw->SpmBase, 0x000UL, 0xFFFF0001UL, 0x0B160001UL); // CONSYS_GEN_POWERON_CONFIG_EN
        WfMod32(Hw->SpmBase, 0xE04UL, 0, 0x04UL);
        for (int i = 0; i < 1000; i++) {
            if ((WfRd32(Hw->SpmBase, 0xE04UL) & (1UL << 30)) != 0) break;
            MtkDelayUs(10);
        }
        MtkDelayUs(30);
        WfMod32(Hw->SpmBase, 0xE04UL, 0, 0x08UL);
        for (int i = 0; i < 1000; i++) {
            if ((WfRd32(Hw->SpmBase, 0xE04UL) & (1UL << 31)) != 0) break;
            MtkDelayUs(10);
        }
        WfMod32(Hw->SpmBase, 0xE04UL, 0x10UL, 0);
        WfMod32(Hw->SpmBase, 0xE04UL, 0x02UL, 0);
        MtkDelayUs(10);
        WfMod32(Hw->SpmBase, 0xE04UL, 0, 0x01UL);
        MtkDelayUs(500);
    }

    if (Hw->InfraBusProtBase) {
        if ((WfRd32(Hw->InfraBusProtBase, 0x1CCUL) & 1UL) != 0) {
            WfWr32(Hw->InfraBusProtBase, 0x1C8UL, 0x00000001UL);
            for (int i = 0; i < 1000; i++) {
                if ((WfRd32(Hw->InfraBusProtBase, 0x1CCUL) & 1UL) == 0) break;
                MtkDelayUs(10);
            }
        }
        if ((WfRd32(Hw->InfraBusProtBase, 0x00CUL) & 0x04000000UL) != 0) {
            WfWr32(Hw->InfraBusProtBase, 0x008UL, 0x04000000UL);
            for (int i = 0; i < 1000; i++) {
                if ((WfRd32(Hw->InfraBusProtBase, 0x00CUL) & 0x04000000UL) == 0) break;
                MtkDelayUs(10);
            }
        }
        if ((WfRd32(Hw->InfraBusProtBase, 0x1CCUL) & 2UL) != 0) {
            WfWr32(Hw->InfraBusProtBase, 0x1C8UL, 0x00000002UL);
            for (int i = 0; i < 1000; i++) {
                if ((WfRd32(Hw->InfraBusProtBase, 0x1CCUL) & 2UL) == 0) break;
                MtkDelayUs(10);
            }
        }
        if ((WfRd32(Hw->InfraBusProtBase, 0x00CUL) & 0x02000000UL) != 0) {
            WfWr32(Hw->InfraBusProtBase, 0x008UL, 0x02000000UL);
            for (int i = 0; i < 1000; i++) {
                if ((WfRd32(Hw->InfraBusProtBase, 0x00CUL) & 0x02000000UL) == 0) break;
                MtkDelayUs(10);
            }
        }
        MtkDelayMs(5);
        WifiLog("InfraBusProt cleared: bp1CC=0x%08X bp00C=0x%08X",
            WfRd32(Hw->InfraBusProtBase, 0x1CCUL),
            WfRd32(Hw->InfraBusProtBase, 0x00CUL));
    }

    // 5. Ensure WAKEPU_WF=1 before polling ConnInfra Chip ID == 0x02050403
    WfMod32(cs, WF_REG_WAKEPU_WF, 0, 1UL);
    MtkDelayUs(200);
    BOOLEAN idOk = FALSE;
    for (int i = 0; i < 20; i++) {
        curId = WfRd32(cs, WF_REG_CONN_IP_VER);
        if (curId == WF_CONN_INFRA_CHIP_ID) {
            idOk = TRUE;
            break;
        }
        MtkDelayUs(1500);
    }
    if (!idOk) {
        ULONG dSpm   = Hw->SpmBase ? WfRd32(Hw->SpmBase, 0xE04UL) : 0;
        ULONG dBp1CC = Hw->InfraBusProtBase ? WfRd32(Hw->InfraBusProtBase, 0x1CCUL) : 0;
        ULONG dBp00C = Hw->InfraBusProtBase ? WfRd32(Hw->InfraBusProtBase, 0x00CUL) : 0;
        ULONG dAoC4C = Hw->InfraCfgAoBase ? WfRd32(Hw->InfraCfgAoBase, 0xC4CUL) : 0;
        ULONG dAoC9C = Hw->InfraCfgAoBase ? WfRd32(Hw->InfraCfgAoBase, 0xC9CUL) : 0;
        ULONG dDead  = WfRd32(cs, WF_REG_CSR_DEADFEED_EN);
        ULONG dWkTop = WfRd32(cs, WF_REG_WAKEPU_TOP);
        ULONG dWkWf  = WfRd32(cs, WF_REG_WAKEPU_WF);
        ULONG dWkBt  = WfRd32(cs, WF_REG_WAKEPU_BT);
        ULONG dPwrSt = WfRd32(cs, WF_REG_CONNSYS_PWR_STATES);
        ULONG dPwrC0 = WfRd32(cs, WF_REG_CFG_ON_PWRCTRL0);
        ULONG dPwrC1 = WfRd32(cs, WF_REG_CFG_ON_PWRCTRL1);
        WifiLog("ERROR: ConnInfra Chip ID poll failed (got 0x%08X, expect 0x%08X)", curId, WF_CONN_INFRA_CHIP_ID);
        WifiLog("  DIAG: spmE04=0x%08X bp1CC=0x%08X bp00C=0x%08X aoC4C=0x%08X aoC9C=0x%08X deadfeed=0x%08X wkTop=0x%08X wkWf=0x%08X wkBt=0x%08X pwrSt=0x%08X pwrCtrl0=0x%08X pwrCtrl1=0x%08X",
            dSpm, dBp1CC, dBp00C, dAoC4C, dAoC9C, dDead, dWkTop, dWkWf, dWkBt, dPwrSt, dPwrC0, dPwrC1);
        WfMod32(cs, WF_REG_WAKEPU_WF, 1UL, 0);
        return STATUS_DEVICE_NOT_READY;
    }
    WifiLog("ConnInfra Chip ID OK: 0x%08X", curId);

    // 6. ATF SMC EMI remapping (consys_emi_set_remapping_reg_mt6899_atf)
    ULONGLONG smcRet = MtkSmcCall(0xC2000534ULL, 0x46ULL, 0ULL, 0ULL);
    ULONG mcuRemap = WfRd32(cs, WF_REG_CONN2AP_REMAP_MCU_EMI);
    ULONG wfPeri = WfRd32(cs, WF_REG_CONN2AP_REMAP_WF_PERI);
    WifiLog("ATF SMC64 EMI remap (0xC2000534, 0x46) ret=0x%llX remapMcu=0x%08X wfPeri=0x%08X", smcRet, mcuRemap, wfPeri);
    if ((wfPeri & 0xFFFFFUL) == 0) {
        ULONGLONG smcRet32 = MtkSmcCall(0x82000534ULL, 0x46ULL, 0ULL, 0ULL);
        mcuRemap = WfRd32(cs, WF_REG_CONN2AP_REMAP_MCU_EMI);
        wfPeri = WfRd32(cs, WF_REG_CONN2AP_REMAP_WF_PERI);
        WifiLog("ATF SMC32 EMI remap (0x82000534, 0x46) ret=0x%llX remapMcu=0x%08X wfPeri=0x%08X", smcRet32, mcuRemap, wfPeri);
    }

    // Match consys_init_conninfra_sysram_mt6899_gen: Set conn_von_top_host_ck_req to HW mode
    WfMod32(cs, WF_OFF_CONN_BUS_CR_ON + 0x120UL, 0, 0x3UL);

    // 7. D-die config
    WfWr32(cs, WF_OFF_CONN_RGU_ON + 0x50UL, 0UL);
    WfWr32(cs, WF_OFF_CONN_RGU_ON + 0x54UL, 3UL);
    WfWr32(cs, WF_OFF_CONN_RGU_ON + 0x70UL, 0UL);
    WfWr32(cs, WF_OFF_CONN_RGU_ON + 0x74UL, 1UL);
    WfMod32(cs, WF_OFF_CONN_RGU_ON + 0x00UL, 0xFFFF0040UL, 0x494E0000UL);

    // 8. WT SLP TOP timings (MT6637)
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x70UL, 0x0FFF0FFFUL, 0x0AF40A04UL);
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x74UL, 0x0FFF0FFFUL, 0x00A00090UL);
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x78UL, 0x0FFF0FFFUL, 0x009C008CUL);
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x7CUL, 0x00000FFFUL, 0x00000A08UL);
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x80UL, 0x00000FFFUL, 0x00000094UL);
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x84UL, 0x00000FFFUL, 0x00000A00UL);
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x88UL, 0x0FFF0FFFUL, 0x0AFC0A0CUL);
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x8CUL, 0x00000FFFUL, 0x000000F0UL);
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x90UL, 0x00000FFFUL, 0x000000F4UL);
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x94UL, 0x00000FFFUL, 0x000000FCUL);
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x98UL, 0x00000FFFUL, 0x000000F8UL);

    // 9. MT6637 A-die config + eFuses + PART1/PART2
    // Match connsys_a_die_cfg_mt6899: co_clock_flag=1 (/vendor/firmware/conninfra.cfg) -> write 2 to SYSRAM_SW_CR + 0x3C (0x1805383C)
    WfWr32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x3CUL, 2UL);
    if (Hw->GpioBase) {
        WfMod32(Hw->GpioBase, 0x480UL, 0x00700000UL, 0);
        WfMod32(Hw->GpioBase, 0x160UL, 0, 0x20UL);
        WfMod32(Hw->GpioBase, 0x060UL, 0, 0x20UL);
    }
    WfAdieTopCkEn(Hw, TRUE);
    WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x10UL, 0, 1UL);

    ULONG adieId = 0x66378A00UL;
    if (WfSemaAcquire(Hw, WF_SEMA_RFSPI_INDEX, 1000)) {
        ULONG idVal = 0;
        if (WfSpiTopRead(Hw, 0x2C, &idVal) && ((idVal & 0xFFFF0000UL) == 0x66370000UL)) {
            adieId = idVal;
        }
        WfSemaRelease(Hw, WF_SEMA_RFSPI_INDEX);
    }
    Hw->AdieChipId = adieId;
    WfWr32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x00UL, adieId);
    WifiLog("MT6637 A-Die ID: 0x%08X", adieId);

    if (WfSemaAcquire(Hw, WF_SEMA_RFSPI_INDEX, 1000)) {
        ULONG ef0 = 0, ef1 = 0, ef2 = 0, ef3 = 0;
        ULONG ef4 = 0, ef5 = 0, ef6 = 0, ef7 = 0;
        BOOLEAN valid0 = FALSE, valid1 = FALSE;
        (VOID)WfSpiTopWrite(Hw, 0x64, 0x7700UL);
        (VOID)WfSpiTopWrite(Hw, 0xBC, 0x0021UL);
        WfMod32(cs, WF_OFF_CONN_RF_SPI_MST + 0x0CUL, 0x8100UL, 0);
        WfWr32(cs, WF_OFF_CONN_THERM_CTL + 0x18UL, 0x50305A00UL);

        // Bank 0 (addr 0x000) -> SYSRAM_SW_CR + 0x04..0x10
        ULONG st0 = WfAdieKickEfuse(Hw, 0x000, &valid0);
        if (valid0) {
            (VOID)WfSpiTopRead(Hw, 0x130, &ef0);
            (VOID)WfSpiTopRead(Hw, 0x134, &ef1);
            (VOID)WfSpiTopRead(Hw, 0x138, &ef2);
            (VOID)WfSpiTopRead(Hw, 0x13C, &ef3);
        }
        WfWr32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x04UL, ef0);
        WfWr32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x08UL, ef1);
        WfWr32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x0CUL, ef2);
        WfWr32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x10UL, ef3);

        // connsys_a_die_thermal_cal_adie6637_conf_mt6899_gen
        if (valid0) {
            if ((ef1 & (1UL << 7)) != 0) {
                (VOID)WfSpiTopMod(Hw, 0x34, (0xFUL << 12), ((ef1 >> 3) & 0xFUL) << 12);
                (VOID)WfSpiTopMod(Hw, 0x38, (0x7UL << 23), (ef1 & 0x7UL) << 23);
            }
            if ((ef1 & (1UL << 15)) != 0) {
                (VOID)WfSpiTopMod(Hw, 0x38, (0x3UL << 26), ((ef1 >> 13) & 0x3UL) << 26);
            }
        }

        // Bank 1 (addr 0x1D0) -> SYSRAM_SW_CR + 0x48..0x54
        ULONG st1 = WfAdieKickEfuse(Hw, 0x1D0, &valid1);
        if (valid1) {
            (VOID)WfSpiTopRead(Hw, 0x130, &ef4);
            (VOID)WfSpiTopRead(Hw, 0x134, &ef5);
            (VOID)WfSpiTopRead(Hw, 0x138, &ef6);
            (VOID)WfSpiTopRead(Hw, 0x13C, &ef7);
        }
        WfWr32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x48UL, ef4);
        WfWr32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x4CUL, ef5);
        WfWr32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x50UL, ef6);
        WfWr32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x54UL, ef7);

        (VOID)WfSpiTopWrite(Hw, 0x380, 0x000E8002UL);
        (VOID)WfSpiTopWrite(Hw, 0x390, 0x000E8002UL);
        (VOID)WfSpiTopWrite(Hw, 0x384, 0x00002008UL);
        (VOID)WfSpiTopWrite(Hw, 0x394, 0x00002008UL);
        (VOID)WfSpiTopWrite(Hw, 0x358, 0x000F000BUL);
        (VOID)WfSpiTopWrite(Hw, 0xDF8, 0x000C000CUL);
        (VOID)WfSpiTopWrite(Hw, 0x304, 0x00020003UL);
        (VOID)WfSpiTopWrite(Hw, 0x308, 0x0001000BUL);
        (VOID)WfSpiTopWrite(Hw, 0x430, 0x00010004UL);
        (VOID)WfSpiTopWrite(Hw, 0x438, 0x00020003UL);
        (VOID)WfSpiTopWrite(Hw, 0xFFC, 0x00150008UL);
        BOOLEAN okB04 = WfSpiTopWrite(Hw, 0xB04, 0x88000000UL);
        (VOID)WfSpiTopWrite(Hw, 0xB08, 0x00000000UL);
        (VOID)WfSpiTopWrite(Hw, 0xB18, 0x00000000UL);
        (VOID)WfSpiTopWrite(Hw, 0x070, 0x00000005UL);
        (VOID)WfSpiTopWrite(Hw, 0x160, 0x00000035UL);
        (VOID)WfSpiTopWrite(Hw, 0x00C, 0xA6AAAA44UL);
        (VOID)WfSpiTopWrite(Hw, 0x344, 0x0000E008UL);
        (VOID)WfSpiTopWrite(Hw, 0x374, 0x0000E008UL);
        (VOID)WfSpiTopWrite(Hw, 0x754, 0x000E440AUL);
        (VOID)WfSpiTopWrite(Hw, 0x758, 0x000E401AUL);
        WfSemaRelease(Hw, WF_SEMA_RFSPI_INDEX);
        WifiLog("MT6637 eFuses B0(v=%u st=0x%08X): %08X %08X %08X %08X | B1(v=%u st=0x%08X): %08X %08X %08X %08X B04_ok=%u",
            valid0 ? 1 : 0, st0, ef0, ef1, ef2, ef3,
            valid1 ? 1 : 0, st1, ef4, ef5, ef6, ef7, okB04 ? 1 : 0);
    }
    WfAdieTopCkEn(Hw, FALSE);
    if (Hw->GpioBase) {
        WfMod32(Hw->GpioBase, 0x480UL, 0x00700000UL, 0x00100000UL);
    }

    // Match connsys_wt_slp_top_power_saving_ctrl_adie6637_sleep_mode_3_mt6899_gen (MT6637 E2)
    WfMod32(cs, WF_OFF_CONN_WT_SLP + 0x04UL, 0x1FUL, 0x07UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x10UL, 0x0000A03CUL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x14UL, 0x0000A03CUL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x18UL, 0x0000AB00UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x1CUL, 0x0000AB00UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x20UL, 0x0000AB00UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x24UL, 0x0000A0C8UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x28UL, 0x0000AA00UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x30UL, 0x00000000UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x34UL, 0x00000000UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x38UL, 0xC0000000UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x3CUL, 0xF8000000UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x40UL, 0xFC000000UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x44UL, 0x00000000UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x48UL, 0xFFFFFFFFUL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x50UL, 0x57400000UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x54UL, 0x57400000UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x58UL, 0x00000000UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x5CUL, 0x00000000UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x60UL, 0xC4000000UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x64UL, 0x00000001UL);
    WfWr32(cs, WF_OFF_CONN_WT_SLP + 0x68UL, 0xFFFFFFFFUL);
    WifiLog("SYSRAM_SW_CR: id=0x%08X coClk=0x%08X wtSlp04=0x%08X wtSlp10=0x%08X wtSlp50=0x%08X",
        WfRd32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x00UL),
        WfRd32(cs, WF_OFF_CONN_SYSRAM_SW_CR + 0x3CUL),
        WfRd32(cs, WF_OFF_CONN_WT_SLP + 0x04UL),
        WfRd32(cs, WF_OFF_CONN_WT_SLP + 0x10UL),
        WfRd32(cs, WF_OFF_CONN_WT_SLP + 0x50UL));

    // 10. AFE WBG calibration
    if (WfSemaAcquire(Hw, WF_SEMA_RFSPI_INDEX, 1000)) {
        (VOID)WfSpiTopWrite(Hw, 0x070, 0x80000000UL);
        WfSemaRelease(Hw, WF_SEMA_RFSPI_INDEX);
    }
    WfMod32(cs, WF_OFF_CONN_AFE_CTL + 0x00UL, 0, 1UL);
    MtkDelayUs(60);
    WfMod32(cs, WF_OFF_CONN_AFE_CTL + 0x00UL, 1UL, 0);
    WfMod32(cs, WF_OFF_CONN_AFE_CTL + 0x08UL, 0, 0x00200000UL);
    MtkDelayUs(60);
    WfMod32(cs, WF_OFF_CONN_AFE_CTL + 0x08UL, 0, 0x00100000UL);
    MtkDelayUs(60);
    WfMod32(cs, WF_OFF_CONN_AFE_CTL + 0x00UL, 0, 0x00380000UL);
    MtkDelayUs(600);
    WfMod32(cs, WF_OFF_CONN_AFE_CTL + 0x00UL, 0x00380000UL, 0);
    WfMod32(cs, WF_OFF_CONN_AFE_CTL + 0x08UL, 0x00300000UL, 0);
    if (WfSemaAcquire(Hw, WF_SEMA_RFSPI_INDEX, 1000)) {
        (VOID)WfSpiTopWrite(Hw, 0x070, 0x00000005UL);
        WfSemaRelease(Hw, WF_SEMA_RFSPI_INDEX);
    }

    // 11. 26 MHz XTAL PLL init
    WfMod32(cs, WF_OFF_CONN_AFE_CTL + 0xF4UL, 0x7FFF7FFFUL, 0x03140521UL);
    WfMod32(cs, WF_OFF_CONN_AFE_CTL + 0x04UL, 0x000300CFUL, 0x00030047UL);
    WfMod32(cs, WF_OFF_CONN_AFE_CTL + 0x0CUL, 0x00078000UL, (0x0DUL << 15));

    // 12. Low-Power setting & cmdbt download
    WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x200UL, 0x000FF000UL, 0x000D1000UL);
    if (Hw->RcMode) {
        WfWr32(cs, WF_OFF_CONN_CFG_ON + 0x354UL, 0x02080706UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x350UL, 0x8000UL, 0);
        WfWr32(cs, WF_OFF_CONN_CFG_ON + 0x364UL, 0x02080706UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x360UL, 0x8000UL, 0);
        WfWr32(cs, WF_OFF_CONN_CFG_ON + 0x374UL, 0x02080706UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x370UL, 0x8000UL, 0);
        WfWr32(cs, WF_OFF_CONN_CFG_ON + 0x384UL, 0x02080706UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x380UL, 0x8000UL, 0);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x388UL, 0, 0x4000UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x394UL, 0xFFUL, 6UL);
        WfWr32(cs, WF_OFF_CONN_CFG_ON + 0x390UL, 0x07080001UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x388UL, 0x100UL, 0);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x348UL, 0, 8UL);
        MtkDelayUs(30);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x348UL, 0, 7UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x340UL, 0, 0x70UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x348UL, 0, 0x100000UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x340UL, 0x80000001UL, 0);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x300UL, 0x00FFFFFFUL, 0x00080706UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x304UL, 0x00010000UL, 0);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x340UL, 0, 0x40000000UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x348UL, 0, 0xF0UL);
    } else {
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x340UL, 0x80UL, 0);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x300UL, 0x00FFFFFFUL, 0x00080706UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x304UL, 0x00010000UL, 0);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x388UL, 0, 0x4000UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x394UL, 0xFFUL, 6UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x390UL, 0xFFFF0000UL, 0x07080000UL);
        WfMod32(cs, WF_OFF_CONN_CFG_ON + 0x388UL, 0x100UL, 0);
    }

    WfMod32(cs, WF_OFF_CONN_RGU_ON + 0x20UL, 0xFFFF0040UL, 0x42540000UL);
    WfMod32(cs, WF_OFF_CONN_RGU_ON + 0x10UL, 0xFFFF0040UL, 0x57460000UL);
    WfMod32(cs, WF_OFF_CONN_CFG + 0x100UL, 0, 0x40000UL);
    WfMod32(cs, WF_OFF_CONN_CFG + 0x100UL, 0x00007FF0UL, 0x00003FF0UL);
    WfMod32(cs, WF_OFF_CONN_CFG + 0x100UL, 0, 0x8000UL);
    WfMod32(cs, WF_OFF_CONN_BUS_CR_ON + 0x110UL, 0, 0x14000UL);
    WfMod32(cs, WF_OFF_CONN_BUS_CR_ON + 0x104UL, 0, 0x14000UL);
    WfMod32(cs, WF_OFF_CONN_BUS_CR + 0x374UL, 0, 0x0C63UL);
    WfMod32(cs, WF_OFF_CONN_BUS_CR + 0x24UL, (0xFFUL << 3), (0x4DUL << 3));
    WfMod32(cs, WF_OFF_CONN_BUS_CR + 0x24UL, 0, 1UL);
    WfMod32(cs, WF_OFF_CONN_BUS_CR_ON + 0x38UL, (0xFFUL << 3), (0x31UL << 3));
    WfMod32(cs, WF_OFF_CONN_BUS_CR_ON + 0x38UL, 0, 1UL);
    WfMod32(cs, WF_OFF_CONN_BUS_CR_ON + 0x24UL, (0xFFUL << 3), (0x93UL << 3));
    WfMod32(cs, WF_OFF_CONN_BUS_CR_ON + 0x24UL, 0, 1UL);

    WfMod32(cs, WF_OFF_CONN_OFF_DBG_AO + 0x00UL, 0, 0x200UL);
    WfMod32(cs, WF_OFF_CONN_OFF_DBG_AO + 0x00UL, 0xFFFF0000UL, 0x11DF0000UL);
    WfMod32(cs, WF_OFF_CONN_OFF_DBG_AO + 0x00UL, 0, 0x1CUL);
    WfMod32(cs, WF_OFF_CONN_OFF_DBG_AO + 0x00UL, 0x200UL, 0);

    WfMod32(cs, WF_OFF_CONN_CLKGEN_TOP + 0x00UL, 0, 1UL);
    WfMod32(cs, WF_OFF_CONN_CLKGEN_TOP + 0x04UL, 0, 1UL);
    WfMod32(cs, WF_OFF_CONN_CLKGEN_TOP + 0x08UL, 0, 1UL);
    WfMod32(cs, WF_OFF_CONN_CLKGEN_TOP + 0x0CUL, 0, 1UL);
    WfMod32(cs, WF_OFF_CONN_CLKGEN_TOP + 0x38UL, 0x80UL, 0x50UL);
    WfMod32(cs, WF_OFF_CONN_RF_SPI_MST + 0x320UL, 0x3000UL, 0x1FFUL);
    WfMod32(cs, WF_OFF_CONN_HOST_CSR_TOP + 0x380UL, 0, 0x80000001UL);
    WfWr32(cs, WF_OFF_CONN_CLKGEN_TOP + 0x64UL, 0xFFFFFFFFUL);
    WfMod32(cs, WF_OFF_CONN_CLKGEN_TOP + 0x74UL, 0, 0xFFFFUL);
    WfMod32(cs, WF_OFF_CONN_CLKGEN_TOP + 0x50UL, 1UL, 0);
    WfWr32(cs, WF_OFF_CONN_CFG + 0x50UL, 0x18050200UL);

    for (ULONG i = 0; i < 1024; i++) {
        WfWr32(cs, WF_OFF_CONN_SYSRAM + (i * 4UL), g_CmdbtDwnValueAryMt6899[i]);
    }
    // Keep WAKEPU_WF=1 held before enabling HW dsleep so ConnInfra stays awake through XO_BUF and WFSYS power-on
    WfMod32(cs, WF_REG_WAKEPU_WF, 0, 1UL);
    WfMod32(cs, WF_REG_CFG_ON_PWRCTRL0, 0, 0x41UL);

    Hw->ConnInfraPowered = TRUE;
    WifiLog("ConnInfra cold power-on complete (cmdbt 1024 dwords written)");
    return STATUS_SUCCESS;
}

static NTSTATUS WfHwEnableWifiXoBuf(_Inout_ PWIFI_HW_REGS Hw) {
    // mt6899_pos_gen.c: turn on WF XO_BUF under RFSPI semaphore 12
    WfAdieTopCkEn(Hw, TRUE);
    BOOLEAN got = WfSemaAcquire(Hw, WF_SEMA_RFSPI_INDEX, 1000);
    if (got) {
        BOOLEAN ok2 = WfSpiTopWrite(Hw, WF_ATOP_RG_TOP_XO_2, 0xFE000000UL);
        BOOLEAN ok3 = WfSpiTopWrite(Hw, WF_ATOP_RG_TOP_XO_3, 0xE0000000UL);
        WfSemaRelease(Hw, WF_SEMA_RFSPI_INDEX);
        WifiLog("WF XO_BUF enabled: XO_2(0xB04)=0xFE000000 (%u) XO_3(0xB08)=0xE0000000 (%u)", ok2, ok3);
    } else {
        WifiLog("WARN: Could not acquire RFSPI sema 12 for XO_BUF");
    }
    WfAdieTopCkEn(Hw, FALSE);

    // Mark CONNDRV_TYPE_WIFI UP in conn_infra_sysram_sw_cr + 0x34
    if (WfSemaAcquire(Hw, WF_SEMA_COMMON_SYSRAM_INDEX, 1000)) {
        WfMod32(Hw->ConnSysBase, WF_REG_SYSRAM_RADIO_STATUS, 0, WF_CONNDRV_TYPE_WIFI_BIT);
        WfSemaRelease(Hw, WF_SEMA_COMMON_SYSRAM_INDEX);
    } else {
        WfMod32(Hw->ConnSysBase, WF_REG_SYSRAM_RADIO_STATUS, 0, WF_CONNDRV_TYPE_WIFI_BIT);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS WfHwWakeUpConnInfraOff(_In_ PWIFI_HW_REGS Hw) {
    PUCHAR cs = Hw->ConnSysBase;
    WfMod32(cs, WF_REG_WAKEPU_WF, 0, 1UL);
    MtkDelayUs(200);

    ULONG val = 0;
    BOOLEAN ok = FALSE;
    for (int i = 0; i < 20; i++) {
        val = WfRd32(cs, WF_REG_CONN_IP_VER);
        if (val == WF_CONN_INFRA_CHIP_ID) {
            ok = TRUE;
            break;
        }
        MtkDelayUs(1000);
    }
    if (!ok) {
        WifiLog("ERROR: wake_up_conninfra_off IP_VER failed: 0x%08X", val);
        return STATUS_DEVICE_NOT_READY;
    }

    ok = FALSE;
    for (int i = 0; i < 20; i++) {
        val = WfRd32(cs, WF_REG_CFG_ON_PWRCTRL1);
        if ((val & (1UL << 16)) != 0) {
            ok = TRUE;
            break;
        }
        MtkDelayUs(500);
    }
    if (!ok) {
        WifiLog("ERROR: wake_up_conninfra_off cmdbt restore ready failed: 0x%08X", val);
        return STATUS_DEVICE_NOT_READY;
    }
    return STATUS_SUCCESS;
}

static VOID WfHwSetMonflgMailbox(_In_ PWIFI_HW_REGS Hw) {
    WfMod32(Hw->ConnSysBase, WF_REG_WF_MONFLG_EN, 0, 1UL);
    WfMod32(Hw->ConnSysBase, WF_REG_WF_MONFLG_SEL, 0x1FUL, 0x0CUL);
}

static VOID WfHwWfsysPowerOff(_Inout_ PWIFI_HW_REGS Hw) {
    if (!Hw || !Hw->ConnSysBase) return;
    PUCHAR cs = Hw->ConnSysBase;
    ULONG val = 0;

    WifiLog("WFSYS power-off start (wf_pwr_off_consys_mcu)");
    (VOID)WfHwWakeUpConnInfraOff(Hw);

    // 1. Turn on conn_infra <-> wfsys / wfdma2conn bus sleep protect
    WfMod32(cs, WF_REG_CFG_ON_WF_SLP_CTRL, 0, 1UL);

    // 2. Poll WFDMA2CONN AXI RX sleep protect ready (0x18001444 bit 25 == 1)
    BOOLEAN ok = FALSE;
    for (int i = 0; i < 100; i++) {
        val = WfRd32(cs, WF_REG_CFG_ON_WF_SLP_STATUS);
        if ((val & (1UL << 25)) != 0) { ok = TRUE; break; }
        MtkDelayUs(500);
    }
    if (!ok) {
        WifiLog("WARN: WFDMA2CONN slpprot on timeout: 0x18001444=0x%08X", val);
    }

    // 3. Poll WF2CONN sleep protect ready/hw_en (0x18001444 bits 31|30 != 0)
    ok = FALSE;
    for (int i = 0; i < 100; i++) {
        val = WfRd32(cs, WF_REG_CFG_ON_WF_SLP_STATUS);
        if ((val & ((1UL << 31) | (1UL << 30))) != 0) { ok = TRUE; break; }
        MtkDelayUs(500);
    }
    if (!ok) {
        WifiLog("WARN: WF2CONN slpprot on timeout: 0x18001444=0x%08X", val);
    }

    // 4. Turn off wfsys_top_on (key 0x5746, bit 7 = 0)
    val = WfRd32(cs, WF_REG_RGU_WFSYS_PWR_CTL);
    val &= ~0xFFFF0080UL;
    val |= 0x57460000UL;
    WfWr32(cs, WF_REG_RGU_WFSYS_PWR_CTL, val);

    // 5. Poll wfsys_rgu_off_hreset_rst_b (0x18060A10 bit 30 == 0)
    ok = FALSE;
    for (int i = 0; i < 40; i++) {
        val = WfRd32(cs, WF_REG_CONNSYS_PWR_STATES);
        if ((val & (1UL << 30)) == 0) { ok = TRUE; break; }
        MtkDelayUs(500);
    }
    WifiLog("WFSYS top_on off poll ok=%u pwrCtl=0x%08X pwrSt=0x%08X",
        ok ? 1 : 0, WfRd32(cs, WF_REG_RGU_WFSYS_PWR_CTL), val);

    // 6. Release WFSYS semaphore on MT6899 (0x18000158[0] 0 -> 1)
    WfMod32(cs, WF_REG_RGU_SEMA_M0_SW_RST_B, 1UL, 0);
    WfMod32(cs, WF_REG_RGU_SEMA_M0_SW_RST_B, 0, 1UL);

    // 7. Clear CCIF4 AP2WF ACK (0x1803D014[7:0] = 0xFF)
    WfMod32(cs, WF_REG_CCIF4_AP2WF_ACK, 0, 0xFFUL);

    // 8. Disable A-die top_ck_en_1 (0x18003124)
    val = WfRd32(cs, WF_REG_WT_SLP_TOP_CK_1);
    MtkDelayUs(50);
    WfMod32(cs, WF_REG_WT_SLP_TOP_CK_1, 1UL, 0);
    ok = FALSE;
    for (int i = 0; i < 100; i++) {
        val = WfRd32(cs, WF_REG_WT_SLP_TOP_CK_1);
        if ((val & (1UL << 1)) == 0) { ok = TRUE; break; }
        MtkDelayUs(500);
    }
    if (!ok) {
        WifiLog("WARN: A-die top_ck_en_1 off timeout: 0x18003124=0x%08X", val);
    }

    // 9. Clear wf_emi_req (bit 0) and wf_infra_req (bit 5) on EMI_CTL_WF (0x18011114)
    WfMod32(cs, WF_REG_EMI_CTL_WF, 0, 0x01UL);
    WfMod32(cs, WF_REG_EMI_CTL_WF, 0x01UL, 0);
    WfMod32(cs, WF_REG_EMI_CTL_WF, 0, 0x20UL);
    WfMod32(cs, WF_REG_EMI_CTL_WF, 0x20UL, 0);

    // 10. PTA clocks off
    WfWr32(cs, WF_REG_CLKGEN_COEX0_CLR, 0x01010101UL);
    WfWr32(cs, WF_REG_CLKGEN_COEX1_CLR, 0x00000101UL);

    // 11. Release conn_infra off force on
    WfMod32(cs, WF_REG_WAKEPU_WF, 1UL, 0);

    Hw->WfsysPowered = FALSE;
    Hw->DriverOwned = FALSE;
    MtkDelayMs(10);
    WifiLog("WFSYS power-off DONE (pwrCtl=0x%08X pwrSt=0x%08X)",
        WfRd32(cs, WF_REG_RGU_WFSYS_PWR_CTL),
        WfRd32(cs, WF_REG_CONNSYS_PWR_STATES));
}

static NTSTATUS WfHwWfsysPowerOn(_Inout_ PWIFI_HW_REGS Hw) {
    PUCHAR cs = Hw->ConnSysBase;
    PUCHAR wf = Hw->WfsysBase;
    ULONG val = 0;

    WifiLog("WFSYS power-on start (wf_pwr_on_consys_mcu)");

    NTSTATUS st = WfHwWakeUpConnInfraOff(Hw);
    if (!NT_SUCCESS(st)) {
        return st;
    }

    ULONG prePwrCtl = WfRd32(cs, WF_REG_RGU_WFSYS_PWR_CTL);
    ULONG prePwrSt  = WfRd32(cs, WF_REG_CONNSYS_PWR_STATES);
    ULONG preMisc   = WfRd32(cs, WF_REG_CONN_ON_MISC);
    ULONG preLpctl  = WfRd32(cs, WF_REG_LPCTL_BN0);
    WifiLog("WFSYS pre-state: pwrCtl=0x%08X pwrSt=0x%08X onMisc=0x%08X lpctl=0x%08X",
        prePwrCtl, prePwrSt, preMisc, preLpctl);
    if ((prePwrCtl & (1UL << 7)) != 0 || (prePwrSt & (1UL << 30)) != 0) {
        WifiLog("WFSYS already powered on (stale/warm state) -> power-cycling OFF first");
        WfHwWfsysPowerOff(Hw);
        st = WfHwWakeUpConnInfraOff(Hw);
        if (!NT_SUCCESS(st)) {
            return st;
        }
    }

    // 1. PTA clocks on
    WfWr32(cs, WF_REG_CLKGEN_COEX0_SET, 0x01010101UL);
    WfWr32(cs, WF_REG_CLKGEN_COEX1_SET, 0x00000101UL);

    // 2. Assert WM CPU SW reset
    WfMod32(cs, WF_REG_RGU_WFSYS_CPU_RST_B, 1UL, 0);

    // 3. Clear conn_infra <-> wfsys sleep protect
    WfMod32(cs, WF_REG_CFG_ON_WF_SLP_CTRL, 1UL, 0);

    // 4. Turn on wfsys_top_on (key 0x5746, bit 7 = 1)
    val = WfRd32(cs, WF_REG_RGU_WFSYS_PWR_CTL);
    val &= ~0xFFFF0080UL;
    val |= (0x57460000UL | (1UL << 7));
    WfWr32(cs, WF_REG_RGU_WFSYS_PWR_CTL, val);

    // 5. Poll wfsys_rgu_off_hreset_rst_b (0x18060A10 bit 30)
    BOOLEAN ok = FALSE;
    for (int i = 0; i < 40; i++) {
        val = WfRd32(cs, WF_REG_CONNSYS_PWR_STATES);
        if ((val & (1UL << 30)) != 0) { ok = TRUE; break; }
        MtkDelayUs(500);
    }
    if (!ok) {
        WifiLog("ERROR: Polling wfsys rgu off failed: 0x18060A10=0x%08X", val);
        WfHwDumpDebug(Hw, "RGU_FAIL");
        return STATUS_DEVICE_NOT_READY;
    }

    // 6. Poll conn2wf/wf2conn sleep protect off (0x18001444 bits 29 & 31 == 0)
    ok = FALSE;
    for (int i = 0; i < 100; i++) {
        val = WfRd32(cs, WF_REG_CFG_ON_WF_SLP_STATUS);
        if ((val & ((1UL << 29) | (1UL << 31))) == 0) { ok = TRUE; break; }
        MtkDelayUs(500);
    }
    if (!ok) {
        WifiLog("ERROR: WFSYS sleep protect off failed: 0x18001444=0x%08X", val);
        WfHwDumpDebug(Hw, "SLP_FAIL");
        return STATUS_DEVICE_NOT_READY;
    }

    // 7. Poll WFDMA2CONN AXI TX/RX sleep protect off (0x184C300C bits 23 & 21 == 0)
    for (int i = 0; i < 100; i++) {
        val = WfRd32(wf, WF_OFF_TOP_SLPPROT_ON + 0x0CUL);
        if ((val & ((1UL << 23) | (1UL << 21))) == 0) break;
        MtkDelayUs(500);
    }
    if ((val & ((1UL << 23) | (1UL << 21))) != 0) {
        WifiLog("ERROR: WFDMA2CONN slpprot off failed: 0x184C300C=0x%08X", val);
        WfHwDumpDebug(Hw, "WFSLP_FAIL");
        return STATUS_DEVICE_NOT_READY;
    }

    // 8. Poll WFSYS IP version (0x184B0010 == 0x02040100)
    ok = FALSE;
    for (int i = 0; i < 20; i++) {
        val = WfRd32(wf, WF_OFF_TOP_CFG + 0x10UL);
        if (val == WF_WFSYS_IP_VERSION) { ok = TRUE; break; }
        MtkDelayUs(500);
    }
    Hw->WfIpVersion = val;
    WifiLog("WFSYS IP version (0x184B0010): 0x%08X (expect 0x%08X, match=%u)", val, WF_WFSYS_IP_VERSION, ok ? 1 : 0);
    if (val == 0 || val == 0xFFFFFFFFUL || (val & 0xFFFF0000UL) == 0xDEAD0000UL) {
        WfHwDumpDebug(Hw, "WFVER_BAD");
        return STATUS_DEVICE_NOT_READY;
    }

    // 9. WFSYS bus timeout + debug_ctrl_ao remap (0x184F0440, 0x18400120, 0x18500000/0C)
    WfMod32(wf, WF_OFF_MCU_CONFG_LS + 0x440UL, 0xFFUL, 0x03UL);
    WfMod32(wf, WF_OFF_MCU_CONFG_LS + 0x440UL, 0, (1UL << 28) | (1UL << 31));
    WfWr32(wf, WF_OFF_MCU_BUS_CR + 0x120UL, 0x810F0000UL);
    WfMod32(wf, WF_OFF_REMAP0 + 0x00UL, 0, (1UL << 3));
    WfMod32(wf, WF_OFF_REMAP0 + 0x00UL, 0, (1UL << 9));
    WfMod32(wf, WF_OFF_REMAP0 + 0x00UL, (1UL << 9), 0);
    WfMod32(wf, WF_OFF_REMAP0 + 0x00UL, 0xFFFF0000UL, 0x04F50000UL);
    WfMod32(wf, WF_OFF_REMAP0 + 0x0CUL, 0, 0x00000100UL);
    WfMod32(wf, WF_OFF_REMAP0 + 0x00UL, 0, (1UL << 4) | (1UL << 3) | (1UL << 2));

    WfHwSetMonflgMailbox(Hw);

    // 10. De-assert WM CPU SW reset
    WfMod32(cs, WF_REG_RGU_WFSYS_CPU_RST_B, 0, 1UL);

    // 11. Poll ROM done 0x1D1E in 0x18060B10 (up to 1000 ms)
    ok = FALSE;
    for (int i = 0; i < 1000; i++) {
        val = WfRd32(cs, WF_REG_WF_MONFLG_OUT);
        if (val == WF_CONNSYS_ROM_DONE_CHECK) {
            ok = TRUE;
            WifiLog("WFSYS ROM ready 0x1D1E after %d ms!", i);
            break;
        }
        MtkDelayUs(1000);
    }
    if (!ok) {
        WifiLog("ERROR: WFSYS ROM ready timeout! 0x18060B10=0x%08X", val);
        WfHwDumpDebug(Hw, "ROM_TIMEOUT");
        return STATUS_DEVICE_NOT_READY;
    }

    // 12. Release conn_infra off force on
    WfMod32(cs, WF_REG_WAKEPU_WF, 1UL, 0);

    // 13. Coex PCCIF on (clear bits 16:18 on infracfg_ao + 0xBF0)
    if (Hw->InfraCfgAoBase) {
        WfWr32(Hw->InfraCfgAoBase, 0xBF0UL, 0x00070000UL);
    }

    Hw->WfsysPowered = TRUE;
    WifiLog("WFSYS power-on DONE (onMisc=0x%08X lpctl=0x%08X wmPc=0x%08X gloCfg=0x%08X busHangIrq=0x%08X)",
        WfRd32(cs, WF_REG_CONN_ON_MISC),
        WfRd32(cs, WF_REG_LPCTL_BN0),
        WfRd32(cs, WF_REG_DBG_WM_PC),
        WfRd32(cs, WF_OFF_WFDMA_HOST_DMA0 + 0x208UL),
        WfRd32(cs, WF_REG_DBG_BUS_HANG_IRQ));
    return STATUS_SUCCESS;
}

static NTSTATUS WfHwAcquireDriverOwn(_Inout_ PWIFI_HW_REGS Hw) {
    PUCHAR cs = Hw->ConnSysBase;
    ULONG val = WfRd32(cs, WF_REG_LPCTL_BN0);
    if ((val & WF_LPCR_OWNER_STATE_SYNC) == 0) {
        Hw->DriverOwned = TRUE;
        WifiLog("Driver Own already held (LPCTL=0x%08X)", val);
        return STATUS_SUCCESS;
    }

    WfWr32(cs, WF_REG_LPCTL_BN0, WF_LPCR_HOST_CLR_OWN);
    for (int i = 0; i < 500; i++) {
        if (i > 0 && (i % 50) == 0) {
            WfWr32(cs, WF_REG_LPCTL_BN0, WF_LPCR_HOST_CLR_OWN);
        }
        val = WfRd32(cs, WF_REG_LPCTL_BN0);
        if ((val & WF_LPCR_OWNER_STATE_SYNC) == 0) {
            Hw->DriverOwned = TRUE;
            WifiLog("Driver Own acquired after %d ms (LPCTL=0x%08X)", i, val);
            return STATUS_SUCCESS;
        }
        MtkDelayUs(1000);
    }
    WifiLog("ERROR: Driver Own timeout (LPCTL=0x%08X)", val);
    WfHwDumpDebug(Hw, "LPOWN_TIMEOUT");
    return STATUS_DEVICE_NOT_READY;
}

static NTSTATUS WfHwPowerOn(_Inout_ PWIFI_HW_REGS Hw) {
    NTSTATUS st = WfHwConnInfraPowerOn(Hw);
    if (!NT_SUCCESS(st)) return st;

    WfHwVerifyRoEmi(Hw);

    st = WfHwEnableWifiXoBuf(Hw);
    if (!NT_SUCCESS(st)) return st;

    st = WfHwWfsysPowerOn(Hw);
    if (!NT_SUCCESS(st)) return st;

    // Match soc7_0_McuInit (soc7_0.c:2118-2125): SET_OWN -> CLR_OWN handshake
    ULONG lpctlPre = WfRd32(Hw->ConnSysBase, WF_REG_LPCTL_BN0);
    if ((lpctlPre & WF_LPCR_OWNER_STATE_SYNC) == 0) {
        WfWr32(Hw->ConnSysBase, WF_REG_LPCTL_BN0, WF_LPCR_HOST_SET_OWN);
        MtkDelayUs(200);
        ULONG lpctlPost = WfRd32(Hw->ConnSysBase, WF_REG_LPCTL_BN0);
        WifiLog("soc7_0_McuInit: SET_OWN -> LPCTL=0x%08X (was 0x%08X)", lpctlPost, lpctlPre);
    }

    st = WfHwAcquireDriverOwn(Hw);
    if (!NT_SUCCESS(st)) return st;

    return STATUS_SUCCESS;
}

#ifdef __cplusplus
}
#endif

#endif // _MT6899_WIFI_HW_H_
