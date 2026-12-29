#include <ntddk.h>
#include <wdf.h>
#include <UcmucsiCx.h>
#include <stdarg.h>
#include <ntstrsafe.h>
#include "mt6899_chg_iface.h"

#define MT6899_CHG_TAG          'ghCM'
#define CHG_LOG_PATH_W          L"\\SystemRoot\\mt6899chg.log"
#define CHG_LOG_MAX_BYTES       (256UL * 1024UL)

// Diagnostic IOCTLs on \\.\MT6899Charger (non-UCMUCSI callers)
#define IOCTL_MT6899_CHG_GET_STATUS         CTL_CODE(FILE_DEVICE_UNKNOWN, 0x820, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_CHG_SET_LIMITS         CTL_CODE(FILE_DEVICE_UNKNOWN, 0x821, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_CHG_GET_FULL_TELEMETRY CTL_CODE(FILE_DEVICE_UNKNOWN, 0x822, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _MT6899_CHG_STATUS {
    BOOLEAN VbusPresent;
    BOOLEAN FastChargeIcDetected;
    UCHAR   ChgStat0;
    UCHAR   CcStatus;
    UCHAR   RoleCtrl;
    UCHAR   PowerStatus9F;
    USHORT  VbusMv;
    USHORT  CpVbusMv;
    SHORT   CpIbusMa;
} MT6899_CHG_STATUS, *PMT6899_CHG_STATUS;

typedef struct _MT6899_CHG_LIMITS {
    ULONG   InputCurrentMa;
    ULONG   ChargeVoltageMv;
} MT6899_CHG_LIMITS, *PMT6899_CHG_LIMITS;

typedef struct _CHG_LOGGER {
    WDFWAITLOCK Lock;
    ULONG       BytesWritten;
    ULONGLONG   StartTimeMs;
    BOOLEAN     Initialized;
    BOOLEAN     Disabled;
} CHG_LOGGER, *PCHG_LOGGER;

typedef struct _CHG_DEVICE_CONTEXT {
    WDFDEVICE                 WdfDevice;
    UCMUCSIPPM                Ppm;
    WDFQUEUE                  UserQueue;
    WDFQUEUE                  CmdQueue;
    WDFWAITLOCK               Lock;
    WDFTIMER                  PollTimer;
    WDFWORKITEM               NotifyWorkItem;
    CHG_LOGGER                Log;

    UCSI_DATA_BLOCK           UcsiBlock;
    UCSI_DATA_BLOCK           NotifyBlock;
    BOOLEAN                   NotifyPending;
    BOOLEAN                   Stopping;
    UCSI_GET_ERROR_STATUS_IN  LastError;
    USHORT                    NotifyMask;
    USHORT                    PendingConnChangeMask;

    BOOLEAN                   BattLinkOk;
    BOOLEAN                   LastBattLinkOk;
    BOOLEAN                   LastConnected;
    BOOLEAN                   LastOtgActive;
    BOOLEAN                   LastVbus;
    BOOLEAN                   LastPdActive;
    UCHAR                     LastCapCount;
    UCHAR                     LastActiveObjPos;
    UCHAR                     LastChgState;
    ULONG                     LastReqMv;
    ULONG                     LastLoggedPollMs;

    MT6899_CHG_STATUS         Telemetry;
    MT6899_BATT_CHG_TELEMETRY FullTelem;
} CHG_DEVICE_CONTEXT, *PCHG_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(CHG_DEVICE_CONTEXT, GetChgContext);

//
// Lightweight PASSIVE-level file logger -> \SystemRoot\mt6899chg.log
//
static __inline ULONGLONG ChgTickMs(VOID) {
    return KeQueryInterruptTime() / 10000ULL;
}

static VOID ChgLogRawAppend(_In_ PCHG_LOGGER Log, _In_reads_(Len) const CHAR *Text, _In_ ULONG Len) {
    if (!Log || !Log->Initialized || Log->Disabled || Len == 0) return;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;
    if (Log->BytesWritten + Len > CHG_LOG_MAX_BYTES) {
        Log->Disabled = TRUE;
        return;
    }

    UNICODE_STRING path;
    RtlInitUnicodeString(&path, CHG_LOG_PATH_W);

    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    HANDLE hFile = NULL;
    IO_STATUS_BLOCK iosb;
    RtlZeroMemory(&iosb, sizeof(iosb));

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
    if (!NT_SUCCESS(st) || !hFile) return;

    LARGE_INTEGER offset;
    offset.QuadPart = -1;
    st = ZwWriteFile(hFile, NULL, NULL, NULL, &iosb, (PVOID)Text, Len, &offset, NULL);
    if (NT_SUCCESS(st)) {
        Log->BytesWritten += (ULONG)iosb.Information;
    }
    ZwClose(hFile);
}

static VOID ChgLogInit(_Inout_ PCHG_LOGGER Log) {
    if (!Log || !Log->Lock) return;
    Log->BytesWritten = 0;
    Log->StartTimeMs = ChgTickMs();
    Log->Disabled = FALSE;
    Log->Initialized = TRUE;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;

    UNICODE_STRING path;
    RtlInitUnicodeString(&path, CHG_LOG_PATH_W);
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    HANDLE hFile = NULL;
    IO_STATUS_BLOCK iosb;
    RtlZeroMemory(&iosb, sizeof(iosb));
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
        static const CHAR banner[] = "=== MT6899 USB-C PD / OTG / UCSI PPM Log (v1.2.0.0, zero raw I2C) ===\r\n";
        st = ZwWriteFile(hFile, NULL, NULL, NULL, &iosb, (PVOID)banner, (ULONG)(sizeof(banner) - 1), NULL, NULL);
        if (NT_SUCCESS(st)) {
            Log->BytesWritten = (ULONG)iosb.Information;
        }
        ZwClose(hFile);
    }
}

