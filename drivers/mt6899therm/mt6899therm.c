#include <ntddk.h>
#include <stdarg.h>
#include <ntstrsafe.h>
#include <wdf.h>
#include <initguid.h>
#include <wdmguid.h>
#include <poclass.h>
#include "mt6899_hw.h"

#define MT6899_THERM_TAG 'htBM'

// Verified from soc_temp_lvts.ko & fdt.dts (mediatek,mt6899-lvts):
// _CRS Mem0 = LVTS0 (0x10315000, AP/SoC: TC4..TC5, sensors 16..23)
// _CRS Mem1 = LVTS1 (0x10316000, MCU/CPU: TC0..TC3, sensors 0..15)
// _CRS Mem2 = TIA_NTC (0x1CC00000)
#define MT6899_EFUSE_PHYS       0x11F10000ULL
#define MT6899_EFUSE_MAP_LEN    0x1000UL
#define EFUSE_LVTS_DATA1_OFF    0x01E8UL // Verified on rodin HW (matches atag,devinfo[0x310..0x340]): w0=golden_temp, w1..12=24 count_r

#define LVTS_MSRCTL0_0          0x0090UL
#define LVTS_DEF_GOLDEN_TEMP    60UL     // 30.0 C (0.5 C units)
#define LVTS_DEF_GOLDEN_TEMP_HT 170UL    // 85.0 C (0.5 C units)
#define LVTS_DEF_COUNT_R        14437UL
#define LVTS_TC_COUNT           6UL      // TC0..TC3 (LVTS1 CPU/DSU), TC4..TC5 (LVTS0 SoC)
#define LVTS_SENSOR_COUNT       24UL
#define THERM_POLL_MS           2000UL

// Clamped thermal bounds in tenths of Kelvin
#define TEMP_MIN_DK             2532UL   // -20.0 C
#define TEMP_SAFE_DK            3082UL   //  35.0 C
#define TEMP_MAX_DK             3982UL   // 125.0 C

// Custom diagnostic IOCTL returning 4 raw LVTS words + computed temperature (dK)
#define IOCTL_MT6899_THERM_DUMP       CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_MT6899_THERM_GET_DETAIL CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS)

typedef struct _MT6899_THERM_DUMP {
    ULONG TempDeciK;
    ULONG RawMsr[4];
} MT6899_THERM_DUMP, *PMT6899_THERM_DUMP;

typedef struct _MT6899_THERM_DETAIL {
    ULONG TempDeciK;
    ULONG CaliMode;
    ULONG GoldenTemp;
    ULONG GoldenTempHt;
    ULONG ValidCnt;
    LONG  CpuMaxMc;
    LONG  SocMaxMc;
    LONG  MaxMc;
    LONG  TcMaxMc[LVTS_TC_COUNT];
    ULONG TcSampleRaw[LVTS_TC_COUNT];
    LONG  SensorTempMc[LVTS_SENSOR_COUNT];
    ULONG SensorRaw[LVTS_SENSOR_COUNT];
} MT6899_THERM_DETAIL, *PMT6899_THERM_DETAIL;

typedef struct _THERM_DEVICE_CONTEXT {
    WDFDEVICE       WdfDevice;
    WDFTIMER        PollTimer;
    volatile LONG   Stopping;

    volatile UCHAR* Lvts0Base;
    ULONG           Lvts0Len;
    volatile UCHAR* Lvts1Base;
    ULONG           Lvts1Len;
    volatile UCHAR* TiaBase;
    ULONG           TiaLen;
    volatile UCHAR* EfuseBase;
    ULONG           EfuseLen;

    ULONG           EfuseW0;
    ULONG           CaliMode;
    ULONG           GoldenTemp;
    ULONG           GoldenTempHt;
    ULONG           TcGoldenTemp[LVTS_TC_COUNT];
    LONG            CoefA[LVTS_SENSOR_COUNT];

    ULONG           PollTicks;
    ULONG           DiagValidCnt;
    LONG            DiagCpuMaxMc;
    LONG            DiagSocMaxMc;
    LONG            DiagMaxMc;
    ULONG           DiagRaw[4];
    LONG            DiagTcMaxMc[LVTS_TC_COUNT];
    ULONG           DiagTcRaw[LVTS_TC_COUNT];
    LONG            SensorTempMc[LVTS_SENSOR_COUNT];
    ULONG           SensorRaw[LVTS_SENSOR_COUNT];
    BOOLEAN         LoggedFirstSample;
} THERM_DEVICE_CONTEXT, *PTHERM_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(THERM_DEVICE_CONTEXT, GetThermContext);

