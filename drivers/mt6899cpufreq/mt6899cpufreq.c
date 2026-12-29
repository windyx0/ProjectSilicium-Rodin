#include <ntddk.h>
#include <stdarg.h>
#include <ntstrsafe.h>
#include <wdf.h>
#include "mt6899_hw.h"

#define MT6899_CPUFREQ_TAG 'fpCM'

// Verified offsets from CpuFreqDxe.c, mediatek-cpufreq-hw.ko, fdt.dts, DSDT.asl:
// ACPI _CRS: Mem0 = 0x0C0DD000 (0x2000), Mem1 = 0x0C068000 (0x1000), Mem2 = 0x0011B000 (0x2000)
#define OFF_PD0                 0x0360UL
#define OFF_PD1                 0x0480UL
#define OFF_PD2                 0x05A0UL
#define OFF_FREQ_MODE           0x081CUL
#define OFF_FDVFS_SIG           0x1474UL
#define OFF_CUR_FREQ_BASE       0x16D0UL  // CSRAM (0x0C0DD350) + 0x1380 = 0x0C0DE6D0 (8 x u32)

#define REG_FREQ_LUT_TABLE      0x0000UL
#define REG_FREQ_ENABLE         0x0084UL
#define REG_FREQ_PERF_STATE     0x0088UL
#define REG_FREQ_HW_STATE       0x008CUL

#define OFF_FDVFS_BASE          0x0200UL  // 0x0C068200 (CPU 0..7 steps @ +cpu*4)
#define OFF_FDVFS_CCI           0x0220UL  // 0x0C068220 (CCI/DSU steps)

#define OFF_CSRAM_SYS_MAGIC     0x0C00UL  // 0x0011BC00 == 0x55AA55AA
#define OFF_CSRAM_SYS_EN        0x0C9CUL  // 0x0011BC9C != 0

// Verified MT6899 LVTS + Efuse (soc_temp_lvts.ko & fdt.dts)
#define MT6899_EFUSE_PHYS       0x11F10000ULL
#define MT6899_EFUSE_MAP_LEN    0x1000UL
#define EFUSE_LVTS_DATA1_OFF    0x01E8UL // Verified on rodin HW (matches atag,devinfo[0x310..0x340]): w0=golden_temp, w1..12=24 count_r
#define LVTS_MSRCTL0_0          0x0090UL
#define LVTS_DEF_GOLDEN_TEMP    60UL
#define LVTS_DEF_GOLDEN_TEMP_HT 170UL
#define LVTS_DEF_COUNT_R        14437UL
#define LVTS_TC_COUNT           6UL
#define LVTS_SENSOR_COUNT       24UL

#define DOMAIN_COUNT            3
#define CPU_COUNT               8
#define MAX_LUT_ENTRIES         32
#define GOV_PERIOD_MS           100UL
#define DOWN_HYST_TICKS         3UL       // 300 ms hold before stepping down
#define TH_DOWN_HOLD_TICKS      10UL      // 1.0 s hold before relaxing thermal cap
#define DIAG_INTERVAL_TICKS     50UL      // 5 s registry diagnostic refresh

#define SYS_PROC_PERF_INFO_CLASS 8UL

typedef struct _SYS_PROC_PERF_INFO {
    LARGE_INTEGER IdleTime;
    LARGE_INTEGER KernelTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER DpcTime;
    LARGE_INTEGER InterruptTime;
    ULONG         InterruptCount;
    ULONG         Reserved;
} SYS_PROC_PERF_INFO;

typedef NTSTATUS (NTAPI *PFN_ZW_QUERY_SYSTEM_INFORMATION)(
    _In_ ULONG SystemInformationClass,
    _Out_writes_bytes_opt_(SystemInformationLength) PVOID SystemInformation,
    _In_ ULONG SystemInformationLength,
    _Out_opt_ PULONG ReturnLength
);

#define IOCTL_MT6899_CPUFREQ_GET_INFO CTL_CODE(FILE_DEVICE_UNKNOWN, 0x830, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_CPUFREQ_SET_OPP  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x831, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _CPUFREQ_DOMAIN_INFO {
    ULONG   LutCount;
    ULONG   CurrentOppIdx;
    ULONG   CurrentKhz;
    ULONG   MinKhz;
    ULONG   MaxKhz;
    ULONG   LutKhz[MAX_LUT_ENTRIES];
} CPUFREQ_DOMAIN_INFO, *PCPUFREQ_DOMAIN_INFO;

typedef struct _CPUFREQ_SET_OPP_REQ {
    ULONG   DomainIdx;
    ULONG   OppIdx;
    ULONG   AutoThermalOverride; // 0 = auto thermal/DVFS, 1 = manual pin
} CPUFREQ_SET_OPP_REQ, *PCPUFREQ_SET_OPP_REQ;

typedef struct _CPUFREQ_STATUS {
    BOOLEAN             HwReady;
    ULONG               FreqMode;
    ULONG               FdvfsSig;
    LONG                LastTempMc;
    CPUFREQ_DOMAIN_INFO Domains[DOMAIN_COUNT];
} CPUFREQ_STATUS, *PCPUFREQ_STATUS;