static VOID ChgLogWrite(_In_opt_ PCHG_LOGGER Log, _In_z_ const CHAR *Fmt, ...) {
    if (!Log || !Log->Initialized || Log->Disabled || !Fmt) return;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;

    CHAR msg[384];
    CHAR line[448];
    va_list args;
    va_start(args, Fmt);
    NTSTATUS st = RtlStringCbVPrintfA(msg, sizeof(msg), Fmt, args);
    va_end(args);
    if (!NT_SUCCESS(st) && st != STATUS_BUFFER_OVERFLOW) return;
    msg[sizeof(msg) - 1] = '\0';

    ULONGLONG relMs = ChgTickMs() - Log->StartTimeMs;
    st = RtlStringCbPrintfA(line, sizeof(line), "[%8I64u] %s\r\n", relMs, msg);
    if (!NT_SUCCESS(st) && st != STATUS_BUFFER_OVERFLOW) return;
    line[sizeof(line) - 1] = '\0';

    size_t len = 0;
    if (!NT_SUCCESS(RtlStringCbLengthA(line, sizeof(line), &len)) || len == 0) return;

    WdfWaitLockAcquire(Log->Lock, NULL);
    ChgLogRawAppend(Log, line, (ULONG)len);
    WdfWaitLockRelease(Log->Lock);
}

//
// PnP-safe telemetry query from mt6899batt.sys (sole owner of I2C5/I2C10/GPIO77).
// Never holds a persistent handle so mt6899batt can reload live without rebooting.
//
static NTSTATUS ChgQueryBattTelemetry(_Out_ PMT6899_BATT_CHG_TELEMETRY OutTelem) {
    RtlZeroMemory(OutTelem, sizeof(*OutTelem));
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return STATUS_INVALID_DEVICE_STATE;
    }

    UNICODE_STRING symName;
    RtlInitUnicodeString(&symName, MT6899_BATT_CHG_SYMLINK);

    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &symName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    HANDLE hBatt = NULL;
    IO_STATUS_BLOCK iosb;
    RtlZeroMemory(&iosb, sizeof(iosb));

    NTSTATUS st = ZwCreateFile(
        &hBatt,
        FILE_READ_DATA | SYNCHRONIZE,
        &oa,
        &iosb,
        NULL,
        FILE_ATTRIBUTE_NORMAL,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        FILE_OPEN,
        FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
        NULL,
        0
    );
    if (!NT_SUCCESS(st) || !hBatt) {
        return NT_SUCCESS(st) ? STATUS_UNSUCCESSFUL : st;
    }

    RtlZeroMemory(&iosb, sizeof(iosb));
    st = ZwDeviceIoControlFile(
        hBatt,
        NULL,
        NULL,
        NULL,
        &iosb,
        IOCTL_MT6899_BATT_GET_CHG_TELEMETRY,
        NULL,
        0,
        OutTelem,
        sizeof(*OutTelem)
    );
    ZwClose(hBatt);

    if (!NT_SUCCESS(st)) {
        return st;
    }
    if (iosb.Information < sizeof(*OutTelem) ||
        OutTelem->Version != MT6899_BATT_CHG_TELEM_VERSION ||
        OutTelem->Size != sizeof(*OutTelem)) {
        return STATUS_REVISION_MISMATCH;
    }
    if (OutTelem->CapCount > MT6899_PD_MAX_PDOS) {
        OutTelem->CapCount = MT6899_PD_MAX_PDOS;
    }
    return STATUS_SUCCESS;
}

static UCHAR ChgComputeChargingStatus(_In_ const MT6899_BATT_CHG_TELEMETRY *T) {
    if (T->CurrentMa > 25L) {
        return (T->CpEnabled || T->CurrentMa >= 1500L)
            ? UcsiBatteryChargingNominal
            : UcsiBatteryChargingSlowCharging;
    }
    if (T->PowerOnline) {
        return (T->TargetFccMa == 0UL)
            ? UcsiBatteryChargingNotCharging
            : UcsiBatteryChargingTrickleCharging;
    }
    return UcsiBatteryChargingNotCharging;
}

static VOID ChgUpdateLegacyStatus(_Inout_ PCHG_DEVICE_CONTEXT Ctx, _In_ const MT6899_BATT_CHG_TELEMETRY *T) {
    BOOLEAN vbusPresent = T->PowerOnline || T->Mt6375PwrRdy || T->CpEnabled || (T->VbusMv >= 3500UL);
    Ctx->Telemetry.VbusPresent = vbusPresent;
    Ctx->Telemetry.FastChargeIcDetected = T->Sc8581Present;
    Ctx->Telemetry.ChgStat0 = T->ChgStat0;
    Ctx->Telemetry.CcStatus = T->CcStatus;
    Ctx->Telemetry.RoleCtrl = T->RoleCtrl;
    Ctx->Telemetry.PowerStatus9F = T->PowerStatus9F;
    Ctx->Telemetry.VbusMv = (T->VbusMv > 0xFFFFUL) ? 0xFFFFU : (USHORT)T->VbusMv;
    Ctx->Telemetry.CpVbusMv = T->CpEnabled ? Ctx->Telemetry.VbusMv : 0U;
    LONG ibus = (LONG)T->IbusMa;
    if (ibus > 32767L) ibus = 32767L;
    Ctx->Telemetry.CpIbusMa = T->CpEnabled ? (SHORT)ibus : 0;
}