static VOID ThermLog(_In_z_ const char *Fmt, ...) {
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
    RtlInitUnicodeString(&path, L"\\SystemRoot\\mt6899therm.log");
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

static VOID ThermWriteDiagReg(_In_ PTHERM_DEVICE_CONTEXT Ctx) {
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || !Ctx || !Ctx->WdfDevice) return;
    WDFKEY hKey = NULL;
    if (!NT_SUCCESS(WdfDeviceOpenRegistryKey(Ctx->WdfDevice, PLUGPLAY_REGKEY_DRIVER, KEY_SET_VALUE, WDF_NO_OBJECT_ATTRIBUTES, &hKey))) {
        return;
    }

    DECLARE_CONST_UNICODE_STRING(uGt,    L"DiagGoldenTemp");
    DECLARE_CONST_UNICODE_STRING(uGtHt,  L"DiagGoldenTempHt");
    DECLARE_CONST_UNICODE_STRING(uCm,    L"DiagCaliMode");
    DECLARE_CONST_UNICODE_STRING(uW0,    L"DiagEfuseW0");
    DECLARE_CONST_UNICODE_STRING(uVc,    L"DiagValidCnt");
    DECLARE_CONST_UNICODE_STRING(uCpu,   L"DiagCpuMaxMc");
    DECLARE_CONST_UNICODE_STRING(uSoc,   L"DiagSocMaxMc");
    DECLARE_CONST_UNICODE_STRING(uMax,   L"DiagMaxMc");
    DECLARE_CONST_UNICODE_STRING(uR0,    L"DiagRaw0");
    DECLARE_CONST_UNICODE_STRING(uR1,    L"DiagRaw1");
    DECLARE_CONST_UNICODE_STRING(uR2,    L"DiagRaw2");
    DECLARE_CONST_UNICODE_STRING(uR3,    L"DiagRaw3");
    DECLARE_CONST_UNICODE_STRING(uTc0M,  L"DiagTc0Mc");
    DECLARE_CONST_UNICODE_STRING(uTc1M,  L"DiagTc1Mc");
    DECLARE_CONST_UNICODE_STRING(uTc2M,  L"DiagTc2Mc");
    DECLARE_CONST_UNICODE_STRING(uTc3M,  L"DiagTc3Mc");
    DECLARE_CONST_UNICODE_STRING(uTc4M,  L"DiagTc4Mc");
    DECLARE_CONST_UNICODE_STRING(uTc5M,  L"DiagTc5Mc");
    DECLARE_CONST_UNICODE_STRING(uTc0R,  L"DiagTc0Raw");
    DECLARE_CONST_UNICODE_STRING(uTc1R,  L"DiagTc1Raw");
    DECLARE_CONST_UNICODE_STRING(uTc2R,  L"DiagTc2Raw");
    DECLARE_CONST_UNICODE_STRING(uTc3R,  L"DiagTc3Raw");
    DECLARE_CONST_UNICODE_STRING(uTc4R,  L"DiagTc4Raw");
    DECLARE_CONST_UNICODE_STRING(uTc5R,  L"DiagTc5Raw");

    WdfRegistryAssignULong(hKey, &uGt,   Ctx->GoldenTemp);
    WdfRegistryAssignULong(hKey, &uGtHt, Ctx->GoldenTempHt);
    WdfRegistryAssignULong(hKey, &uCm,   Ctx->CaliMode);
    WdfRegistryAssignULong(hKey, &uW0,   Ctx->EfuseW0);
    WdfRegistryAssignULong(hKey, &uVc,   Ctx->DiagValidCnt);
    WdfRegistryAssignULong(hKey, &uCpu,  (ULONG)Ctx->DiagCpuMaxMc);
    WdfRegistryAssignULong(hKey, &uSoc,  (ULONG)Ctx->DiagSocMaxMc);
    WdfRegistryAssignULong(hKey, &uMax,  (ULONG)Ctx->DiagMaxMc);
    WdfRegistryAssignULong(hKey, &uR0,   Ctx->DiagRaw[0]);
    WdfRegistryAssignULong(hKey, &uR1,   Ctx->DiagRaw[1]);
    WdfRegistryAssignULong(hKey, &uR2,   Ctx->DiagRaw[2]);
    WdfRegistryAssignULong(hKey, &uR3,   Ctx->DiagRaw[3]);
    WdfRegistryAssignULong(hKey, &uTc0M, (ULONG)Ctx->DiagTcMaxMc[0]);
    WdfRegistryAssignULong(hKey, &uTc1M, (ULONG)Ctx->DiagTcMaxMc[1]);
    WdfRegistryAssignULong(hKey, &uTc2M, (ULONG)Ctx->DiagTcMaxMc[2]);
    WdfRegistryAssignULong(hKey, &uTc3M, (ULONG)Ctx->DiagTcMaxMc[3]);
    WdfRegistryAssignULong(hKey, &uTc4M, (ULONG)Ctx->DiagTcMaxMc[4]);
    WdfRegistryAssignULong(hKey, &uTc5M, (ULONG)Ctx->DiagTcMaxMc[5]);
    WdfRegistryAssignULong(hKey, &uTc0R, Ctx->DiagTcRaw[0]);
    WdfRegistryAssignULong(hKey, &uTc1R, Ctx->DiagTcRaw[1]);
    WdfRegistryAssignULong(hKey, &uTc2R, Ctx->DiagTcRaw[2]);
    WdfRegistryAssignULong(hKey, &uTc3R, Ctx->DiagTcRaw[3]);
    WdfRegistryAssignULong(hKey, &uTc4R, Ctx->DiagTcRaw[4]);
    WdfRegistryAssignULong(hKey, &uTc5R, Ctx->DiagTcRaw[5]);

    WdfRegistryClose(hKey);
}