typedef struct _CPUFREQ_DEVICE_CONTEXT {
    WDFDEVICE       WdfDevice;
    WDFWAITLOCK     Lock;
    WDFTIMER        PollTimer;
    volatile LONG   Stopping;

    volatile UCHAR* HwBase;      // 0x0C0DD000 (0x2000)
    ULONG           HwLen;
    volatile UCHAR* FdvfsBase;   // 0x0C068000 (0x1000)
    ULONG           FdvfsLen;
    volatile UCHAR* CsramSys;    // 0x0011B000 (0x2000)
    ULONG           CsramLen;
    volatile UCHAR* Lvts0Base;   // 0x10315000 (0x1000, AP/SoC)
    volatile UCHAR* Lvts1Base;   // 0x10316000 (0x1000, MCU/CPU)
    volatile UCHAR* EfuseBase;   // 0x11F10000 (0x1000)

    ULONG           CaliMode;
    ULONG           GoldenTemp;
    ULONG           GoldenTempHt;
    ULONG           TcGoldenTemp[LVTS_TC_COUNT];
    LONG            CoefA[LVTS_SENSOR_COUNT];
    LONG            CpuTempMc;
    LONG            SocTempMc;
    ULONG           LvtsValidCnt;
    ULONG           ThermalLevel;
    ULONG           ThDownHoldTicks;

    PFN_ZW_QUERY_SYSTEM_INFORMATION QuerySysInfo;
    BOOLEAN             LoggedFirstQsi;
    BOOLEAN             HavePrevPerf;
    SYS_PROC_PERF_INFO  PrevPerf[CPU_COUNT];
    ULONG               DomLoad[DOMAIN_COUNT];
    ULONG               DownHoldTicks[DOMAIN_COUNT];
    BOOLEAN             LutAscending[DOMAIN_COUNT];
    ULONG               CciKhz;
    ULONG               DiagScaleCnt;
    ULONG               TickCount;
    ULONG               LogTicks;

    BOOLEAN         ManualMode;
    ULONG           ManualOpp[DOMAIN_COUNT];
    CPUFREQ_STATUS  Status;
} CPUFREQ_DEVICE_CONTEXT, *PCPUFREQ_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(CPUFREQ_DEVICE_CONTEXT, GetCpuFreqContext);

static const ULONG g_DomainOffsets[DOMAIN_COUNT] = { OFF_PD0, OFF_PD1, OFF_PD2 };
static const ULONG g_StartCpu[DOMAIN_COUNT]      = { 0, 4, 7 };
static const ULONG g_EndCpu[DOMAIN_COUNT]        = { 3, 6, 7 };

static VOID CpuFreqLog(_In_z_ const char *Fmt, ...) {
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;
    char buf[512];
    va_list ap;
    va_start(ap, Fmt);
    NTSTATUS st = RtlStringCbVPrintfA(buf, sizeof(buf) - 2, Fmt, ap);
    va_end(ap);
    if (!NT_SUCCESS(st)) return;
    SIZE_T len = 0;
    if (!NT_SUCCESS(RtlStringCbLengthA(buf, sizeof(buf) - 2, &len))) return;
    buf[len++] = '\r';
    buf[len++] = '\n';

    UNICODE_STRING path;
    RtlInitUnicodeString(&path, L"\\SystemRoot\\mt6899cpufreq.log");
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    HANDLE hFile = NULL;
    IO_STATUS_BLOCK iosb;
    st = ZwCreateFile(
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
        ZwWriteFile(hFile, NULL, NULL, NULL, &iosb, buf, (ULONG)len, NULL, NULL);
        ZwClose(hFile);
    }
}

static VOID CpuFreqLoadEfuseCal(_In_ PCPUFREQ_DEVICE_CONTEXT Ctx) {
    ULONG w0 = 0UL;
    ULONG gt = LVTS_DEF_GOLDEN_TEMP;
    ULONG gtHt = LVTS_DEF_GOLDEN_TEMP_HT;
    ULONG efuseGt = 0UL;
    ULONG efuseGtHt = 0UL;
    ULONG caliMode = 0UL;

    if (Ctx->EfuseBase) {
        w0 = MtkRegRead32(Ctx->EfuseBase, EFUSE_LVTS_DATA1_OFF);
        efuseGt   = w0 & 0xFFUL;
        efuseGtHt = (w0 >> 8) & 0xFFUL;
        caliMode  = (w0 >> 31) & 1UL;
        if (efuseGt >= 40UL && efuseGt <= 140UL) {
            gt = efuseGt;
        }
        if (efuseGtHt >= 100UL && efuseGtHt <= 220UL) {
            gtHt = efuseGtHt;
        }
    }
    Ctx->CaliMode     = caliMode;
    Ctx->GoldenTemp   = gt;
    Ctx->GoldenTempHt = gtHt;
    for (ULONG tc = 0; tc < LVTS_TC_COUNT; tc++) {
        // Verified from soc_temp_lvts.ko (mt6899_tc_settings): TC0 & TC1 have has_ht=1
        Ctx->TcGoldenTemp[tc] = (caliMode == 1UL && tc < 2UL) ? gtHt : gt;
    }

    ULONG efuseCalCnt = 0UL;
    for (ULONG i = 0; i < 12UL; i++) {
        ULONG w = Ctx->EfuseBase ? MtkRegRead32(Ctx->EfuseBase, EFUSE_LVTS_DATA1_OFF + (i + 1UL) * 4UL) : 0UL;
        ULONG crEven = (w >> 16) & 0xFFFFUL;
        ULONG crOdd  = w & 0xFFFFUL;
        if (crEven >= 5000UL && crEven <= 30000UL) efuseCalCnt++; else crEven = LVTS_DEF_COUNT_R;
        if (crOdd  >= 5000UL && crOdd  <= 30000UL) efuseCalCnt++; else crOdd  = LVTS_DEF_COUNT_R;

        Ctx->CoefA[i * 2UL]       = -60040L + (LONG)(((ULONGLONG)crEven * 280000ULL) / 14437ULL);
        Ctx->CoefA[i * 2UL + 1UL] = -60040L + (LONG)(((ULONGLONG)crOdd  * 280000ULL) / 14437ULL);
    }

    CpuFreqLog("EfuseCal off=0x%04X w0=0x%08X caliMode=%u gt=%u gtHt=%u cal=%u/%u coef0=%d coef8=%d coef16=%d",
        EFUSE_LVTS_DATA1_OFF, w0, caliMode, gt, gtHt, efuseCalCnt, LVTS_SENSOR_COUNT,
        Ctx->CoefA[0], Ctx->CoefA[8], Ctx->CoefA[16]);
}

static LONG CpuFreqLvtsRawToMc(_In_ const CPUFREQ_DEVICE_CONTEXT *Ctx, _In_ ULONG SensorIdx, _In_ ULONG Raw) {
    if (SensorIdx >= LVTS_SENSOR_COUNT || Raw == 0UL) return 0;
    ULONG tcIdx = SensorIdx / 4UL;
    if (tcIdx >= LVTS_TC_COUNT) return 0;
    LONGLONG coef = (LONGLONG)Ctx->CoefA[SensorIdx];
    LONGLONG term = ((coef << 14) / (LONGLONG)Raw) - coef;
    return (LONG)(term + (LONGLONG)Ctx->TcGoldenTemp[tcIdx] * 500LL);
}