static BOOLEAN ChgPollHardware(_In_ PCHG_DEVICE_CONTEXT Ctx, _Out_opt_ PBOOLEAN OutLinkChanged) {
    if (OutLinkChanged) *OutLinkChanged = FALSE;

    MT6899_BATT_CHG_TELEMETRY snap;
    NTSTATUS st = ChgQueryBattTelemetry(&snap);
    BOOLEAN ok = NT_SUCCESS(st);

    WdfWaitLockAcquire(Ctx->Lock, NULL);
    BOOLEAN prevOk = Ctx->BattLinkOk;
    Ctx->BattLinkOk = ok;
    if (ok) {
        Ctx->FullTelem = snap;
        ChgUpdateLegacyStatus(Ctx, &snap);
    }
    WdfWaitLockRelease(Ctx->Lock);

    if (prevOk != ok) {
        if (OutLinkChanged) *OutLinkChanged = TRUE;
        if (ok) {
            ChgLogWrite(&Ctx->Log,
                "BATT link UP: valid=%u att=%u pwr=%u sc8581=%u xmAuth=%u caps=%u vbus=%lu ibus=%lu tbat=%ld.%ld soc=%lu%%",
                snap.ValidHardware ? 1 : 0, snap.Attached ? 1 : 0, snap.PowerOnline ? 1 : 0,
                snap.Sc8581Present ? 1 : 0, snap.XiaomiAuthVerified ? 1 : 0, snap.CapCount,
                snap.VbusMv, snap.IbusMa,
                snap.TempDeciC / 10L, (snap.TempDeciC < 0 ? -snap.TempDeciC : snap.TempDeciC) % 10L,
                snap.RsocPct);
        } else {
            ChgLogWrite(&Ctx->Log, "BATT link DOWN: st=0x%08X (keeping cached state)", st);
        }
    }
    return ok;
}

static ULONG ChgBuildLiveRdo(_In_ const MT6899_BATT_CHG_TELEMETRY *T) {
    if (T->PdContractActive && T->ActiveObjPos >= 1U && T->ActiveObjPos <= MT6899_PD_MAX_PDOS) {
        if (T->ActiveIsPps) {
            ULONG v20 = (T->ActiveReqMv / 20UL) & 0x7FFUL;
            ULONG i50 = (T->ActiveReqMa / 50UL) & 0x7FUL;
            return ((ULONG)T->ActiveObjPos << 28) | (1UL << 24) /* NoUsbSuspend */ | (v20 << 9) | i50;
        }
        ULONG i10 = (T->ActiveReqMa / 10UL) & 0x3FFUL;
        return ((ULONG)T->ActiveObjPos << 28) | (1UL << 24) /* NoUsbSuspend */ | (i10 << 10) | i10;
    }
    if (T->Attached || T->PowerOnline) {
        return 0x1004B04BUL; // Safe 5V fallback representation
    }
    return 0UL;
}

static VOID ChgSetError(_Inout_ PCHG_DEVICE_CONTEXT Ctx, _Inout_ UCSI_DATA_BLOCK *Blk, _In_ USHORT ErrBit) {
    RtlZeroMemory(&Ctx->LastError, sizeof(Ctx->LastError));
    Ctx->LastError.ErrorInformation.UnrecognizedCommandError = (ErrBit & 0x01U) ? 1 : 0;
    Ctx->LastError.ErrorInformation.NonExistentConnectorNumberError = (ErrBit & 0x02U) ? 1 : 0;
    Ctx->LastError.ErrorInformation.InvalidCommandParametersError = (ErrBit & 0x04U) ? 1 : 0;
    Blk->CCI.ErrorIndicator = 1;
    Blk->CCI.CommandCompletedIndicator = 1;
}