static VOID ThermLoadEfuseCal(_In_ PTHERM_DEVICE_CONTEXT Ctx) {
    ULONG w0 = 0UL;
    ULONG gt = LVTS_DEF_GOLDEN_TEMP;
    ULONG gtHt = LVTS_DEF_GOLDEN_TEMP_HT;
    ULONG efuseGt = 0UL;
    ULONG efuseGtHt = 0UL;
    ULONG caliMode = 0UL;
    ULONG efuseCalCnt = 0UL;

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
    Ctx->EfuseW0      = w0;
    Ctx->CaliMode     = caliMode;
    Ctx->GoldenTemp   = gt;
    Ctx->GoldenTempHt = gtHt;
    for (ULONG tc = 0; tc < LVTS_TC_COUNT; tc++) {
        // Verified from soc_temp_lvts.ko (mt6899_tc_settings): TC0 & TC1 have has_ht=1
        Ctx->TcGoldenTemp[tc] = (caliMode == 1UL && tc < 2UL) ? gtHt : gt;
    }

    for (ULONG i = 0; i < 12UL; i++) {
        ULONG w = Ctx->EfuseBase ? MtkRegRead32(Ctx->EfuseBase, EFUSE_LVTS_DATA1_OFF + (i + 1UL) * 4UL) : 0UL;
        ULONG crEven = (w >> 16) & 0xFFFFUL;
        ULONG crOdd  = w & 0xFFFFUL;

        if (crEven >= 5000UL && crEven <= 30000UL) {
            efuseCalCnt++;
        } else {
            crEven = LVTS_DEF_COUNT_R;
        }
        if (crOdd >= 5000UL && crOdd <= 30000UL) {
            efuseCalCnt++;
        } else {
            crOdd = LVTS_DEF_COUNT_R;
        }

        Ctx->CoefA[i * 2UL]       = -60040L + (LONG)(((ULONGLONG)crEven * 280000ULL) / 14437ULL);
        Ctx->CoefA[i * 2UL + 1UL] = -60040L + (LONG)(((ULONGLONG)crOdd  * 280000ULL) / 14437ULL);
    }

    ThermLog("EfuseCal off=0x%04X efuse=%p w0=0x%08X caliMode=%u gt=%u(raw=%u) gtHt=%u(raw=%u) cal=%u/%u coef0=%d coef8=%d coef16=%d",
        EFUSE_LVTS_DATA1_OFF, Ctx->EfuseBase, w0, caliMode, gt, efuseGt, gtHt, efuseGtHt, efuseCalCnt, LVTS_SENSOR_COUNT,
        Ctx->CoefA[0], Ctx->CoefA[8], Ctx->CoefA[16]);
}