static VOID CpuFreqReadTemps(_In_ PCPUFREQ_DEVICE_CONTEXT Ctx) {
    LONG cpuMax = -200000L;
    LONG socMax = -200000L;
    ULONG validCnt = 0;

    if (Ctx->Lvts1Base) {
        for (ULONG tc = 0; tc < 4UL; tc++) {
            ULONG tcOff = tc * 0x100UL;
            for (ULONG m = 0; m < 4UL; m++) {
                ULONG raw = MtkRegRead32(Ctx->Lvts1Base, tcOff + LVTS_MSRCTL0_0 + m * 4UL) & 0xFFFFUL;
                if (raw > 1000UL && raw < 60000UL) {
                    LONG mc = CpuFreqLvtsRawToMc(Ctx, tc * 4UL + m, raw);
                    if (mc >= -20000L && mc <= 130000L) {
                        validCnt++;
                        if (mc > cpuMax) cpuMax = mc;
                    }
                }
            }
        }
    }

    if (Ctx->Lvts0Base) {
        for (ULONG tc = 0; tc < 2UL; tc++) {
            ULONG tcOff = tc * 0x100UL;
            for (ULONG m = 0; m < 4UL; m++) {
                ULONG raw = MtkRegRead32(Ctx->Lvts0Base, tcOff + LVTS_MSRCTL0_0 + m * 4UL) & 0xFFFFUL;
                if (raw > 1000UL && raw < 60000UL) {
                    LONG mc = CpuFreqLvtsRawToMc(Ctx, 16UL + tc * 4UL + m, raw);
                    if (mc >= -20000L && mc <= 130000L) {
                        validCnt++;
                        if (mc > socMax) socMax = mc;
                    }
                }
            }
        }
    }

    Ctx->LvtsValidCnt = validCnt;
    if (validCnt == 0UL) {
        Ctx->CpuTempMc = 45000L;
        Ctx->SocTempMc = 45000L;
        Ctx->Status.LastTempMc = 45000L;
        return;
    }

    LONG allMax = cpuMax;
    if (socMax > allMax) allMax = socMax;
    Ctx->CpuTempMc = (cpuMax > -100000L) ? cpuMax : allMax;
    Ctx->SocTempMc = (socMax > -100000L) ? socMax : allMax;
    Ctx->Status.LastTempMc = allMax;
}

static ULONG CpuFreqReadHwKhz(_In_ const CPUFREQ_DEVICE_CONTEXT *Ctx, _In_ ULONG DomIdx) {
    if (!Ctx->HwBase || DomIdx >= DOMAIN_COUNT) return 0UL;
    const CPUFREQ_DOMAIN_INFO *info = &Ctx->Status.Domains[DomIdx];
    if (info->LutCount == 0UL) return 0UL;

    ULONG perf = MtkRegRead32(Ctx->HwBase + g_DomainOffsets[DomIdx], REG_FREQ_PERF_STATE);
    if (Ctx->Status.FreqMode != 0UL) {
        if (perf >= info->MinKhz && perf <= info->MaxKhz) {
            return perf;
        }
        ULONG regOff = OFF_CUR_FREQ_BASE + g_StartCpu[DomIdx] * 4UL;
        if (regOff + 4UL <= Ctx->HwLen) {
            ULONG perCore = MtkRegRead32(Ctx->HwBase, regOff);
            if (perCore >= info->MinKhz && perCore <= info->MaxKhz) {
                return perCore;
            }
        }
        if (Ctx->Status.FdvfsSig == 0xABCD0001UL && Ctx->FdvfsBase) {
            ULONG steps = MtkRegRead32(Ctx->FdvfsBase, OFF_FDVFS_BASE + g_StartCpu[DomIdx] * 4UL);
            if (steps > 0UL) {
                return steps * 26000UL;
            }
        }
        return info->CurrentKhz;
    }

    if (perf < info->LutCount) {
        return info->LutKhz[perf];
    }
    return info->CurrentKhz;
}

static VOID CpuFreqWriteDiagReg(_In_ PCPUFREQ_DEVICE_CONTEXT Ctx) {
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || !Ctx || !Ctx->WdfDevice) return;
    WDFKEY hKey = NULL;
    if (!NT_SUCCESS(WdfDeviceOpenRegistryKey(Ctx->WdfDevice, PLUGPLAY_REGKEY_DRIVER, KEY_SET_VALUE, WDF_NO_OBJECT_ATTRIBUTES, &hKey))) {
        return;
    }

    DECLARE_CONST_UNICODE_STRING(uRdy,  L"DiagHwReady");
    DECLARE_CONST_UNICODE_STRING(uMode, L"DiagFreqMode");
    DECLARE_CONST_UNICODE_STRING(uSig,  L"DiagFdvfsSig");
    DECLARE_CONST_UNICODE_STRING(uCm,   L"DiagCaliMode");
    DECLARE_CONST_UNICODE_STRING(uTh,   L"DiagThermalLevel");
    DECLARE_CONST_UNICODE_STRING(uCt,   L"DiagCpuTempMc");
    DECLARE_CONST_UNICODE_STRING(uSt,   L"DiagSocTempMc");
    DECLARE_CONST_UNICODE_STRING(uK0,   L"DiagD0Khz");
    DECLARE_CONST_UNICODE_STRING(uK1,   L"DiagD1Khz");
    DECLARE_CONST_UNICODE_STRING(uK2,   L"DiagD2Khz");
    DECLARE_CONST_UNICODE_STRING(uH0,   L"DiagD0HwKhz");
    DECLARE_CONST_UNICODE_STRING(uH1,   L"DiagD1HwKhz");
    DECLARE_CONST_UNICODE_STRING(uH2,   L"DiagD2HwKhz");
    DECLARE_CONST_UNICODE_STRING(uL0,   L"DiagD0Load");
    DECLARE_CONST_UNICODE_STRING(uL1,   L"DiagD1Load");
    DECLARE_CONST_UNICODE_STRING(uL2,   L"DiagD2Load");
    DECLARE_CONST_UNICODE_STRING(uCci,  L"DiagCciKhz");
    DECLARE_CONST_UNICODE_STRING(uSc,   L"DiagScaleCnt");

    WdfRegistryAssignULong(hKey, &uRdy,  Ctx->Status.HwReady ? 1UL : 0UL);
    WdfRegistryAssignULong(hKey, &uMode, Ctx->Status.FreqMode);
    WdfRegistryAssignULong(hKey, &uSig,  Ctx->Status.FdvfsSig);
    WdfRegistryAssignULong(hKey, &uCm,   Ctx->CaliMode);
    WdfRegistryAssignULong(hKey, &uTh,   Ctx->ThermalLevel);
    WdfRegistryAssignULong(hKey, &uCt,   (ULONG)Ctx->CpuTempMc);
    WdfRegistryAssignULong(hKey, &uSt,   (ULONG)Ctx->SocTempMc);
    WdfRegistryAssignULong(hKey, &uK0,   Ctx->Status.Domains[0].CurrentKhz);
    WdfRegistryAssignULong(hKey, &uK1,   Ctx->Status.Domains[1].CurrentKhz);
    WdfRegistryAssignULong(hKey, &uK2,   Ctx->Status.Domains[2].CurrentKhz);
    WdfRegistryAssignULong(hKey, &uH0,   CpuFreqReadHwKhz(Ctx, 0));
    WdfRegistryAssignULong(hKey, &uH1,   CpuFreqReadHwKhz(Ctx, 1));
    WdfRegistryAssignULong(hKey, &uH2,   CpuFreqReadHwKhz(Ctx, 2));
    WdfRegistryAssignULong(hKey, &uL0,   Ctx->DomLoad[0]);
    WdfRegistryAssignULong(hKey, &uL1,   Ctx->DomLoad[1]);
    WdfRegistryAssignULong(hKey, &uL2,   Ctx->DomLoad[2]);
    WdfRegistryAssignULong(hKey, &uCci,  Ctx->CciKhz);
    WdfRegistryAssignULong(hKey, &uSc,   Ctx->DiagScaleCnt);

    WdfRegistryClose(hKey);
}