static VOID ChgExecuteUcsiCommand(_In_ PCHG_DEVICE_CONTEXT Ctx, _In_ UCSI_CONTROL Ctrl) {
    UCSI_DATA_BLOCK *blk = &Ctx->UcsiBlock;
    RtlZeroMemory(&blk->CCI, sizeof(blk->CCI));
    RtlZeroMemory(&blk->MessageIn, sizeof(blk->MessageIn));
    blk->UcsiVersion.AsUInt16 = 0x0110; // UCSI v1.1
    blk->Control = Ctrl;

    const MT6899_BATT_CHG_TELEMETRY *T = &Ctx->FullTelem;
    BOOLEAN attached = T->OtgActive || T->Attached || T->PowerOnline || ((T->CcStatus & 0x0FU) != 0);

    switch (Ctrl.Command) {
    case UcsiCommandPpmReset:
        Ctx->NotifyMask = 0;
        Ctx->PendingConnChangeMask = 0;
        RtlZeroMemory(&Ctx->LastError, sizeof(Ctx->LastError));
        blk->CCI.ResetCompletedIndicator = 1;
        blk->CCI.CommandCompletedIndicator = 0;
        ChgLogWrite(&Ctx->Log, "UCSI CMD: PPM_RESET");
        break;

    case UcsiCommandCancel:
        blk->CCI.CancelCompletedIndicator = 1;
        blk->CCI.CommandCompletedIndicator = 1;
        ChgLogWrite(&Ctx->Log, "UCSI CMD: CANCEL");
        break;

    case UcsiCommandAckCcCi:
        if (Ctrl.AckCcCi.ConnectorChangeAcknowledge) {
            Ctx->PendingConnChangeMask = 0;
        }
        blk->CCI.AcknowledgeCommandIndicator = 1;
        blk->CCI.CommandCompletedIndicator = 0;
        break;

    case UcsiCommandSetNotificationEnable:
        Ctx->NotifyMask = Ctrl.SetNotificationEnable.NotificationEnable;
        blk->CCI.CommandCompletedIndicator = 1;
        ChgLogWrite(&Ctx->Log, "UCSI CMD: SET_NOTIFICATION_ENABLE mask=0x%04X", Ctx->NotifyMask);
        break;

    case UcsiCommandGetCapability:
        blk->MessageIn.Capability.bmAttributes.BatteryCharging = 1;
        blk->MessageIn.Capability.bmAttributes.UsbPowerDelivery = 1;
        blk->MessageIn.Capability.bmAttributes.UsbTypeCCurrent = 1;
        blk->MessageIn.Capability.bmAttributes.bmPowerSource = 0x41; // UsesVBus | AcSupply
        blk->MessageIn.Capability.bNumConnectors = 1;
        blk->MessageIn.Capability.bmOptionalFeatures.PdoDetailsAvailable = 1;
        blk->MessageIn.Capability.bmOptionalFeatures.ExternalSupplyNotificationSupported = 1;
        blk->MessageIn.Capability.bcdBcVersion = 0x0120;
        blk->MessageIn.Capability.bcdPdVersion = 0x0300;
        blk->MessageIn.Capability.bcdUsbTypeCVersion = 0x0130;
        blk->CCI.DataLength = sizeof(UCSI_GET_CAPABILITY_IN);
        blk->CCI.CommandCompletedIndicator = 1;
        ChgLogWrite(&Ctx->Log, "UCSI CMD: GET_CAPABILITY");
        break;

    case UcsiCommandGetConnectorCapability:
        if (Ctrl.GetConnectorCapability.ConnectorNumber != 1) {
            ChgSetError(Ctx, blk, 0x02U);
            break;
        }
        blk->MessageIn.ConnectorCapability.OperationMode.Drp = 1;
        blk->MessageIn.ConnectorCapability.OperationMode.Usb2 = 1;
        blk->MessageIn.ConnectorCapability.OperationMode.Usb3 = 1;
        blk->MessageIn.ConnectorCapability.Provider = 1;
        blk->MessageIn.ConnectorCapability.Consumer = 1;
        blk->MessageIn.ConnectorCapability.SwapToDfp = 1;
        blk->MessageIn.ConnectorCapability.SwapToUfp = 1;
        blk->MessageIn.ConnectorCapability.SwapToSrc = 1;
        blk->MessageIn.ConnectorCapability.SwapToSnk = 1;
        blk->CCI.DataLength = sizeof(UCSI_GET_CONNECTOR_CAPABILITY_IN);
        blk->CCI.CommandCompletedIndicator = 1;
        ChgLogWrite(&Ctx->Log, "UCSI CMD: GET_CONNECTOR_CAPABILITY conn=1");
        break;

    case UcsiCommandGetConnectorStatus:
        if (Ctrl.GetConnectorStatus.ConnectorNumber != 1) {
            ChgSetError(Ctx, blk, 0x02U);
            break;
        }
        blk->MessageIn.ConnectorStatus.ConnectorStatusChange.AsUInt16 = Ctx->PendingConnChangeMask;
        blk->MessageIn.ConnectorStatus.ConnectStatus = attached ? 1 : 0;
        if (attached) {
            if (T->OtgActive) {
                blk->MessageIn.ConnectorStatus.PowerDirection = UcsiPowerDirectionProvider;
                blk->MessageIn.ConnectorStatus.PowerOperationMode = UcsiPowerOperationModeTypeC1500;
                blk->MessageIn.ConnectorStatus.ConnectorPartnerFlags = UcsiConnectorPartnerFlagUsb;
                blk->MessageIn.ConnectorStatus.ConnectorPartnerType = UcsiConnectorPartnerTypeUfp;
                blk->MessageIn.ConnectorStatus.RequestDataObject = 0;
                blk->MessageIn.ConnectorStatus.BatteryChargingStatus = UcsiBatteryChargingNotCharging;
            } else {
                BOOLEAN isConsumer = (T->PowerOnline || T->VbusMv >= 3500UL);
                blk->MessageIn.ConnectorStatus.PowerDirection = isConsumer
                    ? UcsiPowerDirectionConsumer
                    : UcsiPowerDirectionProvider;
                blk->MessageIn.ConnectorStatus.PowerOperationMode =
                    (T->PdContractActive || T->VbusMv >= 7000UL) ? UcsiPowerOperationModePd :
                    (isConsumer ? UcsiPowerOperationModeTypeC3000 : UcsiPowerOperationModeDefaultUsb);
                blk->MessageIn.ConnectorStatus.ConnectorPartnerFlags = UcsiConnectorPartnerFlagUsb;
                blk->MessageIn.ConnectorStatus.ConnectorPartnerType = isConsumer
                    ? UcsiConnectorPartnerTypeDfp
                    : UcsiConnectorPartnerTypeUfp;
                blk->MessageIn.ConnectorStatus.RequestDataObject = ChgBuildLiveRdo(T);
                blk->MessageIn.ConnectorStatus.BatteryChargingStatus = ChgComputeChargingStatus(T);
            }
        }
        blk->CCI.DataLength = sizeof(UCSI_GET_CONNECTOR_STATUS_IN);
        blk->CCI.CommandCompletedIndicator = 1;
        ChgLogWrite(&Ctx->Log,
            "UCSI CMD: GET_CONNECTOR_STATUS att=%u otg=%u chg=0x%04X mode=%u rdo=0x%08X batSt=%u vbus=%lu",
            attached ? 1 : 0, T->OtgActive ? 1 : 0, Ctx->PendingConnChangeMask,
            blk->MessageIn.ConnectorStatus.PowerOperationMode,
            blk->MessageIn.ConnectorStatus.RequestDataObject,
            blk->MessageIn.ConnectorStatus.BatteryChargingStatus,
            T->VbusMv);
        break;

    case UcsiCommandGetPdos: {
        if (Ctrl.GetPdos.ConnectorNumber != 1) {
            ChgSetError(Ctx, blk, 0x02U);
            break;
        }
        ULONG offset = (ULONG)Ctrl.GetPdos.PdoOffset;
        ULONG reqCnt = (ULONG)Ctrl.GetPdos.NumberOfPdos + 1UL; // 0..3 -> 1..4 PDOs
        if (reqCnt > 4UL) reqCnt = 4UL;
        ULONG copied = 0;

        if (Ctrl.GetPdos.PartnerPdo == 1) {
            if (Ctrl.GetPdos.SourceOrSinkPdos == UcsiGetPdosTypeSource) {
                ULONG total = (T->CapCount <= MT6899_PD_MAX_PDOS) ? (ULONG)T->CapCount : MT6899_PD_MAX_PDOS;
                for (ULONG i = 0; i < reqCnt && (offset + i) < total; i++) {
                    blk->MessageIn.Pdos.Pdos[i] = T->RawPdos[offset + i];
                    copied++;
                }
            }
        } else {
            if (Ctrl.GetPdos.SourceOrSinkPdos == UcsiGetPdosTypeSink) {
                static const ULONG sinkPdos[4] = {
                    0x0401912CUL, // Fixed 5V 3A
                    0x0002D12CUL, // Fixed 9V 3A
                    0x0004B12CUL, // Fixed 15V 3A
                    0x000641C2UL  // Fixed 20V 4.5A
                };
                for (ULONG i = 0; i < reqCnt && (offset + i) < 4UL; i++) {
                    blk->MessageIn.Pdos.Pdos[i] = sinkPdos[offset + i];
                    copied++;
                }
            } else {
                static const ULONG srcPdos[1] = {
                    0x08019064UL  // Fixed 5V 1A OTG
                };
                for (ULONG i = 0; i < reqCnt && (offset + i) < 1UL; i++) {
                    blk->MessageIn.Pdos.Pdos[i] = srcPdos[offset + i];
                    copied++;
                }
            }
        }
        blk->CCI.DataLength = (UCHAR)(copied * 4UL);
        blk->CCI.CommandCompletedIndicator = 1;
        ChgLogWrite(&Ctx->Log,
            "UCSI CMD: GET_PDOS partner=%u src=%u off=%lu req=%lu -> ret=%lu (caps=%u xmAuth=%u)",
            (ULONG)Ctrl.GetPdos.PartnerPdo, (ULONG)Ctrl.GetPdos.SourceOrSinkPdos,
            offset, reqCnt, copied, T->CapCount, T->XiaomiAuthVerified ? 1 : 0);
        break;
    }

    case UcsiCommandGetErrorStatus:
        blk->MessageIn.ErrorStatus = Ctx->LastError;
        blk->CCI.DataLength = sizeof(UCSI_GET_ERROR_STATUS_IN);
        blk->CCI.CommandCompletedIndicator = 1;
        break;

    case UcsiCommandSetUor:
    case UcsiCommandSetPdr:
    case UcsiCommandSetUom:
    case UcsiCommandSetPdm:
    case UcsiCommandConnectorReset:
    case UcsiCommandSetPowerLevel:
        blk->CCI.CommandCompletedIndicator = 1;
        break;

    default:
        blk->CCI.NotSupportedIndicator = 1;
        blk->CCI.CommandCompletedIndicator = 1;
        ChgLogWrite(&Ctx->Log, "UCSI CMD: unsupported=0x%02X", (ULONG)Ctrl.Command);
        break;
    }
}