static LONG LvtsRawToTempMc(_In_ const THERM_DEVICE_CONTEXT *Ctx, _In_ ULONG SensorIdx, _In_ ULONG Raw) {
    if (SensorIdx >= LVTS_SENSOR_COUNT || Raw == 0UL) return 0;
    ULONG tcIdx = SensorIdx / 4UL;
    if (tcIdx >= LVTS_TC_COUNT) return 0;
    LONGLONG coef = (LONGLONG)Ctx->CoefA[SensorIdx];
    LONGLONG term = ((coef << 14) / (LONGLONG)Raw) - coef;
    return (LONG)(term + (LONGLONG)Ctx->TcGoldenTemp[tcIdx] * 500LL);
}

static ULONG ThermSampleAllSensors(
    _In_ PTHERM_DEVICE_CONTEXT Ctx,
    _Out_opt_ PULONG OutRaw4
) {
    LONG cpuMax = -200000L;
    LONG socMax = -200000L;
    ULONG validCnt = 0;
    ULONG raw4[4] = { 0, 0, 0, 0 };
    ULONG rawIdx = 0;

    RtlZeroMemory(Ctx->SensorTempMc, sizeof(Ctx->SensorTempMc));
    RtlZeroMemory(Ctx->SensorRaw, sizeof(Ctx->SensorRaw));
    RtlZeroMemory(Ctx->DiagTcRaw, sizeof(Ctx->DiagTcRaw));
    for (ULONG tc = 0; tc < LVTS_TC_COUNT; tc++) {
        Ctx->DiagTcMaxMc[tc] = -200000L;
    }

    // LVTS1 (MCU/CPU): TC0..TC3 at +0x000, +0x100, +0x200, +0x300 -> sensors 0..15
    if (Ctx->Lvts1Base) {
        for (ULONG tc = 0; tc < 4UL; tc++) {
            ULONG tcOff = tc * 0x100UL;
            if (tcOff + LVTS_MSRCTL0_0 + 16UL > Ctx->Lvts1Len) break;
            for (ULONG m = 0; m < 4UL; m++) {
                ULONG sIdx = tc * 4UL + m;
                ULONG raw = MtkRegRead32(Ctx->Lvts1Base, tcOff + LVTS_MSRCTL0_0 + m * 4UL) & 0xFFFFUL;
                Ctx->SensorRaw[sIdx] = raw;
                if (Ctx->DiagTcRaw[tc] == 0UL && raw != 0UL) {
                    Ctx->DiagTcRaw[tc] = raw;
                }
                if (rawIdx < 4UL && raw != 0UL) {
                    raw4[rawIdx++] = raw;
                }
                if (raw > 1000UL && raw < 60000UL) {
                    LONG mc = LvtsRawToTempMc(Ctx, sIdx, raw);
                    if (mc >= -20000L && mc <= 130000L) {
                        validCnt++;
                        Ctx->SensorTempMc[sIdx] = mc;
                        if (mc > Ctx->DiagTcMaxMc[tc]) Ctx->DiagTcMaxMc[tc] = mc;
                        if (mc > cpuMax) cpuMax = mc;
                    }
                }
            }
        }
    }

    // LVTS0 (AP/SoC): TC4..TC5 at +0x000, +0x100 -> sensors 16..23
    if (Ctx->Lvts0Base) {
        for (ULONG tc = 0; tc < 2UL; tc++) {
            ULONG tcIdx = 4UL + tc;
            ULONG tcOff = tc * 0x100UL;
            if (tcOff + LVTS_MSRCTL0_0 + 16UL > Ctx->Lvts0Len) break;
            for (ULONG m = 0; m < 4UL; m++) {
                ULONG sIdx = 16UL + tc * 4UL + m;
                ULONG raw = MtkRegRead32(Ctx->Lvts0Base, tcOff + LVTS_MSRCTL0_0 + m * 4UL) & 0xFFFFUL;
                Ctx->SensorRaw[sIdx] = raw;
                if (Ctx->DiagTcRaw[tcIdx] == 0UL && raw != 0UL) {
                    Ctx->DiagTcRaw[tcIdx] = raw;
                }
                if (rawIdx < 4UL && raw != 0UL) {
                    raw4[rawIdx++] = raw;
                }
                if (raw > 1000UL && raw < 60000UL) {
                    LONG mc = LvtsRawToTempMc(Ctx, sIdx, raw);
                    if (mc >= -20000L && mc <= 130000L) {
                        validCnt++;
                        Ctx->SensorTempMc[sIdx] = mc;
                        if (mc > Ctx->DiagTcMaxMc[tcIdx]) Ctx->DiagTcMaxMc[tcIdx] = mc;
                        if (mc > socMax) socMax = mc;
                    }
                }
            }
        }
    }

    for (ULONG tc = 0; tc < LVTS_TC_COUNT; tc++) {
        if (Ctx->DiagTcMaxMc[tc] <= -100000L) {
            Ctx->DiagTcMaxMc[tc] = 0L;
        }
    }

    if (OutRaw4) {
        RtlCopyMemory(OutRaw4, raw4, sizeof(raw4));
    }
    RtlCopyMemory(Ctx->DiagRaw, raw4, sizeof(raw4));
    Ctx->DiagValidCnt = validCnt;

    if (validCnt == 0UL) {
        Ctx->DiagCpuMaxMc = 35000L;
        Ctx->DiagSocMaxMc = 35000L;
        Ctx->DiagMaxMc    = 35000L;
        return TEMP_SAFE_DK;
    }

    LONG allMax = cpuMax;
    if (socMax > allMax) allMax = socMax;
    Ctx->DiagCpuMaxMc = (cpuMax > -100000L) ? cpuMax : allMax;
    Ctx->DiagSocMaxMc = (socMax > -100000L) ? socMax : allMax;
    Ctx->DiagMaxMc    = allMax;

    LONG dkSigned = 2732L + (allMax / 100L);
    if (dkSigned < (LONG)TEMP_MIN_DK) dkSigned = (LONG)TEMP_MIN_DK;
    if (dkSigned > (LONG)TEMP_MAX_DK) dkSigned = (LONG)TEMP_MAX_DK;
    return (ULONG)dkSigned;
}