static VOID CpuFreqUpdateLoads(_In_ PCPUFREQ_DEVICE_CONTEXT Ctx) {
    if (!Ctx->QuerySysInfo) return;

    SYS_PROC_PERF_INFO cur[CPU_COUNT];
    RtlZeroMemory(cur, sizeof(cur));
    ULONG retLen = 0;
    NTSTATUS st = Ctx->QuerySysInfo(SYS_PROC_PERF_INFO_CLASS, cur, sizeof(cur), &retLen);
    if (!Ctx->LoggedFirstQsi) {
        Ctx->LoggedFirstQsi = TRUE;
        CpuFreqLog("QsiFirst st=0x%08X retLen=%u cpus=%u", st, retLen, retLen / sizeof(SYS_PROC_PERF_INFO));
    }
    if (!NT_SUCCESS(st) || retLen < sizeof(SYS_PROC_PERF_INFO)) {
        return;
    }

    ULONG cpuCnt = retLen / sizeof(SYS_PROC_PERF_INFO);
    if (cpuCnt > CPU_COUNT) cpuCnt = CPU_COUNT;

    if (!Ctx->HavePrevPerf) {
        RtlCopyMemory(Ctx->PrevPerf, cur, sizeof(cur));
        Ctx->HavePrevPerf = TRUE;
        return;
    }

    ULONG cpuLoad[CPU_COUNT];
    RtlZeroMemory(cpuLoad, sizeof(cpuLoad));

    for (ULONG c = 0; c < cpuCnt; c++) {
        LONGLONG dIdle   = cur[c].IdleTime.QuadPart   - Ctx->PrevPerf[c].IdleTime.QuadPart;
        LONGLONG dKernel = cur[c].KernelTime.QuadPart - Ctx->PrevPerf[c].KernelTime.QuadPart;
        LONGLONG dUser   = cur[c].UserTime.QuadPart   - Ctx->PrevPerf[c].UserTime.QuadPart;
        if (dIdle < 0) dIdle = 0;
        if (dKernel < 0) dKernel = 0;
        if (dUser < 0) dUser = 0;
        LONGLONG dTotal = dKernel + dUser;
        if (dTotal > 0) {
            LONGLONG dBusy = (dTotal > dIdle) ? (dTotal - dIdle) : 0;
            ULONGLONG pct = ((ULONGLONG)dBusy * 100ULL) / (ULONGLONG)dTotal;
            cpuLoad[c] = (pct > 100ULL) ? 100UL : (ULONG)pct;
        }
    }

    RtlCopyMemory(Ctx->PrevPerf, cur, sizeof(cur));

    for (ULONG d = 0; d < DOMAIN_COUNT; d++) {
        ULONG maxL = 0;
        ULONG sumL = 0;
        ULONG cnt  = 0;
        for (ULONG c = g_StartCpu[d]; c <= g_EndCpu[d] && c < cpuCnt; c++) {
            ULONG l = cpuLoad[c];
            if (l > maxL) maxL = l;
            sumL += l;
            cnt++;
        }
        if (cnt == 0UL) {
            Ctx->DomLoad[d] = 0UL;
        } else if (cnt == 1UL || maxL >= 70UL) {
            Ctx->DomLoad[d] = maxL;
        } else {
            ULONG avgL = sumL / cnt;
            Ctx->DomLoad[d] = (maxL * 3UL + avgL) / 4UL;
        }
    }
}

static VOID CpuFreqUpdateCci(_In_ PCPUFREQ_DEVICE_CONTEXT Ctx) {
    if (!Ctx->Status.HwReady || Ctx->Status.FreqMode == 0UL ||
        Ctx->Status.FdvfsSig != 0xABCD0001UL || !Ctx->FdvfsBase) {
        return;
    }

    ULONG maxKhz = 0UL;
    for (ULONG d = 0; d < DOMAIN_COUNT; d++) {
        if (Ctx->Status.Domains[d].CurrentKhz > maxKhz) {
            maxKhz = Ctx->Status.Domains[d].CurrentKhz;
        }
    }
    ULONG cciKhz = (maxKhz * 70UL) / 100UL;
    if (cciKhz < 600000UL)  cciKhz = 600000UL;
    if (cciKhz > 2200000UL) cciKhz = 2200000UL;

    if (cciKhz != Ctx->CciKhz) {
        ULONG steps = (cciKhz + 25999UL) / 26000UL;
        MtkRegWrite32(Ctx->FdvfsBase, OFF_FDVFS_CCI, steps);
        Ctx->CciKhz = cciKhz;
    }
}