static VOID ChgNotifyWorkItemEvt(_In_ WDFWORKITEM WorkItem) {
    PCHG_DEVICE_CONTEXT ctx = GetChgContext(WdfWorkItemGetParentObject(WorkItem));
    BOOLEAN send = FALSE;
    UCSI_DATA_BLOCK blk;
    UCMUCSIPPM ppm = NULL;

    WdfWaitLockAcquire(ctx->Lock, NULL);
    if (ctx->NotifyPending && ctx->Ppm) {
        send = TRUE;
        blk = ctx->NotifyBlock;
        ppm = ctx->Ppm;
        ctx->NotifyPending = FALSE;
    }
    WdfWaitLockRelease(ctx->Lock);

    if (send && ppm) {
        UcmUcsiPpmNotification(ppm, &blk);
    }
}

static VOID ChgPollTimerEvt(_In_ WDFTIMER Timer) {
    PCHG_DEVICE_CONTEXT ctx = GetChgContext(WdfTimerGetParentObject(Timer));
    BOOLEAN linkChanged = FALSE;
    ChgPollHardware(ctx, &linkChanged);

    BOOLEAN enqueue = FALSE;
    WdfWaitLockAcquire(ctx->Lock, NULL);
    const MT6899_BATT_CHG_TELEMETRY *T = &ctx->FullTelem;
    BOOLEAN attached = T->OtgActive || T->Attached || T->PowerOnline || ((T->CcStatus & 0x0FU) != 0);
    BOOLEAN vbus = T->PowerOnline || T->Mt6375PwrRdy || T->CpEnabled || (T->VbusMv >= 3500UL);
    UCHAR chgSt = ChgComputeChargingStatus(T);

    USHORT diff = 0;
    if (attached != ctx->LastConnected)        diff |= (1U << 14); // ConnectChange
    if (T->OtgActive != ctx->LastOtgActive)    diff |= (1U << 14) | (1U << 12); // ConnectChange | PowerDirectionChange
    if (vbus != ctx->LastVbus)                 diff |= (1U << 1);  // ExternalSupplyChange
    if (T->PdContractActive != ctx->LastPdActive) diff |= (1U << 2); // PowerOperationModeChange
    if (T->CapCount != ctx->LastCapCount)      diff |= (1U << 5);  // SupportedProviderCapabilitiesChange
    if (T->ActiveObjPos != ctx->LastActiveObjPos || T->ActiveReqMv != ctx->LastReqMv)
                                               diff |= (1U << 6);  // NegotiatedPowerLevelChange
    if (chgSt != ctx->LastChgState)            diff |= (1U << 9);  // BatteryChargingStatusChange

    ctx->LastConnected = attached;
    ctx->LastOtgActive = T->OtgActive;
    ctx->LastVbus = vbus;
    ctx->LastPdActive = T->PdContractActive;
    ctx->LastCapCount = T->CapCount;
    ctx->LastActiveObjPos = T->ActiveObjPos;
    ctx->LastChgState = chgSt;
    ctx->LastReqMv = T->ActiveReqMv;

    if (diff != 0) {
        ctx->PendingConnChangeMask |= diff;
    }

    if ((ctx->PendingConnChangeMask & ctx->NotifyMask) != 0 &&
        !ctx->NotifyPending && ctx->Ppm) {
        RtlZeroMemory(&ctx->NotifyBlock, sizeof(ctx->NotifyBlock));
        ctx->NotifyBlock.UcsiVersion.AsUInt16 = 0x0110;
        ctx->NotifyBlock.CCI.ConnectorChangeIndicator = 1;
        ctx->NotifyPending = TRUE;
        enqueue = TRUE;
    }

    ULONG nowMs = (ULONG)(ChgTickMs() - ctx->Log.StartTimeMs);
    BOOLEAN doLog = linkChanged || (diff != 0) || (nowMs - ctx->LastLoggedPollMs >= 15000UL);
    if (doLog) {
        ctx->LastLoggedPollMs = nowMs;
    }
    MT6899_BATT_CHG_TELEMETRY logSnap = ctx->FullTelem;
    BOOLEAN linkOk = ctx->BattLinkOk;
    WdfWaitLockRelease(ctx->Lock);

    if (enqueue) {
        WdfWorkItemEnqueue(ctx->NotifyWorkItem);
    }
    if (doLog && linkOk) {
        ChgLogWrite(&ctx->Log,
            "[POLL] uc=%u att=%u otg=%u pwr=%u pd=%u pps=%u obj=%u req=%lu/%lu caps=%u xmAuth=%u sc8581=%u cp=%u vbus=%lu ibus=%lu tbat=%ld.%ld soc=%lu%%",
            logSnap.UcState, logSnap.Attached ? 1 : 0, logSnap.OtgActive ? 1 : 0, logSnap.PowerOnline ? 1 : 0,
            logSnap.PdContractActive ? 1 : 0, logSnap.ActiveIsPps ? 1 : 0,
            logSnap.ActiveObjPos, logSnap.ActiveReqMv, logSnap.ActiveReqMa,
            logSnap.CapCount, logSnap.XiaomiAuthVerified ? 1 : 0,
            logSnap.Sc8581Present ? 1 : 0, logSnap.CpEnabled ? 1 : 0,
            logSnap.VbusMv, logSnap.IbusMa,
            logSnap.TempDeciC / 10L, (logSnap.TempDeciC < 0 ? -logSnap.TempDeciC : logSnap.TempDeciC) % 10L,
            logSnap.RsocPct);
    }

    // Re-arm one-shot passive-level poll timer unless tearing down
    WdfWaitLockAcquire(ctx->Lock, NULL);
    BOOLEAN stopping = ctx->Stopping;
    WdfWaitLockRelease(ctx->Lock);
    if (!stopping) {
        WdfTimerStart(Timer, WDF_REL_TIMEOUT_IN_MS(1000));
    }
}

static VOID ChgUcsiCmdIoControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    PCHG_DEVICE_CONTEXT ctx = GetChgContext(WdfIoQueueGetDevice(Queue));
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    size_t bytes = 0;

    if (IoControlCode == IOCTL_UCMUCSI_PPM_SEND_UCSI_DATA_BLOCK) {
        PUCMUCSI_PPM_SEND_UCSI_DATA_BLOCK_IN_PARAMS inP = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(*inP), (PVOID*)&inP, NULL);
        if (NT_SUCCESS(st)) {
            UCSI_CONTROL ctrl = inP->UcmUcsiDataBlock.Control;
            // Refresh live telemetry before executing state-reporting commands
            if (ctrl.Command == UcsiCommandGetConnectorStatus ||
                ctrl.Command == UcsiCommandGetPdos) {
                (VOID)ChgPollHardware(ctx, NULL);
            }

            WdfWaitLockAcquire(ctx->Lock, NULL);
            ChgExecuteUcsiCommand(ctx, ctrl);
            ctx->NotifyBlock = ctx->UcsiBlock;
            ctx->NotifyPending = TRUE;
            WdfWaitLockRelease(ctx->Lock);

            WdfRequestComplete(Request, STATUS_SUCCESS);
            WdfWorkItemEnqueue(ctx->NotifyWorkItem);
            return;
        }
    } else if (IoControlCode == IOCTL_UCMUCSI_PPM_GET_UCSI_DATA_BLOCK) {
        PUCMUCSI_PPM_GET_UCSI_DATA_BLOCK_OUT_PARAMS outP = NULL;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*outP), (PVOID*)&outP, NULL);
        if (NT_SUCCESS(st)) {
            WdfWaitLockAcquire(ctx->Lock, NULL);
            outP->UcmUcsiDataBlock = ctx->UcsiBlock;
            WdfWaitLockRelease(ctx->Lock);
            bytes = sizeof(*outP);
        }
    }

    WdfRequestCompleteWithInformation(Request, st, bytes);
}