static VOID ThermPollTimerEvt(_In_ WDFTIMER Timer) {
    PTHERM_DEVICE_CONTEXT ctx = GetThermContext(WdfTimerGetParentObject(Timer));
    ULONG dk = ThermSampleAllSensors(ctx, NULL);
    ThermWriteDiagReg(ctx);
    ctx->PollTicks++;
    if (!ctx->LoggedFirstSample) {
        ctx->LoggedFirstSample = TRUE;
        ThermLog("FirstSample dk=%u valid=%u cpuMc=%d socMc=%d maxMc=%d tcMc=(%d,%d,%d,%d,%d,%d) tcRaw=(%u,%u,%u,%u,%u,%u)",
            dk, ctx->DiagValidCnt, ctx->DiagCpuMaxMc, ctx->DiagSocMaxMc, ctx->DiagMaxMc,
            ctx->DiagTcMaxMc[0], ctx->DiagTcMaxMc[1], ctx->DiagTcMaxMc[2],
            ctx->DiagTcMaxMc[3], ctx->DiagTcMaxMc[4], ctx->DiagTcMaxMc[5],
            ctx->DiagTcRaw[0], ctx->DiagTcRaw[1], ctx->DiagTcRaw[2],
            ctx->DiagTcRaw[3], ctx->DiagTcRaw[4], ctx->DiagTcRaw[5]);
    } else if ((ctx->PollTicks % 15UL) == 0UL) {
        ThermLog("[HB] dk=%u valid=%u cpu=%d soc=%d tc=(%d,%d,%d,%d,%d,%d)",
            dk, ctx->DiagValidCnt, ctx->DiagCpuMaxMc, ctx->DiagSocMaxMc,
            ctx->DiagTcMaxMc[0], ctx->DiagTcMaxMc[1], ctx->DiagTcMaxMc[2],
            ctx->DiagTcMaxMc[3], ctx->DiagTcMaxMc[4], ctx->DiagTcMaxMc[5]);
    }

    if (InterlockedCompareExchange(&ctx->Stopping, 0, 0) == 0) {
        WdfTimerStart(Timer, WDF_REL_TIMEOUT_IN_MS(THERM_POLL_MS));
    }
}

static VOID ThermEvtIoDeviceControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(InputBufferLength);
    WDFDEVICE dev = WdfIoQueueGetDevice(Queue);
    PTHERM_DEVICE_CONTEXT ctx = GetThermContext(dev);
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    size_t info = 0;

    if (IoControlCode == IOCTL_THERMAL_READ_TEMPERATURE) {
        PULONG outTemp = NULL;
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), (PVOID *)&outTemp, NULL);
        if (NT_SUCCESS(status) && OutputBufferLength >= sizeof(ULONG)) {
            *outTemp = ThermSampleAllSensors(ctx, NULL);
            info = sizeof(ULONG);
        } else {
            status = STATUS_BUFFER_TOO_SMALL;
        }
    } else if (IoControlCode == IOCTL_MT6899_THERM_DUMP) {
        PMT6899_THERM_DUMP outDump = NULL;
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_THERM_DUMP), (PVOID *)&outDump, NULL);
        if (NT_SUCCESS(status) && OutputBufferLength >= sizeof(MT6899_THERM_DUMP)) {
            RtlZeroMemory(outDump, sizeof(*outDump));
            outDump->TempDeciK = ThermSampleAllSensors(ctx, outDump->RawMsr);
            info = sizeof(MT6899_THERM_DUMP);
        } else {
            status = STATUS_BUFFER_TOO_SMALL;
        }
    } else if (IoControlCode == IOCTL_MT6899_THERM_GET_DETAIL) {
        PMT6899_THERM_DETAIL outDet = NULL;
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_THERM_DETAIL), (PVOID *)&outDet, NULL);
        if (NT_SUCCESS(status) && OutputBufferLength >= sizeof(MT6899_THERM_DETAIL)) {
            RtlZeroMemory(outDet, sizeof(*outDet));
            outDet->TempDeciK    = ThermSampleAllSensors(ctx, NULL);
            outDet->CaliMode     = ctx->CaliMode;
            outDet->GoldenTemp   = ctx->GoldenTemp;
            outDet->GoldenTempHt = ctx->GoldenTempHt;
            outDet->ValidCnt     = ctx->DiagValidCnt;
            outDet->CpuMaxMc     = ctx->DiagCpuMaxMc;
            outDet->SocMaxMc     = ctx->DiagSocMaxMc;
            outDet->MaxMc        = ctx->DiagMaxMc;
            RtlCopyMemory(outDet->TcMaxMc, ctx->DiagTcMaxMc, sizeof(outDet->TcMaxMc));
            RtlCopyMemory(outDet->TcSampleRaw, ctx->DiagTcRaw, sizeof(outDet->TcSampleRaw));
            RtlCopyMemory(outDet->SensorTempMc, ctx->SensorTempMc, sizeof(outDet->SensorTempMc));
            RtlCopyMemory(outDet->SensorRaw, ctx->SensorRaw, sizeof(outDet->SensorRaw));
            info = sizeof(MT6899_THERM_DETAIL);
        } else {
            status = STATUS_BUFFER_TOO_SMALL;
        }
    }

    WdfRequestCompleteWithInformation(Request, status, info);
}