static BOOLEAN CpuFreqApplyDomainOpp(_In_ PCPUFREQ_DEVICE_CONTEXT Ctx, _In_ ULONG DomIdx, _In_ ULONG OppIdx) {
    if (!Ctx->Status.HwReady || DomIdx >= DOMAIN_COUNT) return FALSE;
    PCPUFREQ_DOMAIN_INFO d = &Ctx->Status.Domains[DomIdx];
    if (d->LutCount == 0UL) return FALSE;
    if (OppIdx >= d->LutCount) OppIdx = d->LutCount - 1UL;

    volatile UCHAR* base = Ctx->HwBase + g_DomainOffsets[DomIdx];
    ULONG hw = MtkRegRead32(base, REG_FREQ_HW_STATE);
    if ((hw & 0x1UL) == 0UL) {
        MtkRegWrite32(base, REG_FREQ_ENABLE, 1UL);
        for (int i = 0; i < 50; i++) {
            hw = MtkRegRead32(base, REG_FREQ_HW_STATE);
            if ((hw & 0x3UL) == 0x3UL) break;
            KeStallExecutionProcessor(20);
        }
        if ((hw & 0x1UL) == 0UL) return FALSE;
    }

    ULONG khz = d->LutKhz[OppIdx];
    if (Ctx->Status.FreqMode != 0UL && Ctx->Status.FdvfsSig == 0xABCD0001UL && Ctx->FdvfsBase) {
        ULONG steps = (khz + 25999UL) / 26000UL;
        for (ULONG c = g_StartCpu[DomIdx]; c <= g_EndCpu[DomIdx]; c++) {
            MtkRegWrite32(Ctx->FdvfsBase, OFF_FDVFS_BASE + c * 4UL, steps);
        }
    } else if (Ctx->Status.FreqMode != 0UL) {
        MtkRegWrite32(base, REG_FREQ_PERF_STATE, khz);
    } else {
        MtkRegWrite32(base, REG_FREQ_PERF_STATE, OppIdx);
    }

    d->CurrentOppIdx = OppIdx;
    d->CurrentKhz = khz;
    Ctx->DiagScaleCnt++;
    return TRUE;
}

static ULONG CpuFreqFindOppNearKhz(_In_ const CPUFREQ_DOMAIN_INFO *Dom, _In_ BOOLEAN Ascending, _In_ ULONG TargetKhz) {
    if (Dom->LutCount == 0UL) return 0UL;
    if (Ascending) {
        ULONG best = 0UL;
        for (ULONG i = Dom->LutCount; i > 0UL; i--) {
            if (Dom->LutKhz[i - 1UL] <= TargetKhz) {
                best = i - 1UL;
                break;
            }
        }
        return best;
    }
    ULONG best = Dom->LutCount - 1UL;
    for (ULONG i = 0; i < Dom->LutCount; i++) {
        if (Dom->LutKhz[i] <= TargetKhz) {
            best = i;
            break;
        }
    }
    return best;
}

static VOID CpuFreqInitHardware(_In_ PCPUFREQ_DEVICE_CONTEXT Ctx) {
    if (!Ctx->HwBase || !Ctx->CsramSys) return;
    ULONG magic = MtkRegRead32(Ctx->CsramSys, OFF_CSRAM_SYS_MAGIC);
    ULONG en = MtkRegRead32(Ctx->CsramSys, OFF_CSRAM_SYS_EN);
    if (magic != 0x55AA55AAUL || en == 0UL) {
        Ctx->Status.HwReady = FALSE;
        CpuFreqLog("Init NOT ready magic=0x%08X en=0x%08X", magic, en);
        return;
    }

    Ctx->Status.FreqMode = MtkRegRead32(Ctx->HwBase, OFF_FREQ_MODE);
    Ctx->Status.FdvfsSig = MtkRegRead32(Ctx->HwBase, OFF_FDVFS_SIG);
    Ctx->Status.HwReady = TRUE;

    ULONG pre0 = MtkRegRead32(Ctx->HwBase, OFF_CUR_FREQ_BASE + 0UL * 4UL);
    ULONG pre4 = MtkRegRead32(Ctx->HwBase, OFF_CUR_FREQ_BASE + 4UL * 4UL);
    ULONG pre7 = MtkRegRead32(Ctx->HwBase, OFF_CUR_FREQ_BASE + 7UL * 4UL);
    CpuFreqLog("Init ready magic=0x%08X en=%u freqMode=%u fdvfsSig=0x%08X preRaw=(0x%X,0x%X,0x%X)",
        magic, en, Ctx->Status.FreqMode, Ctx->Status.FdvfsSig, pre0, pre4, pre7);

    for (ULONG d = 0; d < DOMAIN_COUNT; d++) {
        volatile UCHAR* base = Ctx->HwBase + g_DomainOffsets[d];
        PCPUFREQ_DOMAIN_INFO info = &Ctx->Status.Domains[d];
        ULONG prev = 0UL;
        info->LutCount = 0UL;

        for (ULONG i = 0; i < MAX_LUT_ENTRIES; i++) {
            ULONG khz = (MtkRegRead32(base, REG_FREQ_LUT_TABLE + i * 4UL) & 0xFFFUL) * 1000UL;
            if (khz == 0UL || (i > 0UL && khz == prev)) break;
            info->LutKhz[info->LutCount++] = khz;
            prev = khz;
        }
        if (info->LutCount > 0UL) {
            BOOLEAN asc = (info->LutKhz[0] < info->LutKhz[info->LutCount - 1UL]);
            Ctx->LutAscending[d] = asc;
            info->MaxKhz = asc ? info->LutKhz[info->LutCount - 1UL] : info->LutKhz[0];
            info->MinKhz = asc ? info->LutKhz[0] : info->LutKhz[info->LutCount - 1UL];
            // Start cool at idle floor; dynamic governor boosts immediately on load
            ULONG opp = asc ? 0UL : (info->LutCount - 1UL);
            Ctx->ManualOpp[d] = opp;
            (VOID)CpuFreqApplyDomainOpp(Ctx, d, opp);
            ULONG perf = MtkRegRead32(base, REG_FREQ_PERF_STATE);
            ULONG hwSt = MtkRegRead32(base, REG_FREQ_HW_STATE);
            ULONG fdvfs = (Ctx->FdvfsBase) ? MtkRegRead32(Ctx->FdvfsBase, OFF_FDVFS_BASE + g_StartCpu[d] * 4UL) : 0UL;
            CpuFreqLog("D%u LUT=%u (%u..%u MHz asc=%u) initOpp=%u (%u MHz) perf=%u hwSt=0x%X fdvfs=%u hwMhz=%u",
                d, info->LutCount, info->MinKhz / 1000UL, info->MaxKhz / 1000UL, asc ? 1U : 0U,
                opp, info->CurrentKhz / 1000UL, perf, hwSt, fdvfs, CpuFreqReadHwKhz(Ctx, d) / 1000UL);
        } else {
            CpuFreqLog("D%u LUT empty!", d);
        }
    }

    CpuFreqUpdateCci(Ctx);
    CpuFreqReadTemps(Ctx);
    CpuFreqLog("LVTS cm=%u gt=%u gtHt=%u valid=%u cpuMc=%d socMc=%d cci=%uMHz",
        Ctx->CaliMode, Ctx->GoldenTemp, Ctx->GoldenTempHt, Ctx->LvtsValidCnt,
        Ctx->CpuTempMc, Ctx->SocTempMc, Ctx->CciKhz / 1000UL);
}