static VOID ChgUserIoControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    PCHG_DEVICE_CONTEXT ctx = GetChgContext(WdfIoQueueGetDevice(Queue));
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    size_t bytes = 0;

    if (IoControlCode == IOCTL_MT6899_CHG_GET_STATUS) {
        PMT6899_CHG_STATUS outS = NULL;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*outS), (PVOID*)&outS, NULL);
        if (NT_SUCCESS(st)) {
            (VOID)ChgPollHardware(ctx, NULL);
            WdfWaitLockAcquire(ctx->Lock, NULL);
            *outS = ctx->Telemetry;
            WdfWaitLockRelease(ctx->Lock);
            bytes = sizeof(*outS);
        }
    } else if (IoControlCode == IOCTL_MT6899_CHG_GET_FULL_TELEMETRY) {
        PMT6899_BATT_CHG_TELEMETRY outF = NULL;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*outF), (PVOID*)&outF, NULL);
        if (NT_SUCCESS(st)) {
            BOOLEAN ok = ChgPollHardware(ctx, NULL);
            WdfWaitLockAcquire(ctx->Lock, NULL);
            *outF = ctx->FullTelem;
            WdfWaitLockRelease(ctx->Lock);
            st = ok ? STATUS_SUCCESS : STATUS_DEVICE_NOT_READY;
            bytes = ok ? sizeof(*outF) : 0;
        }
    } else if (IoControlCode == IOCTL_MT6899_CHG_SET_LIMITS) {
        PMT6899_CHG_LIMITS inL = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(*inL), (PVOID*)&inL, NULL);
        if (NT_SUCCESS(st)) {
            st = (inL->ChargeVoltageMv <= 4450 && inL->InputCurrentMa <= 3000)
                ? STATUS_SUCCESS
                : STATUS_INVALID_PARAMETER;
        }
    }

    WdfRequestCompleteWithInformation(Request, st, bytes);
}

static NTSTATUS ChgPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesRaw);
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PCHG_DEVICE_CONTEXT ctx = GetChgContext(Device);

    if (!ctx->Log.Initialized) {
        ChgLogInit(&ctx->Log);
    }
    WdfWaitLockAcquire(ctx->Lock, NULL);
    ctx->Stopping = FALSE;
    WdfWaitLockRelease(ctx->Lock);
    ChgLogWrite(&ctx->Log, "PrepareHardware start (zero raw I2C; telemetry via %ws)", MT6899_BATT_CHG_SYMLINK);

    (VOID)ChgPollHardware(ctx, NULL);
    WdfWaitLockAcquire(ctx->Lock, NULL);
    const MT6899_BATT_CHG_TELEMETRY *T = &ctx->FullTelem;
    ctx->LastBattLinkOk = ctx->BattLinkOk;
    ctx->LastConnected = T->OtgActive || T->Attached || T->PowerOnline || ((T->CcStatus & 0x0FU) != 0);
    ctx->LastOtgActive = T->OtgActive;
    ctx->LastVbus = T->PowerOnline || T->Mt6375PwrRdy || T->CpEnabled || (T->VbusMv >= 3500UL);
    ctx->LastPdActive = T->PdContractActive;
    ctx->LastCapCount = T->CapCount;
    ctx->LastActiveObjPos = T->ActiveObjPos;
    ctx->LastChgState = ChgComputeChargingStatus(T);
    ctx->LastReqMv = T->ActiveReqMv;
    WdfWaitLockRelease(ctx->Lock);

    UCMUCSI_CONNECTOR_COLLECTION coll = NULL;
    WDF_OBJECT_ATTRIBUTES collAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&collAttr);
    collAttr.ParentObject = Device;
    NTSTATUS st = UcmUcsiConnectorCollectionCreate(Device, &collAttr, &coll);
    ChgLogWrite(&ctx->Log, "UcmUcsiConnectorCollectionCreate st=0x%08X", st);
    if (!NT_SUCCESS(st)) return st;

    UCMUCSI_CONNECTOR_INFO connInfo;
    UCMUCSI_CONNECTOR_INFO_INIT(&connInfo);
    connInfo.ConnectorId = 0;
    st = UcmUcsiConnectorCollectionAddConnector(coll, &connInfo);
    ChgLogWrite(&ctx->Log, "UcmUcsiConnectorCollectionAddConnector st=0x%08X", st);
    if (!NT_SUCCESS(st)) return st;

    UCMUCSI_PPM_CONFIG ppmCfg;
    UCMUCSI_PPM_CONFIG_INIT(&ppmCfg, coll);
    ppmCfg.UsbDeviceControllerEnabled = FALSE;

    WDF_OBJECT_ATTRIBUTES ppmAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&ppmAttr);
    ppmAttr.ParentObject = Device;
    st = UcmUcsiPpmCreate(Device, &ppmCfg, &ppmAttr, &ctx->Ppm);
    ChgLogWrite(&ctx->Log, "UcmUcsiPpmCreate st=0x%08X ppm=%p", st, ctx->Ppm);
    if (!NT_SUCCESS(st)) return st;

    UcmUcsiPpmSetUcsiCommandRequestQueue(ctx->Ppm, ctx->CmdQueue);
    st = UcmUcsiPpmStart(ctx->Ppm);
    ChgLogWrite(&ctx->Log, "UcmUcsiPpmStart st=0x%08X", st);
    if (!NT_SUCCESS(st)) return st;

    WdfTimerStart(ctx->PollTimer, WDF_REL_TIMEOUT_IN_MS(1000));
    ChgLogWrite(&ctx->Log, "PrepareHardware complete");
    return STATUS_SUCCESS;
}

static NTSTATUS ChgReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated) {
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PCHG_DEVICE_CONTEXT ctx = GetChgContext(Device);
    ChgLogWrite(&ctx->Log, "ReleaseHardware start");

    WdfWaitLockAcquire(ctx->Lock, NULL);
    ctx->Stopping = TRUE;
    WdfWaitLockRelease(ctx->Lock);

    WdfTimerStop(ctx->PollTimer, TRUE);
    WdfWorkItemFlush(ctx->NotifyWorkItem);

    WdfWaitLockAcquire(ctx->Lock, NULL);
    UCMUCSIPPM ppm = ctx->Ppm;
    ctx->Ppm = NULL;
    ctx->NotifyPending = FALSE;
    WdfWaitLockRelease(ctx->Lock);

    if (ppm) {
        UcmUcsiPpmStop(ppm);
        WdfObjectDelete(ppm);
    }

    ChgLogWrite(&ctx->Log, "ReleaseHardware complete");
    return STATUS_SUCCESS;
}