static NTSTATUS ThermEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    PTHERM_DEVICE_CONTEXT ctx = GetThermContext(Device);
    UNREFERENCED_PARAMETER(ResourcesRaw);

    ULONG memIdx = 0;
    ULONG count = WdfCmResourceListGetCount(ResourcesTranslated);
    for (ULONG i = 0; i < count; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (!desc || desc->Type != CmResourceTypeMemory) continue;
        PVOID mapped = MmMapIoSpaceEx(desc->u.Memory.Start, desc->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        if (mapped) {
            if (memIdx == 0) {
                ctx->Lvts0Base = (volatile UCHAR *)mapped;
                ctx->Lvts0Len = desc->u.Memory.Length;
            } else if (memIdx == 1) {
                ctx->Lvts1Base = (volatile UCHAR *)mapped;
                ctx->Lvts1Len = desc->u.Memory.Length;
            } else if (memIdx == 2) {
                ctx->TiaBase = (volatile UCHAR *)mapped;
                ctx->TiaLen = desc->u.Memory.Length;
            } else {
                MmUnmapIoSpace(mapped, desc->u.Memory.Length);
            }
            memIdx++;
        }
    }

    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = (LONGLONG)MT6899_EFUSE_PHYS;
        ctx->EfuseLen = MT6899_EFUSE_MAP_LEN;
        ctx->EfuseBase = (volatile UCHAR *)MmMapIoSpaceEx(pa, MT6899_EFUSE_MAP_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    }

    InterlockedExchange(&ctx->Stopping, 0);
    ThermLoadEfuseCal(ctx);
    ULONG dk = ThermSampleAllSensors(ctx, NULL);
    ThermWriteDiagReg(ctx);
    ctx->LoggedFirstSample = TRUE;
    ThermLog("PrepareHardware lvts0=%p(%u) lvts1=%p(%u) tia=%p efuse=%p dk=%u valid=%u cpuMc=%d socMc=%d maxMc=%d tcMc=(%d,%d,%d,%d,%d,%d) tcRaw=(%u,%u,%u,%u,%u,%u)",
        ctx->Lvts0Base, ctx->Lvts0Len, ctx->Lvts1Base, ctx->Lvts1Len, ctx->TiaBase, ctx->EfuseBase,
        dk, ctx->DiagValidCnt, ctx->DiagCpuMaxMc, ctx->DiagSocMaxMc, ctx->DiagMaxMc,
        ctx->DiagTcMaxMc[0], ctx->DiagTcMaxMc[1], ctx->DiagTcMaxMc[2],
        ctx->DiagTcMaxMc[3], ctx->DiagTcMaxMc[4], ctx->DiagTcMaxMc[5],
        ctx->DiagTcRaw[0], ctx->DiagTcRaw[1], ctx->DiagTcRaw[2],
        ctx->DiagTcRaw[3], ctx->DiagTcRaw[4], ctx->DiagTcRaw[5]);

    WdfTimerStart(ctx->PollTimer, WDF_REL_TIMEOUT_IN_MS(THERM_POLL_MS));
    return STATUS_SUCCESS;
}