static VOID CpuFreqLogGovState(_In_ PCPUFREQ_DEVICE_CONTEXT ctx) {
    CpuFreqLog("[GOV] T=%d/%d(v=%u) th=%u load=(%u,%u,%u) req=(%u,%u,%u) hw=(%u,%u,%u) cci=%u sc=%u",
        ctx->CpuTempMc, ctx->SocTempMc, ctx->LvtsValidCnt, ctx->ThermalLevel,
        ctx->DomLoad[0], ctx->DomLoad[1], ctx->DomLoad[2],
        ctx->Status.Domains[0].CurrentKhz / 1000UL,
        ctx->Status.Domains[1].CurrentKhz / 1000UL,
        ctx->Status.Domains[2].CurrentKhz / 1000UL,
        CpuFreqReadHwKhz(ctx, 0) / 1000UL,
        CpuFreqReadHwKhz(ctx, 1) / 1000UL,
        CpuFreqReadHwKhz(ctx, 2) / 1000UL,
        ctx->CciKhz / 1000UL,
        ctx->DiagScaleCnt);
}

static VOID CpuFreqTimerEvt(_In_ WDFTIMER Timer) {
    PCPUFREQ_DEVICE_CONTEXT ctx = GetCpuFreqContext(WdfTimerGetParentObject(Timer));
    WdfWaitLockAcquire(ctx->Lock, NULL);

    if (ctx->Status.HwReady) {
        CpuFreqReadTemps(ctx);
        CpuFreqUpdateLoads(ctx);

        if (!ctx->ManualMode) {
            LONG tempMc = (ctx->CpuTempMc > ctx->SocTempMc) ? ctx->CpuTempMc : ctx->SocTempMc;
            ULONG prevTh = ctx->ThermalLevel;
            ULONG th = prevTh;
            // Step UP immediately at threshold; step DOWN with 4 C hysteresis + 1.0 s hold
            LONG upLim = (th == 0UL) ? 78000L : (th == 1UL) ? 84000L : (th == 2UL) ? 90000L : 96000L;
            if (th < 4UL && tempMc >= upLim) {
                while (th < 4UL) {
                    upLim = (th == 0UL) ? 78000L : (th == 1UL) ? 84000L : (th == 2UL) ? 90000L : 96000L;
                    if (tempMc >= upLim) th++; else break;
                }
                ctx->ThDownHoldTicks = 0UL;
            } else if (th > 0UL) {
                LONG dnLim = (th == 4UL) ? 92000L : (th == 3UL) ? 86000L : (th == 2UL) ? 80000L : 74000L;
                if (tempMc < dnLim) {
                    ctx->ThDownHoldTicks++;
                    if (ctx->ThDownHoldTicks >= TH_DOWN_HOLD_TICKS) {
                        th--;
                        ctx->ThDownHoldTicks = 0UL;
                    }
                } else {
                    ctx->ThDownHoldTicks = 0UL;
                }
            } else {
                ctx->ThDownHoldTicks = 0UL;
            }
            ctx->ThermalLevel = th;

            ULONG capKhz[DOMAIN_COUNT];
            if (th >= 4UL) {
                capKhz[0] = 1000000UL; capKhz[1] = 1200000UL; capKhz[2] = 1200000UL;
            } else if (th == 3UL) {
                capKhz[0] = 1400000UL; capKhz[1] = 1700000UL; capKhz[2] = 1800000UL;
            } else if (th == 2UL) {
                capKhz[0] = 1800000UL; capKhz[1] = 2200000UL; capKhz[2] = 2400000UL;
            } else if (th == 1UL) {
                capKhz[0] = 2100000UL; capKhz[1] = 2600000UL; capKhz[2] = 2800000UL;
            } else {
                capKhz[0] = ctx->Status.Domains[0].MaxKhz;
                capKhz[1] = ctx->Status.Domains[1].MaxKhz;
                capKhz[2] = ctx->Status.Domains[2].MaxKhz;
            }

            BOOLEAN anyChanged = FALSE;
            for (ULONG d = 0; d < DOMAIN_COUNT; d++) {
                PCPUFREQ_DOMAIN_INFO info = &ctx->Status.Domains[d];
                if (info->LutCount == 0UL) continue;

                ULONG load = ctx->DomLoad[d];
                ULONG targetKhz;
                if (load < 12UL) {
                    targetKhz = info->MinKhz;
                } else if (load >= 70UL) {
                    targetKhz = info->MaxKhz;
                } else {
                    targetKhz = info->MinKhz + ((info->MaxKhz - info->MinKhz) * (load - 10UL)) / 60UL;
                }

                if (capKhz[d] > 0UL && targetKhz > capKhz[d]) {
                    targetKhz = capKhz[d];
                }

                BOOLEAN thForcedDrop = (capKhz[d] > 0UL && info->CurrentKhz > capKhz[d]);
                ULONG targetOpp = CpuFreqFindOppNearKhz(info, ctx->LutAscending[d], targetKhz);
                BOOLEAN isBoost = ctx->LutAscending[d] ? (targetOpp > info->CurrentOppIdx) : (targetOpp < info->CurrentOppIdx);
                BOOLEAN isDrop  = ctx->LutAscending[d] ? (targetOpp < info->CurrentOppIdx) : (targetOpp > info->CurrentOppIdx);
                if (isBoost) {
                    // Instant boost upward
                    ctx->DownHoldTicks[d] = 0UL;
                    if (CpuFreqApplyDomainOpp(ctx, d, targetOpp)) {
                        anyChanged = TRUE;
                    }
                } else if (isDrop && thForcedDrop) {
                    // Immediate thermal cap enforcement
                    ctx->DownHoldTicks[d] = 0UL;
                    if (CpuFreqApplyDomainOpp(ctx, d, targetOpp)) {
                        anyChanged = TRUE;
                    }
                } else if (isDrop) {
                    // Step down after 300 ms sustained lower load
                    ctx->DownHoldTicks[d]++;
                    if (ctx->DownHoldTicks[d] >= DOWN_HYST_TICKS) {
                        ctx->DownHoldTicks[d] = 0UL;
                        if (CpuFreqApplyDomainOpp(ctx, d, targetOpp)) {
                            anyChanged = TRUE;
                        }
                    }
                } else {
                    ctx->DownHoldTicks[d] = 0UL;
                }
            }

            if (anyChanged) {
                CpuFreqUpdateCci(ctx);
            }
            if (th != prevTh) {
                CpuFreqLogGovState(ctx);
            }
        }

        ctx->TickCount++;
        if (ctx->TickCount >= DIAG_INTERVAL_TICKS) {
            ctx->TickCount = 0UL;
            ctx->LogTicks++;
            CpuFreqWriteDiagReg(ctx);
            if (ctx->LogTicks <= 3UL || (ctx->LogTicks % 6UL) == 0UL) {
                CpuFreqLogGovState(ctx);
            }
        }
    }

    WdfWaitLockRelease(ctx->Lock);

    if (InterlockedCompareExchange(&ctx->Stopping, 0, 0) == 0) {
        WdfTimerStart(Timer, WDF_REL_TIMEOUT_IN_MS(GOV_PERIOD_MS));
    }
}