static NTSTATUS ChgDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit) {
    UNREFERENCED_PARAMETER(Driver);

    // Match UcmUcsiAcpiClient.sys: register PnP/Power callbacks FIRST, then UcmUcsiDeviceInitInitialize
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = ChgPrepareHardware;
    pnp.EvtDeviceReleaseHardware = ChgReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    NTSTATUS st = UcmUcsiDeviceInitInitialize(DeviceInit);
    if (!NT_SUCCESS(st)) return st;

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, CHG_DEVICE_CONTEXT);

    WDFDEVICE device;
    st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st)) return st;

    PCHG_DEVICE_CONTEXT ctx = GetChgContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;

    WDF_OBJECT_ATTRIBUTES logLockAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&logLockAttr);
    logLockAttr.ParentObject = device;
    st = WdfWaitLockCreate(&logLockAttr, &ctx->Log.Lock);
    if (!NT_SUCCESS(st)) return st;

    ChgLogInit(&ctx->Log);
    ChgLogWrite(&ctx->Log, "ChgDeviceAdd: WdfDeviceCreate ok dev=%p", device);

    // Microsoft UCM-UCSI requires UcmUcsiDeviceInitialize in EvtDriverDeviceAdd!
    UCMUCSI_DEVICE_CONFIG devCfg;
    UCMUCSI_DEVICE_CONFIG_INIT(&devCfg);
    st = UcmUcsiDeviceInitialize(device, &devCfg);
    ChgLogWrite(&ctx->Log, "ChgDeviceAdd: UcmUcsiDeviceInitialize st=0x%08X", st);
    if (!NT_SUCCESS(st)) return st;

    WDF_OBJECT_ATTRIBUTES lockAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&lockAttr);
    lockAttr.ParentObject = device;
    st = WdfWaitLockCreate(&lockAttr, &ctx->Lock);
    ChgLogWrite(&ctx->Log, "ChgDeviceAdd: WdfWaitLockCreate st=0x%08X", st);
    if (!NT_SUCCESS(st)) return st;

    WDF_WORKITEM_CONFIG wiCfg;
    WDF_WORKITEM_CONFIG_INIT(&wiCfg, ChgNotifyWorkItemEvt);
    wiCfg.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES wiAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&wiAttr);
    wiAttr.ParentObject = device;
    st = WdfWorkItemCreate(&wiCfg, &wiAttr, &ctx->NotifyWorkItem);
    ChgLogWrite(&ctx->Log, "ChgDeviceAdd: WdfWorkItemCreate st=0x%08X", st);
    if (!NT_SUCCESS(st)) return st;

    // KMDF requires Period == 0 (one-shot) for WdfExecutionLevelPassive timers!
    WDF_TIMER_CONFIG tcfg;
    WDF_TIMER_CONFIG_INIT(&tcfg, ChgPollTimerEvt);
    tcfg.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES tAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&tAttr);
    tAttr.ParentObject = device;
    tAttr.ExecutionLevel = WdfExecutionLevelPassive;
    st = WdfTimerCreate(&tcfg, &tAttr, &ctx->PollTimer);
    ChgLogWrite(&ctx->Log, "ChgDeviceAdd: WdfTimerCreate (one-shot passive) st=0x%08X", st);
    if (!NT_SUCCESS(st)) return st;

    // Default queue handles \\.\MT6899Charger diagnostic user IOCTLs
    WDF_IO_QUEUE_CONFIG userQCfg;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&userQCfg, WdfIoQueueDispatchParallel);
    userQCfg.EvtIoDeviceControl = ChgUserIoControl;
    WDF_OBJECT_ATTRIBUTES userQAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&userQAttr);
    userQAttr.ExecutionLevel = WdfExecutionLevelPassive;
    st = WdfIoQueueCreate(device, &userQCfg, &userQAttr, &ctx->UserQueue);
    ChgLogWrite(&ctx->Log, "ChgDeviceAdd: UserQueue st=0x%08X", st);
    if (!NT_SUCCESS(st)) {
        ctx->UserQueue = NULL;
    }

    // Dedicated non-default power-managed sequential queue for UCM-UCSI PPM command requests
    WDF_IO_QUEUE_CONFIG ppmQCfg;
    WDF_IO_QUEUE_CONFIG_INIT(&ppmQCfg, WdfIoQueueDispatchSequential);
    ppmQCfg.PowerManaged = WdfTrue;
    ppmQCfg.EvtIoDeviceControl = ChgUcsiCmdIoControl;
    WDF_OBJECT_ATTRIBUTES ppmQAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&ppmQAttr);
    ppmQAttr.ExecutionLevel = WdfExecutionLevelPassive;
    st = WdfIoQueueCreate(device, &ppmQCfg, &ppmQAttr, &ctx->CmdQueue);
    ChgLogWrite(&ctx->Log, "ChgDeviceAdd: CmdQueue (PowerManaged) st=0x%08X", st);
    if (!NT_SUCCESS(st)) return st;

    DECLARE_CONST_UNICODE_STRING(dosName, L"\\DosDevices\\MT6899Charger");
    st = WdfDeviceCreateSymbolicLink(device, &dosName);
    ChgLogWrite(&ctx->Log, "ChgDeviceAdd: SymbolicLink st=0x%08X", st);
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath) {
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, ChgDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