static NTSTATUS ThermEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    PTHERM_DEVICE_CONTEXT ctx = GetThermContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);

    InterlockedExchange(&ctx->Stopping, 1);
    WdfTimerStop(ctx->PollTimer, TRUE);
    if (ctx->EfuseBase) { MmUnmapIoSpace((PVOID)ctx->EfuseBase, ctx->EfuseLen); ctx->EfuseBase = NULL; }
    if (ctx->Lvts0Base) { MmUnmapIoSpace((PVOID)ctx->Lvts0Base, ctx->Lvts0Len); ctx->Lvts0Base = NULL; }
    if (ctx->Lvts1Base) { MmUnmapIoSpace((PVOID)ctx->Lvts1Base, ctx->Lvts1Len); ctx->Lvts1Base = NULL; }
    if (ctx->TiaBase)   { MmUnmapIoSpace((PVOID)ctx->TiaBase,   ctx->TiaLen);   ctx->TiaBase = NULL; }
    return STATUS_SUCCESS;
}

static NTSTATUS ThermEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit
) {
    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDevicePrepareHardware = ThermEvtPrepareHardware;
    pnpCallbacks.EvtDeviceReleaseHardware = ThermEvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, THERM_DEVICE_CONTEXT);

    WDFDEVICE device;
    NTSTATUS status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) {
        ThermLog("DeviceAdd WdfDeviceCreate=0x%08X", status);
        return status;
    }

    PTHERM_DEVICE_CONTEXT ctx = GetThermContext(device);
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

    WDF_TIMER_CONFIG tcfg;
    WDF_TIMER_CONFIG_INIT(&tcfg, ThermPollTimerEvt);
    tcfg.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES tAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&tAttr);
    tAttr.ParentObject = device;
    tAttr.ExecutionLevel = WdfExecutionLevelPassive;
    status = WdfTimerCreate(&tcfg, &tAttr, &ctx->PollTimer);
    if (!NT_SUCCESS(status)) {
        ThermLog("DeviceAdd WdfTimerCreate=0x%08X", status);
        return status;
    }

    DECLARE_CONST_UNICODE_STRING(dosName, L"\\DosDevices\\MT6899Therm");
    (VOID)WdfDeviceCreateSymbolicLink(device, &dosName);

    WDF_IO_QUEUE_CONFIG qCfg;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qCfg, WdfIoQueueDispatchSequential);
    qCfg.EvtIoDeviceControl = ThermEvtIoDeviceControl;
    WDF_OBJECT_ATTRIBUTES qAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&qAttr);
    qAttr.ExecutionLevel = WdfExecutionLevelPassive;
    status = WdfIoQueueCreate(device, &qCfg, &qAttr, WDF_NO_HANDLE);
    if (!NT_SUCCESS(status)) {
        ThermLog("DeviceAdd WdfIoQueueCreate=0x%08X", status);
        return status;
    }

    (VOID)WdfDeviceCreateDeviceInterface(device, &GUID_DEVICE_THERMAL_ZONE, NULL);
    ThermLog("DeviceAdd done st=0x%08X", status);
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath
) {
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, ThermEvtDeviceAdd);
    NTSTATUS st = WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
    ThermLog("DriverEntry st=0x%08X", st);
    return st;
}