static VOID CpuFreqEvtIoControl(
    _In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength, _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    PCPUFREQ_DEVICE_CONTEXT ctx = GetCpuFreqContext(WdfIoQueueGetDevice(Queue));
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    size_t bytes = 0;

    if (IoControlCode == IOCTL_MT6899_CPUFREQ_GET_INFO) {
        PCPUFREQ_STATUS out = NULL;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*out), (PVOID*)&out, NULL);
        if (NT_SUCCESS(st)) {
            WdfWaitLockAcquire(ctx->Lock, NULL);
            CpuFreqReadTemps(ctx);
            *out = ctx->Status;
            WdfWaitLockRelease(ctx->Lock);
            bytes = sizeof(*out);
        }
    } else if (IoControlCode == IOCTL_MT6899_CPUFREQ_SET_OPP) {
        PCPUFREQ_SET_OPP_REQ req = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(*req), (PVOID*)&req, NULL);
        if (NT_SUCCESS(st)) {
            WdfWaitLockAcquire(ctx->Lock, NULL);
            ctx->ManualMode = (req->AutoThermalOverride != 0UL);
            if (req->DomainIdx < DOMAIN_COUNT) {
                ctx->ManualOpp[req->DomainIdx] = req->OppIdx;
                if (CpuFreqApplyDomainOpp(ctx, req->DomainIdx, req->OppIdx)) {
                    CpuFreqUpdateCci(ctx);
                    st = STATUS_SUCCESS;
                } else {
                    st = STATUS_UNSUCCESSFUL;
                }
            } else {
                st = STATUS_INVALID_PARAMETER;
            }
            WdfWaitLockRelease(ctx->Lock);
        }
    }

    WdfRequestCompleteWithInformation(Request, st, bytes);
}

static NTSTATUS CpuFreqPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesRaw);
    PCPUFREQ_DEVICE_CONTEXT ctx = GetCpuFreqContext(Device);

    ULONG cnt = WdfCmResourceListGetCount(ResourcesTranslated);
    ULONG memIdx = 0;
    for (ULONG i = 0; i < cnt; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (!d || d->Type != CmResourceTypeMemory) continue;
        if (memIdx == 0) {
            ctx->HwLen = d->u.Memory.Length;
            ctx->HwBase = (volatile UCHAR*)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        } else if (memIdx == 1) {
            ctx->FdvfsLen = d->u.Memory.Length;
            ctx->FdvfsBase = (volatile UCHAR*)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        } else if (memIdx == 2) {
            ctx->CsramLen = d->u.Memory.Length;
            ctx->CsramSys = (volatile UCHAR*)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        }
        memIdx++;
    }

    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = (LONGLONG)MT6899_LVTS0_PHYS;
        ctx->Lvts0Base = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x1000UL, PAGE_READWRITE | PAGE_NOCACHE);
    }
    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = (LONGLONG)MT6899_LVTS1_PHYS;
        ctx->Lvts1Base = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x1000UL, PAGE_READWRITE | PAGE_NOCACHE);
    }
    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = (LONGLONG)MT6899_EFUSE_PHYS;
        ctx->EfuseBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, MT6899_EFUSE_MAP_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    }

    UNICODE_STRING fnName;
    RtlInitUnicodeString(&fnName, L"ZwQuerySystemInformation");
    ctx->QuerySysInfo = (PFN_ZW_QUERY_SYSTEM_INFORMATION)MmGetSystemRoutineAddress(&fnName);
    if (!ctx->QuerySysInfo) {
        RtlInitUnicodeString(&fnName, L"NtQuerySystemInformation");
        ctx->QuerySysInfo = (PFN_ZW_QUERY_SYSTEM_INFORMATION)MmGetSystemRoutineAddress(&fnName);
    }

    InterlockedExchange(&ctx->Stopping, 0);
    CpuFreqLog("PrepareHardware hw=%p(%u) fdvfs=%p(%u) csram=%p(%u) lvts0=%p lvts1=%p efuse=%p qsi=%p",
        ctx->HwBase, ctx->HwLen, ctx->FdvfsBase, ctx->FdvfsLen, ctx->CsramSys, ctx->CsramLen,
        ctx->Lvts0Base, ctx->Lvts1Base, ctx->EfuseBase, ctx->QuerySysInfo);

    CpuFreqLoadEfuseCal(ctx);
    CpuFreqInitHardware(ctx);
    CpuFreqUpdateLoads(ctx); // seed baseline perf counters
    CpuFreqWriteDiagReg(ctx);

    WdfTimerStart(ctx->PollTimer, WDF_REL_TIMEOUT_IN_MS(GOV_PERIOD_MS));
    return STATUS_SUCCESS;
}

static NTSTATUS CpuFreqReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated) {
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PCPUFREQ_DEVICE_CONTEXT ctx = GetCpuFreqContext(Device);
    InterlockedExchange(&ctx->Stopping, 1);
    WdfTimerStop(ctx->PollTimer, TRUE);

    WdfWaitLockAcquire(ctx->Lock, NULL);
    if (ctx->Status.HwReady) {
        static const ULONG safeKhz[DOMAIN_COUNT] = { 1500000UL, 1800000UL, 2000000UL };
        for (ULONG d = 0; d < DOMAIN_COUNT; d++) {
            PCPUFREQ_DOMAIN_INFO info = &ctx->Status.Domains[d];
            if (info->LutCount > 0UL) {
                ULONG opp = CpuFreqFindOppNearKhz(info, ctx->LutAscending[d], safeKhz[d]);
                (VOID)CpuFreqApplyDomainOpp(ctx, d, opp);
            }
        }
        CpuFreqUpdateCci(ctx);
    }
    CpuFreqWriteDiagReg(ctx);
    WdfWaitLockRelease(ctx->Lock);

    if (ctx->EfuseBase) { MmUnmapIoSpace((PVOID)ctx->EfuseBase, MT6899_EFUSE_MAP_LEN); ctx->EfuseBase = NULL; }
    if (ctx->Lvts1Base) { MmUnmapIoSpace((PVOID)ctx->Lvts1Base, 0x1000UL);             ctx->Lvts1Base = NULL; }
    if (ctx->Lvts0Base) { MmUnmapIoSpace((PVOID)ctx->Lvts0Base, 0x1000UL);             ctx->Lvts0Base = NULL; }
    if (ctx->HwBase)    { MmUnmapIoSpace((PVOID)ctx->HwBase, ctx->HwLen);              ctx->HwBase = NULL; }
    if (ctx->FdvfsBase) { MmUnmapIoSpace((PVOID)ctx->FdvfsBase, ctx->FdvfsLen);        ctx->FdvfsBase = NULL; }
    if (ctx->CsramSys)  { MmUnmapIoSpace((PVOID)ctx->CsramSys, ctx->CsramLen);         ctx->CsramSys = NULL; }
    return STATUS_SUCCESS;
}

static NTSTATUS CpuFreqDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit) {
    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = CpuFreqPrepareHardware;
    pnp.EvtDeviceReleaseHardware = CpuFreqReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, CPUFREQ_DEVICE_CONTEXT);

    WDFDEVICE device;
    NTSTATUS st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st)) {
        CpuFreqLog("DeviceAdd WdfDeviceCreate=0x%08X", st);
        return st;
    }

    PCPUFREQ_DEVICE_CONTEXT ctx = GetCpuFreqContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;
    ctx->Stopping = 0;
    ctx->GoldenTemp = LVTS_DEF_GOLDEN_TEMP;
    ctx->GoldenTempHt = LVTS_DEF_GOLDEN_TEMP_HT;
    for (ULONG tc = 0; tc < LVTS_TC_COUNT; tc++) {
        ctx->TcGoldenTemp[tc] = LVTS_DEF_GOLDEN_TEMP;
    }
    for (ULONG i = 0; i < LVTS_SENSOR_COUNT; i++) {
        ctx->CoefA[i] = -60040L + (LONG)(((ULONGLONG)LVTS_DEF_COUNT_R * 280000ULL) / 14437ULL);
    }

    WDF_OBJECT_ATTRIBUTES lockAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&lockAttr);
    lockAttr.ParentObject = device;
    st = WdfWaitLockCreate(&lockAttr, &ctx->Lock);
    if (!NT_SUCCESS(st)) {
        CpuFreqLog("DeviceAdd WdfWaitLockCreate=0x%08X", st);
        return st;
    }

    WDF_TIMER_CONFIG tcfg;
    WDF_TIMER_CONFIG_INIT(&tcfg, CpuFreqTimerEvt);
    tcfg.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES tAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&tAttr);
    tAttr.ParentObject = device;
    tAttr.ExecutionLevel = WdfExecutionLevelPassive;
    st = WdfTimerCreate(&tcfg, &tAttr, &ctx->PollTimer);
    if (!NT_SUCCESS(st)) {
        CpuFreqLog("DeviceAdd WdfTimerCreate=0x%08X", st);
        return st;
    }

    DECLARE_CONST_UNICODE_STRING(dosName, L"\\DosDevices\\MT6899CpuFreq");
    (VOID)WdfDeviceCreateSymbolicLink(device, &dosName);

    WDF_IO_QUEUE_CONFIG qcfg;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qcfg, WdfIoQueueDispatchSequential);
    qcfg.EvtIoDeviceControl = CpuFreqEvtIoControl;
    WDF_OBJECT_ATTRIBUTES qAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&qAttr);
    qAttr.ExecutionLevel = WdfExecutionLevelPassive;
    st = WdfIoQueueCreate(device, &qcfg, &qAttr, NULL);
    CpuFreqLog("DeviceAdd done st=0x%08X", st);
    return st;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath) {
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, CpuFreqDeviceAdd);
    NTSTATUS st = WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
    CpuFreqLog("DriverEntry st=0x%08X", st);
    return st;
}
