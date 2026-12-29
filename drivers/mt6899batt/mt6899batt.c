#include <ntddk.h>
#include <wdf.h>
#include <initguid.h>
#include <wdmguid.h>
#include <wmilib.h>
#include <wmistr.h>
#include <batclass.h>

#include "mt6899_hw.h"
#include "mt6899_chg_iface.h"
#include "mt6899_batt_log.h"
#include "mt6899_i2c_lock.h"
#include "mt6899_bq28z610.h"
#include "mt6899_mt6375.h"
#include "mt6899_sc8581.h"
#include "mt6899_ultracharge.h"

#define MT6899_BATT_POOL_TAG    'taBM'

typedef struct _BATT_DEVICE_CONTEXT {
    WDFDEVICE       WdfDevice;
    PVOID           ClassHandle;
    WDFWAITLOCK     CacheLock;
    WMILIB_CONTEXT  WmiLibContext;
    UNICODE_STRING  RegistryPath;
    BOOLEAN         WmiRegistered;

    PUCHAR          I2c10Base;      // ACPI Mem[0] = 0x11280000 (BQ28Z610 @ 0x55, SC8581 @ 0x6F)
    ULONG           I2c10Len;
    PUCHAR          I2c5Base;       // ACPI Mem[1] = 0x11F01000 (MT6375 @ 0x34, TCPC @ 0x4E)
    ULONG           I2c5Len;

    PUCHAR          GpioBase;       // 0x10005000 (GPIO 77 = mt6375_control_gpio)
    PUCHAR          I2c10WrapBase;  // 0x11284000 (imp_iic_wrap_c)
    PUCHAR          I2c5WrapBase;   // 0x11F02000 (imp_iic_wrap_n)
    PUCHAR          U2PhyBase;      // 0x11C90000 (USB 2.0 PHY)
    PUCHAR          IppcPageBase;   // 0x11203000 (SSUSB IPPC at +0xE00)
    PUCHAR          XhciBase;       // 0x11200000 (read-only xHCI diagnostic snapshot)

    BATT_LOGGER     Log;
    ULTRACHARGE_CTX Uc;

    ULONG           BatteryTag;
    BATT_TELEMETRY  Cache;
    BATTERY_NOTIFY  NotifyConfig;
    BOOLEAN         NotifyEnabled;

    KEVENT          StopEvent;
    PKTHREAD        PollThread;
} BATT_DEVICE_CONTEXT, *PBATT_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(BATT_DEVICE_CONTEXT, GetBattContext);

static __inline ULONG MahToMwh(_In_ ULONG Mah) {
    return (ULONG)(((ULONGLONG)Mah * RODIN_DESIGN_VOLTAGE_MV) / 1000ULL);
}

static __inline VOID UpdatePowerOnline(_Inout_ PBATT_TELEMETRY t) {
    t->PowerOnline = !t->OtgActive && (t->PdAttached || t->Mt6375PwrRdy || t->CpEnabled || (t->CurrentMa > 25L));
}

static __inline ULONG BattReadGpioMode(_In_opt_ volatile UCHAR *GpioBase, _In_ ULONG Pin) {
    if (!GpioBase || Pin >= 240UL) return 0xFUL;
    ULONG regOff = 0x0300UL + (Pin / 8UL) * 0x10UL;
    ULONG shift = (Pin % 8UL) * 4UL;
    return (MtkRegRead32(GpioBase, regOff) >> shift) & 0xFUL;
}

static VOID FillBatteryStatus(_In_ PBATT_DEVICE_CONTEXT Ctx, _Out_ PBATTERY_STATUS OutSt) {
    BATT_TELEMETRY t;
    WdfWaitLockAcquire(Ctx->CacheLock, NULL);
    t = Ctx->Cache;
    WdfWaitLockRelease(Ctx->CacheLock);

    RtlZeroMemory(OutSt, sizeof(*OutSt));
    if (!t.ValidHardware) {
        OutSt->PowerState = 0UL;
        OutSt->Capacity = BATTERY_UNKNOWN_CAPACITY;
        OutSt->Voltage = BATTERY_UNKNOWN_VOLTAGE;
        OutSt->Rate = BATTERY_UNKNOWN_RATE;
        return;
    }

    // Align displayed remaining capacity with FCC / RSOC so Windows % matches BQ28Z610 cleanly
    ULONG fccMah = (t.FullChargedMah >= 500UL) ? t.FullChargedMah
                 : ((t.DesignMah >= 500UL) ? t.DesignMah : RODIN_DESIGN_MAH_DEF);
    ULONG effRmMah = t.RemainingMah;
    if ((effRmMah == 0UL && t.RsocPct > 0UL) || effRmMah > fccMah) {
        effRmMah = (fccMah * t.RsocPct + 50UL) / 100UL;
    }

    OutSt->Voltage = t.VoltageMv;
    OutSt->Capacity = MahToMwh(effRmMah);

    ULONG pwrState = 0;
    if (t.CurrentMa > 25L) {
        pwrState = BATTERY_POWER_ON_LINE | BATTERY_CHARGING;
        OutSt->Rate = (LONG)(((LONGLONG)t.CurrentMa * (LONGLONG)t.VoltageMv) / 1000LL);
    } else if (t.CurrentMa < -25L) {
        pwrState = BATTERY_DISCHARGING;
        LONG absMa = -t.CurrentMa;
        OutSt->Rate = -(LONG)(((LONGLONG)absMa * (LONGLONG)t.VoltageMv) / 1000LL);
        if (t.PowerOnline) {
            pwrState |= BATTERY_POWER_ON_LINE;
        }
    } else {
        pwrState = t.PowerOnline ? BATTERY_POWER_ON_LINE : 0UL;
        OutSt->Rate = 0L;
    }

    if (t.RsocPct <= 4UL && (pwrState & BATTERY_DISCHARGING)) {
        pwrState |= BATTERY_CRITICAL;
    }
    OutSt->PowerState = pwrState;
}

static NTSTATUS BattQueryTag(
    _In_ PVOID Context,
    _Out_ PULONG BatteryTag
) {
    PBATT_DEVICE_CONTEXT ctx = (PBATT_DEVICE_CONTEXT)Context;
    WdfWaitLockAcquire(ctx->CacheLock, NULL);
    BOOLEAN valid = ctx->Cache.ValidHardware;
    ULONG tag = ctx->BatteryTag;
    WdfWaitLockRelease(ctx->CacheLock);

    if (!valid || tag == BATTERY_TAG_INVALID) {
        *BatteryTag = BATTERY_TAG_INVALID;
        return STATUS_NO_SUCH_DEVICE;
    }
    *BatteryTag = tag;
    return STATUS_SUCCESS;
}

static NTSTATUS BattQueryInformation(
    _In_ PVOID Context,
    _In_ ULONG BatteryTag,
    _In_ BATTERY_QUERY_INFORMATION_LEVEL Level,
    _In_ LONG AtRate,
    _Out_writes_bytes_to_(BufferLength, *ReturnedLength) PVOID Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG ReturnedLength
) {
    PBATT_DEVICE_CONTEXT ctx = (PBATT_DEVICE_CONTEXT)Context;
    *ReturnedLength = 0;
    if (BatteryTag == BATTERY_TAG_INVALID || BatteryTag != ctx->BatteryTag) {
        return STATUS_NO_SUCH_DEVICE;
    }

    // Read cached hardware telemetry without blocking Power Manager IRPs on slow I2C/PD
    WdfWaitLockAcquire(ctx->CacheLock, NULL);
    BATT_TELEMETRY t = ctx->Cache;
    WdfWaitLockRelease(ctx->CacheLock);

    switch (Level) {
    case BatteryInformation: {
        if (BufferLength < sizeof(BATTERY_INFORMATION)) return STATUS_BUFFER_TOO_SMALL;
        if (!t.ValidHardware) return STATUS_NO_SUCH_DEVICE;
        PBATTERY_INFORMATION info = (PBATTERY_INFORMATION)Buffer;
        RtlZeroMemory(info, sizeof(*info));
        info->Capabilities = BATTERY_SYSTEM_BATTERY;
        info->Technology = 1;
        info->Chemistry[0] = 'L'; info->Chemistry[1] = 'I';
        info->Chemistry[2] = 'O'; info->Chemistry[3] = 'N';
        ULONG designMah = (t.DesignMah >= 500UL) ? t.DesignMah : RODIN_DESIGN_MAH_DEF;
        ULONG fccMah = (t.FullChargedMah >= 500UL) ? t.FullChargedMah : designMah;
        info->DesignedCapacity = MahToMwh(designMah);
        info->FullChargedCapacity = MahToMwh(fccMah);
        info->DefaultAlert1 = info->DesignedCapacity / 20UL; // 5%
        info->DefaultAlert2 = info->DesignedCapacity / 10UL; // 10%
        info->CycleCount = t.CycleCount;
        *ReturnedLength = sizeof(BATTERY_INFORMATION);
        return STATUS_SUCCESS;
    }
    case BatteryTemperature: {
        if (BufferLength < sizeof(ULONG)) return STATUS_BUFFER_TOO_SMALL;
        if (!t.ValidHardware || t.TemperatureDeciK == 0) return STATUS_NO_SUCH_DEVICE;
        *(PULONG)Buffer = t.TemperatureDeciK;
        *ReturnedLength = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    case BatteryEstimatedTime: {
        if (BufferLength < sizeof(ULONG)) return STATUS_BUFFER_TOO_SMALL;
        ULONG estSec = BATTERY_UNKNOWN_TIME;
        LONG rateMa = (AtRate != 0) ? AtRate : t.AvgCurrentMa;
        if (t.ValidHardware && rateMa < -50L) {
            estSec = (ULONG)(((ULONGLONG)t.RemainingMah * 3600ULL) / (ULONGLONG)(-rateMa));
        }
        *(PULONG)Buffer = estSec;
        *ReturnedLength = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    case BatteryDeviceName: {
        static const WCHAR name[] = L"BQ28Z610-90W";
        ULONG len = sizeof(name);
        if (BufferLength < len) return STATUS_BUFFER_TOO_SMALL;
        RtlCopyMemory(Buffer, name, len);
        *ReturnedLength = len;
        return STATUS_SUCCESS;
    }
    case BatteryManufactureName: {
        static const WCHAR mfg[] = L"Xiaomi_SiC";
        ULONG len = sizeof(mfg);
        if (BufferLength < len) return STATUS_BUFFER_TOO_SMALL;
        RtlCopyMemory(Buffer, mfg, len);
        *ReturnedLength = len;
        return STATUS_SUCCESS;
    }
    case BatteryManufactureDate: {
        if (BufferLength < sizeof(BATTERY_MANUFACTURE_DATE)) return STATUS_BUFFER_TOO_SMALL;
        PBATTERY_MANUFACTURE_DATE dt = (PBATTERY_MANUFACTURE_DATE)Buffer;
        dt->Day = 1;
        dt->Month = 1;
        dt->Year = 2025;
        *ReturnedLength = sizeof(BATTERY_MANUFACTURE_DATE);
        return STATUS_SUCCESS;
    }
    case BatteryUniqueID: {
        static const WCHAR uid[] = L"RODIN_BQ28Z610_SC8581";
        ULONG len = sizeof(uid);
        if (BufferLength < len) return STATUS_BUFFER_TOO_SMALL;
        RtlCopyMemory(Buffer, uid, len);
        *ReturnedLength = len;
        return STATUS_SUCCESS;
    }
    case BatterySerialNumber: {
        static const WCHAR ser[] = L"RODIN_6000MAH";
        ULONG len = sizeof(ser);
        if (BufferLength < len) return STATUS_BUFFER_TOO_SMALL;
        RtlCopyMemory(Buffer, ser, len);
        *ReturnedLength = len;
        return STATUS_SUCCESS;
    }
    case BatteryGranularityInformation: {
        if (BufferLength < sizeof(BATTERY_REPORTING_SCALE)) return STATUS_BUFFER_TOO_SMALL;
        PBATTERY_REPORTING_SCALE scale = (PBATTERY_REPORTING_SCALE)Buffer;
        ULONG designMah = (t.DesignMah >= 500UL) ? t.DesignMah : RODIN_DESIGN_MAH_DEF;
        scale[0].Granularity = 10;
        scale[0].Capacity = MahToMwh(designMah);
        *ReturnedLength = sizeof(BATTERY_REPORTING_SCALE);
        return STATUS_SUCCESS;
    }
    default:
        return STATUS_INVALID_DEVICE_REQUEST;
    }
}

static NTSTATUS BattQueryStatus(
    _In_ PVOID Context,
    _In_ ULONG BatteryTag,
    _Out_ PBATTERY_STATUS BatteryStatus
) {
    PBATT_DEVICE_CONTEXT ctx = (PBATT_DEVICE_CONTEXT)Context;
    if (BatteryTag == BATTERY_TAG_INVALID || BatteryTag != ctx->BatteryTag) {
        return STATUS_NO_SUCH_DEVICE;
    }
    FillBatteryStatus(ctx, BatteryStatus);
    return STATUS_SUCCESS;
}

static NTSTATUS BattSetInformation(
    _In_ PVOID Context,
    _In_ ULONG BatteryTag,
    _In_ BATTERY_SET_INFORMATION_LEVEL Level,
    _In_opt_ PVOID Buffer
) {
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(BatteryTag);
    UNREFERENCED_PARAMETER(Level);
    UNREFERENCED_PARAMETER(Buffer);
    return STATUS_SUCCESS;
}

static NTSTATUS BattSetStatusNotify(
    _In_ PVOID Context,
    _In_ ULONG BatteryTag,
    _In_ PBATTERY_NOTIFY BatteryNotify
) {
    PBATT_DEVICE_CONTEXT ctx = (PBATT_DEVICE_CONTEXT)Context;
    if (BatteryTag == BATTERY_TAG_INVALID || BatteryTag != ctx->BatteryTag) {
        return STATUS_NO_SUCH_DEVICE;
    }
    WdfWaitLockAcquire(ctx->CacheLock, NULL);
    ctx->NotifyConfig = *BatteryNotify;
    ctx->NotifyEnabled = TRUE;
    WdfWaitLockRelease(ctx->CacheLock);
    return STATUS_SUCCESS;
}

static NTSTATUS BattDisableStatusNotify(_In_ PVOID Context) {
    PBATT_DEVICE_CONTEXT ctx = (PBATT_DEVICE_CONTEXT)Context;
    WdfWaitLockAcquire(ctx->CacheLock, NULL);
    ctx->NotifyEnabled = FALSE;
    WdfWaitLockRelease(ctx->CacheLock);
    return STATUS_SUCCESS;
}

static VOID BattPollWorker(_In_ PVOID StartContext) {
    PBATT_DEVICE_CONTEXT ctx = (PBATT_DEVICE_CONTEXT)StartContext;
    BATT_TELEMETRY local;
    ULONG prevRsoc = 0xFFFFFFFFUL;
    ULONG prevCap = 0xFFFFFFFFUL;
    ULONG prevPwr = 0xFFFFFFFFUL;
    LONG prevRate = 0x7FFFFFFFL;
    ULONGLONG lastNotifyMs = 0;
    ULONGLONG lastPollLogMs = 0;
    BOOLEAN firstPoll = TRUE;

    WdfWaitLockAcquire(ctx->CacheLock, NULL);
    local = ctx->Cache;
    BOOLEAN wasValid = local.ValidHardware;
    WdfWaitLockRelease(ctx->CacheLock);

    ULONG tick = 0;
    while (TRUE) {
        // 250 ms fast tick for responsive Type-C DRP / OTG hotplug detection
        LARGE_INTEGER interval;
        interval.QuadPart = -2500000LL;

        NTSTATUS waitSt = KeWaitForSingleObject(&ctx->StopEvent, Executive, KernelMode, FALSE, &interval);
        if (waitSt == STATUS_SUCCESS) {
            break;
        }

        // 1. Read real BQ28Z610 fuel gauge telemetry (every 500ms while charging, every 2000ms in IDLE/OTG_HOST)
        BOOLEAN chargingActive = (ctx->Uc.State != UC_IDLE && ctx->Uc.State != UC_OTG_HOST);
        ULONG fgDiv = chargingActive ? 2UL : 8UL;
        if (tick == 0UL || (tick % fgDiv) == 0UL) {
            Bq28z610ReadTelemetry(ctx->I2c10Base, &local);
        }
        tick++;

        // 2. Step UltraCharge + Type-C DRP / OTG state machine (MT6375 + TCPC + SC8581 + GPIO 77)
        UcStep(&ctx->Uc, &local);
        UpdatePowerOnline(&local);

        // 3. Publish updated snapshot atomically under CacheLock (bump BatteryTag when hardware comes online)
        BOOLEAN becameValid = FALSE;
        WdfWaitLockAcquire(ctx->CacheLock, NULL);
        if (!wasValid && local.ValidHardware) {
            ctx->BatteryTag++;
            if (ctx->BatteryTag == BATTERY_TAG_INVALID) {
                ctx->BatteryTag = 1;
            }
            wasValid = TRUE;
            becameValid = TRUE;
        }
        ctx->Cache = local;
        WdfWaitLockRelease(ctx->CacheLock);

        // 4. Periodic 10s heartbeat log (plus immediate log on first poll)
        ULONGLONG now = BattTickMs();
        if (firstPoll || (now - lastPollLogMs) >= 10000ULL) {
            firstPoll = FALSE;
            lastPollLogMs = now;
            LONG absDc = (local.TempDeciC < 0) ? -local.TempDeciC : local.TempDeciC;
            BattLogWrite(&ctx->Log,
                "[POLL] valid=%u rsoc=%lu%% vbat=%lu ibat=%+ld tbat=%ld.%ld rm=%lu fcc=%lu vbus=%lu ibus=%lu state=%s att=%u pwr=%u otg=%u cc=0x%02X role=0x%02X",
                local.ValidHardware ? 1 : 0, local.RsocPct, local.VoltageMv, local.CurrentMa,
                local.TempDeciC / 10L, absDc % 10L, local.RemainingMah, local.FullChargedMah,
                local.VbusMv, local.IbusMa, UcStateName(ctx->Uc.State),
                local.PdAttached ? 1 : 0, local.Mt6375PwrRdy ? 1 : 0,
                local.OtgActive ? 1 : 0, local.CcStatus, local.RoleCtrl);
        }

        // 5. Notify battc.sys when hardware comes online or SoC / Capacity / PowerState / Rate changes (or every 2s while online)
        if (ctx->ClassHandle && becameValid) {
            prevRsoc = 0xFFFFFFFFUL;
            prevCap = 0xFFFFFFFFUL;
            prevPwr = 0xFFFFFFFFUL;
            prevRate = 0x7FFFFFFFL;
            BatteryClassStatusNotify(ctx->ClassHandle);
        }
        if (ctx->ClassHandle && local.ValidHardware) {
            BATTERY_STATUS st;
            FillBatteryStatus(ctx, &st);
            LONG rateDiff = (prevRate == 0x7FFFFFFFL) ? 0x7FFFFFFFL
                          : ((st.Rate >= prevRate) ? (st.Rate - prevRate) : (prevRate - st.Rate));
            BOOLEAN onlineRefresh = (local.PowerOnline || (st.PowerState & BATTERY_CHARGING) != 0) && ((now - lastNotifyMs) >= 2000ULL);
            if (local.RsocPct != prevRsoc || st.Capacity != prevCap || st.PowerState != prevPwr || rateDiff >= 500L || onlineRefresh) {
                prevRsoc = local.RsocPct;
                prevCap = st.Capacity;
                prevPwr = st.PowerState;
                prevRate = st.Rate;
                lastNotifyMs = now;
                BatteryClassStatusNotify(ctx->ClassHandle);
            }
        }
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID BattStopWorker(_In_ PBATT_DEVICE_CONTEXT Ctx) {
    KeSetEvent(&Ctx->StopEvent, IO_NO_INCREMENT, FALSE);
    if (Ctx->PollThread) {
        KeWaitForSingleObject(Ctx->PollThread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(Ctx->PollThread);
        Ctx->PollThread = NULL;
    }
}

static NTSTATUS BattQueryWmiRegInfo(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PULONG RegFlags,
    _Inout_ PUNICODE_STRING InstanceName,
    _Outptr_result_maybenull_ PUNICODE_STRING *RegistryPath,
    _Inout_ PUNICODE_STRING MofResourceName,
    _Outptr_result_maybenull_ PDEVICE_OBJECT *Pdo
) {
    UNREFERENCED_PARAMETER(InstanceName);
    UNREFERENCED_PARAMETER(MofResourceName);

    WDFDEVICE device = WdfWdmDeviceGetWdfDeviceHandle(DeviceObject);
    PBATT_DEVICE_CONTEXT ctx = GetBattContext(device);

    *RegFlags = WMIREG_FLAG_INSTANCE_PDO;
    *RegistryPath = &ctx->RegistryPath;
    *Pdo = WdfDeviceWdmGetPhysicalDevice(device);
    return STATUS_SUCCESS;
}

static NTSTATUS BattQueryWmiDataBlock(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _In_ ULONG GuidIndex,
    _In_ ULONG InstanceIndex,
    _In_ ULONG InstanceCount,
    _Out_writes_opt_(InstanceCount) PULONG InstanceLengthArray,
    _In_ ULONG BufferAvail,
    _Out_writes_bytes_opt_(BufferAvail) PUCHAR Buffer
) {
    UNREFERENCED_PARAMETER(InstanceIndex);
    UNREFERENCED_PARAMETER(InstanceCount);

    WDFDEVICE device = WdfWdmDeviceGetWdfDeviceHandle(DeviceObject);
    PBATT_DEVICE_CONTEXT ctx = GetBattContext(device);

    NTSTATUS status = STATUS_WMI_GUID_NOT_FOUND;
    if (ctx->ClassHandle) {
        status = BatteryClassQueryWmiDataBlock(
            ctx->ClassHandle,
            DeviceObject,
            Irp,
            GuidIndex,
            InstanceLengthArray,
            BufferAvail,
            Buffer
        );
    }
    if (status == STATUS_WMI_GUID_NOT_FOUND) {
        status = WmiCompleteRequest(DeviceObject, Irp, status, 0, IO_NO_INCREMENT);
    }
    return status;
}

static NTSTATUS BattWdmIrpPreprocess(
    _In_ WDFDEVICE Device,
    _Inout_ PIRP Irp
) {
    PBATT_DEVICE_CONTEXT ctx = GetBattContext(Device);
    PIO_STACK_LOCATION irpSp = IoGetCurrentIrpStackLocation(Irp);

    if (irpSp->MajorFunction == IRP_MJ_DEVICE_CONTROL &&
        irpSp->Parameters.DeviceIoControl.IoControlCode == IOCTL_MT6899_BATT_GET_CHG_TELEMETRY) {
        ULONG outLen = irpSp->Parameters.DeviceIoControl.OutputBufferLength;
        PMT6899_BATT_CHG_TELEMETRY out = (PMT6899_BATT_CHG_TELEMETRY)Irp->AssociatedIrp.SystemBuffer;
        if (outLen < sizeof(MT6899_BATT_CHG_TELEMETRY) || !out) {
            Irp->IoStatus.Status = STATUS_BUFFER_TOO_SMALL;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_BUFFER_TOO_SMALL;
        }

        BATT_TELEMETRY t;
        WdfWaitLockAcquire(ctx->CacheLock, NULL);
        t = ctx->Cache;
        WdfWaitLockRelease(ctx->CacheLock);

        RtlZeroMemory(out, sizeof(*out));
        out->Version = MT6899_BATT_CHG_TELEM_VERSION;
        out->Size = sizeof(MT6899_BATT_CHG_TELEMETRY);
        out->ValidHardware = t.ValidHardware;
        out->Attached = t.PdAttached;
        out->PowerOnline = t.PowerOnline;
        out->Mt6375PwrRdy = t.Mt6375PwrRdy;
        out->PolarityCc2 = t.PolarityCc2;
        out->PdContractActive = t.PdContractActive;
        out->ActiveIsPps = t.ActiveIsPps;
        out->XiaomiAuthVerified = t.XiaomiAuthVerified;
        out->Sc8581Present = t.Sc8581Present;
        out->CpEnabled = t.CpEnabled;
        out->UcState = t.UcState;
        out->CpMode = t.CpMode;
        out->ActiveObjPos = t.ActiveObjPos;
        out->CapCount = (t.CapCount <= MT6899_PD_MAX_PDOS) ? t.CapCount : MT6899_PD_MAX_PDOS;
        out->CcStatus = t.CcStatus;
        out->RoleCtrl = t.RoleCtrl;
        out->PowerStatus9F = t.PowerStatus9F;
        out->ChgStat0 = t.ChgStat0;
        out->IcStat = t.IcStat;
        out->OtgActive = t.OtgActive;
        out->AdapterId = t.AdapterId;
        out->ActiveReqMv = t.ActiveReqMv;
        out->ActiveReqMa = t.ActiveReqMa;
        out->VbusMv = t.VbusMv;
        out->IbusMa = t.IbusMa;
        out->VoltageMv = t.VoltageMv;
        out->CurrentMa = t.CurrentMa;
        out->TempDeciC = t.TempDeciC;
        out->CpTdieC = t.CpTdieC;
        out->RsocPct = t.RsocPct;
        out->RemainingMah = t.RemainingMah;
        out->FullChargedMah = t.FullChargedMah;
        out->DesignMah = t.DesignMah;
        out->TargetFccMa = t.TargetFccMa;
        for (ULONG i = 0; i < MT6899_PD_MAX_PDOS; i++) {
            out->RawPdos[i] = t.RawPdos[i];
        }

        Irp->IoStatus.Status = STATUS_SUCCESS;
        Irp->IoStatus.Information = sizeof(MT6899_BATT_CHG_TELEMETRY);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    }

    if (irpSp->MajorFunction == IRP_MJ_DEVICE_CONTROL &&
        irpSp->Parameters.DeviceIoControl.IoControlCode == IOCTL_MT6899_BATT_SET_OTG_FORCE) {
        ULONG inLen = irpSp->Parameters.DeviceIoControl.InputBufferLength;
        PULONG inMode = (PULONG)Irp->AssociatedIrp.SystemBuffer;
        if (inLen < sizeof(ULONG) || !inMode || *inMode > 2UL) {
            Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_INVALID_PARAMETER;
        }
        ULONG mode = *inMode;
        InterlockedExchange(&ctx->Uc.OtgForceMode, (LONG)mode);
        BattLogWrite(&ctx->Log, "IOCTL: SetOtgForce mode=%lu", mode);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    }

    if (irpSp->MajorFunction == IRP_MJ_DEVICE_CONTROL && ctx->ClassHandle) {
        NTSTATUS st = BatteryClassIoctl(ctx->ClassHandle, Irp);
        if (st != STATUS_NOT_SUPPORTED) {
            return st;
        }
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return WdfDeviceWdmDispatchPreprocessedIrp(Device, Irp);
}

static NTSTATUS BattWdmIrpPreprocessSystemControl(
    _In_ WDFDEVICE Device,
    _Inout_ PIRP Irp
) {
    PBATT_DEVICE_CONTEXT ctx = GetBattContext(Device);

    if (ctx->ClassHandle && ctx->WmiRegistered) {
        SYSCTL_IRP_DISPOSITION disposition = IrpForward;
        NTSTATUS status = BatteryClassSystemControl(
            ctx->ClassHandle,
            &ctx->WmiLibContext,
            WdfDeviceWdmGetDeviceObject(Device),
            Irp,
            &disposition
        );
        switch (disposition) {
        case IrpProcessed:
            return status;
        case IrpNotCompleted:
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return status;
        case IrpForward:
        case IrpNotWmi:
        default:
            break;
        }
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return WdfDeviceWdmDispatchPreprocessedIrp(Device, Irp);
}

static NTSTATUS BattEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    PBATT_DEVICE_CONTEXT ctx = GetBattContext(Device);
    UNREFERENCED_PARAMETER(ResourcesRaw);

    BattLogInit(&ctx->Log);
    BattLogWrite(&ctx->Log, "PrepareHardware start");

    ULONG memIdx = 0;
    ULONG count = WdfCmResourceListGetCount(ResourcesTranslated);
    for (ULONG i = 0; i < count; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeMemory) {
            PVOID mapped = MmMapIoSpaceEx(desc->u.Memory.Start, desc->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
            if (mapped) {
                BattLogWrite(&ctx->Log, "ACPI Mem[%lu] PA=0x%08I64X len=0x%X",
                    memIdx, (ULONGLONG)desc->u.Memory.Start.QuadPart, desc->u.Memory.Length);
                if (memIdx == 0) {
                    ctx->I2c10Base = (PUCHAR)mapped;
                    ctx->I2c10Len = desc->u.Memory.Length;
                } else if (memIdx == 1) {
                    ctx->I2c5Base = (PUCHAR)mapped;
                    ctx->I2c5Len = desc->u.Memory.Length;
                } else {
                    MmUnmapIoSpace(mapped, desc->u.Memory.Length);
                }
                memIdx++;
            }
        }
    }

    // Explicitly map MT6899 GPIO (for GPIO 77 OVP isolation) and I2C clock-gate wraps
    PHYSICAL_ADDRESS pa;
    pa.QuadPart = (LONGLONG)MT6899_GPIO_PHYS;
    ctx->GpioBase = (PUCHAR)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);

    pa.QuadPart = (LONGLONG)MT6899_IMP_IIC_WRAP_C_PHYS;
    ctx->I2c10WrapBase = (PUCHAR)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);

    pa.QuadPart = (LONGLONG)MT6899_IMP_IIC_WRAP_N_PHYS;
    ctx->I2c5WrapBase = (PUCHAR)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);

    pa.QuadPart = (LONGLONG)MT6899_USB2_PHY_PHYS;
    ctx->U2PhyBase = (PUCHAR)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);

    pa.QuadPart = (LONGLONG)MT6899_SSUSB_IPPC_PAGE_PHYS;
    ctx->IppcPageBase = (PUCHAR)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);

    pa.QuadPart = (LONGLONG)MT6899_XHCI_PHYS;
    ctx->XhciBase = (PUCHAR)MmMapIoSpaceEx(pa, 0x1000, PAGE_READONLY | PAGE_NOCACHE);

    BattLogWrite(&ctx->Log, "MMIO: I2C10=%p I2C5=%p GPIO=%p WrapC=%p WrapN=%p U2PHY=%p IPPC=%p XHCI=%p",
        ctx->I2c10Base, ctx->I2c5Base, ctx->GpioBase, ctx->I2c10WrapBase, ctx->I2c5WrapBase,
        ctx->U2PhyBase, ctx->IppcPageBase, ctx->XhciBase);

    if (ctx->GpioBase) {
        BattLogWrite(&ctx->Log, "GPIO mux: 33=%lu 34=%lu 147=%lu 148=%lu 77=%lu",
            BattReadGpioMode(ctx->GpioBase, 33UL),
            BattReadGpioMode(ctx->GpioBase, 34UL),
            BattReadGpioMode(ctx->GpioBase, 147UL),
            BattReadGpioMode(ctx->GpioBase, 148UL),
            BattReadGpioMode(ctx->GpioBase, 77UL));
    }

    // Ensure I2C10 & I2C5 clocks are ungated and timing is valid
    BattI2cInitBus(ctx->I2c10Base, ctx->I2c10WrapBase, "I2C10", &ctx->Log);
    BattI2cInitBus(ctx->I2c5Base, ctx->I2c5WrapBase, "I2C5", &ctx->Log);

    // Initial synchronous BQ28Z610 read (real hardware only, no fake defaults)
    BATT_TELEMETRY initial;
    RtlZeroMemory(&initial, sizeof(initial));
    BOOLEAN fgOk = Bq28z610ReadTelemetry(ctx->I2c10Base, &initial);
    if (!fgOk) {
        Bq28z610ProbeDiag(ctx->I2c10Base, &ctx->Log);
        fgOk = Bq28z610ReadTelemetry(ctx->I2c10Base, &initial);
    }
    BattLogWrite(&ctx->Log, "BQ28Z610: probe ok=%u valid=%u rsoc=%lu%% vbat=%lu ibat=%+ld tbat=%ld.%ld rm=%lu fcc=%lu dc=%lu cyc=%lu",
        fgOk ? 1 : 0, initial.ValidHardware ? 1 : 0,
        initial.RsocPct, initial.VoltageMv, initial.CurrentMa,
        initial.TempDeciC / 10L, (initial.TempDeciC < 0 ? -initial.TempDeciC : initial.TempDeciC) % 10L,
        initial.RemainingMah, initial.FullChargedMah, initial.DesignMah, initial.CycleCount);

    // Probe MT6375 charger & initialize UltraCharge engine
    UCHAR icStat = 0;
    BOOLEAN chgOk = Mt6375ReadIcStat(ctx->I2c5Base, &icStat);
    BattLogWrite(&ctx->Log, "MT6375: probe ok=%u ic_stat=0x%02X pwr_rdy=%u",
        chgOk ? 1 : 0, icStat, Mt6375ReadPwrRdy(ctx->I2c5Base) ? 1 : 0);

    UcInit(&ctx->Uc, ctx->I2c10Base, ctx->I2c5Base, ctx->GpioBase, ctx->U2PhyBase, ctx->IppcPageBase, ctx->XhciBase, &ctx->Log);
    TYPEC_ROLE_DETECT initRole = TYPEC_ROLE_NONE;
    BOOLEAN polCc2 = FALSE;
    UCHAR ccStat = 0, roleCtrl = 0, pwr9f = 0, stat0 = 0, icStatInit = 0;
    PdProbeTypecRole(
        ctx->I2c5Base, ctx->Uc.Mt6375Isolated, 0UL, (ctx->Uc.State == UC_OTG_HOST),
        &initRole, &polCc2, &ccStat, &roleCtrl, &pwr9f);
    initial.OtgActive = (ctx->Uc.State == UC_OTG_HOST);
    initial.PdAttached = (initRole == TYPEC_ROLE_SINK);
    (VOID)Mt6375ReadStat0(ctx->I2c5Base, &stat0);
    (VOID)Mt6375ReadIcStat(ctx->I2c5Base, &icStatInit);
    initial.Mt6375PwrRdy = !initial.OtgActive && ((stat0 & MT6375_STAT0_PWR_RDY) != 0);
    ULONG initCvMv = 4480UL;
    ULONG initFccMa = initial.ValidHardware ? UcComputeTargetFccMa(initial.TempDeciC, &initCvMv) : 0UL;
    UcSyncTelemetryToBatt(&ctx->Uc, &initial, polCc2, ccStat, roleCtrl, pwr9f, stat0, icStatInit, initFccMa);
    UpdatePowerOnline(&initial);

    WdfWaitLockAcquire(ctx->CacheLock, NULL);
    ctx->Cache = initial;
    WdfWaitLockRelease(ctx->CacheLock);

    BATTERY_MINIPORT_INFO_V1_1 minfo;
    RtlZeroMemory(&minfo, sizeof(minfo));
    minfo.MajorVersion = BATTERY_CLASS_MAJOR_VERSION;
    minfo.MinorVersion = BATTERY_CLASS_MINOR_VERSION_1;
    minfo.Context = ctx;
    minfo.QueryTag = BattQueryTag;
    minfo.QueryInformation = BattQueryInformation;
    minfo.SetInformation = BattSetInformation;
    minfo.QueryStatus = BattQueryStatus;
    minfo.SetStatusNotify = BattSetStatusNotify;
    minfo.DisableStatusNotify = BattDisableStatusNotify;
    minfo.Pdo = WdfDeviceWdmGetPhysicalDevice(Device);
    minfo.Fdo = WdfDeviceWdmGetDeviceObject(Device);

    NTSTATUS status = BatteryClassInitializeDevice((PBATTERY_MINIPORT_INFO)&minfo, &ctx->ClassHandle);
    if (!NT_SUCCESS(status)) {
        BattLogWrite(&ctx->Log, "BatteryClassInitializeDevice failed: 0x%08X", status);
        return status;
    }

    // Register WMI so battc.sys exposes root\wmi\BatteryStatus (ChargeRate / DischargeRate)
    RtlInitUnicodeString(&ctx->RegistryPath, WdfDriverGetRegistryPath(WdfDeviceGetDriver(Device)));
    RtlZeroMemory(&ctx->WmiLibContext, sizeof(ctx->WmiLibContext));
    ctx->WmiLibContext.GuidCount = 0;
    ctx->WmiLibContext.GuidList = NULL;
    ctx->WmiLibContext.QueryWmiRegInfo = BattQueryWmiRegInfo;
    ctx->WmiLibContext.QueryWmiDataBlock = BattQueryWmiDataBlock;
    ctx->WmiRegistered = TRUE;
    NTSTATUS wmiSt = IoWMIRegistrationControl(WdfDeviceWdmGetDeviceObject(Device), WMIREG_ACTION_REGISTER);
    BattLogWrite(&ctx->Log, "WMI: IoWMIRegistrationControl(REGISTER) st=0x%08X", wmiSt);
    if (!NT_SUCCESS(wmiSt)) {
        ctx->WmiRegistered = FALSE;
    }

    KeClearEvent(&ctx->StopEvent);
    HANDLE hThread = NULL;
    status = PsCreateSystemThread(&hThread, THREAD_ALL_ACCESS, NULL, NULL, NULL, BattPollWorker, ctx);
    if (NT_SUCCESS(status)) {
        ObReferenceObjectByHandle(hThread, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, (PVOID *)&ctx->PollThread, NULL);
        ZwClose(hThread);
    } else {
        BattLogWrite(&ctx->Log, "PsCreateSystemThread failed: 0x%08X", status);
    }

    BattLogWrite(&ctx->Log, "PrepareHardware complete");
    return STATUS_SUCCESS;
}

static NTSTATUS BattEvtD0Exit(
    _In_ WDFDEVICE Device,
    _In_ WDF_POWER_DEVICE_STATE TargetState
) {
    PBATT_DEVICE_CONTEXT ctx = GetBattContext(Device);
    BattLogWrite(&ctx->Log, "D0Exit target=%u", (ULONG)TargetState);

    // Stop worker thread first, then safely tear down charge pump & drop back to 5V
    BattStopWorker(ctx);

    BATT_TELEMETRY snap;
    WdfWaitLockAcquire(ctx->CacheLock, NULL);
    snap = ctx->Cache;
    WdfWaitLockRelease(ctx->CacheLock);
    UcForceSafeExit(&ctx->Uc, &snap);

    return STATUS_SUCCESS;
}

static NTSTATUS BattEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    PBATT_DEVICE_CONTEXT ctx = GetBattContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);

    BattStopWorker(ctx);

    BATT_TELEMETRY snap;
    WdfWaitLockAcquire(ctx->CacheLock, NULL);
    snap = ctx->Cache;
    WdfWaitLockRelease(ctx->CacheLock);
    UcForceSafeExit(&ctx->Uc, &snap);

    if (ctx->WmiRegistered) {
        IoWMIRegistrationControl(WdfDeviceWdmGetDeviceObject(Device), WMIREG_ACTION_DEREGISTER);
        ctx->WmiRegistered = FALSE;
    }

    if (ctx->ClassHandle) {
        BatteryClassUnload(ctx->ClassHandle);
        ctx->ClassHandle = NULL;
    }

    if (ctx->GpioBase) {
        MmUnmapIoSpace(ctx->GpioBase, 0x1000);
        ctx->GpioBase = NULL;
    }
    if (ctx->I2c10WrapBase) {
        MmUnmapIoSpace(ctx->I2c10WrapBase, 0x1000);
        ctx->I2c10WrapBase = NULL;
    }
    if (ctx->XhciBase) {
        MmUnmapIoSpace(ctx->XhciBase, 0x1000);
        ctx->XhciBase = NULL;
    }
    if (ctx->U2PhyBase) {
        MmUnmapIoSpace(ctx->U2PhyBase, 0x1000);
        ctx->U2PhyBase = NULL;
    }
    if (ctx->IppcPageBase) {
        MmUnmapIoSpace(ctx->IppcPageBase, 0x1000);
        ctx->IppcPageBase = NULL;
    }
    if (ctx->I2c5WrapBase) {
        MmUnmapIoSpace(ctx->I2c5WrapBase, 0x1000);
        ctx->I2c5WrapBase = NULL;
    }
    if (ctx->I2c10Base) {
        MmUnmapIoSpace(ctx->I2c10Base, ctx->I2c10Len);
        ctx->I2c10Base = NULL;
    }
    if (ctx->I2c5Base) {
        MmUnmapIoSpace(ctx->I2c5Base, ctx->I2c5Len);
        ctx->I2c5Base = NULL;
    }

    BattLogWrite(&ctx->Log, "ReleaseHardware complete");
    return STATUS_SUCCESS;
}

static NTSTATUS BattEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit
) {
    UNREFERENCED_PARAMETER(Driver);

    WdfDeviceInitSetDeviceType(DeviceInit, FILE_DEVICE_BATTERY);
    WdfDeviceInitSetIoType(DeviceInit, WdfDeviceIoBuffered);

    NTSTATUS status = WdfDeviceInitAssignWdmIrpPreprocessCallback(
        DeviceInit,
        BattWdmIrpPreprocess,
        IRP_MJ_DEVICE_CONTROL,
        NULL,
        0
    );
    if (!NT_SUCCESS(status)) {
        return status;
    }

    status = WdfDeviceInitAssignWdmIrpPreprocessCallback(
        DeviceInit,
        BattWdmIrpPreprocessSystemControl,
        IRP_MJ_SYSTEM_CONTROL,
        NULL,
        0
    );
    if (!NT_SUCCESS(status)) {
        return status;
    }

    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDevicePrepareHardware = BattEvtPrepareHardware;
    pnpCallbacks.EvtDeviceD0Exit = BattEvtD0Exit;
    pnpCallbacks.EvtDeviceReleaseHardware = BattEvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, BATT_DEVICE_CONTEXT);

    WDFDEVICE device;
    status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    PBATT_DEVICE_CONTEXT ctx = GetBattContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;
    ctx->BatteryTag = 1;
    KeInitializeEvent(&ctx->StopEvent, NotificationEvent, FALSE);

    status = WdfWaitLockCreate(WDF_NO_OBJECT_ATTRIBUTES, &ctx->CacheLock);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    DECLARE_CONST_UNICODE_STRING(chgLink, MT6899_BATT_CHG_SYMLINK);
    NTSTATUS linkSt = WdfDeviceCreateSymbolicLink(device, &chgLink);
    UNREFERENCED_PARAMETER(linkSt);

    // Zero fake defaults: Cache stays zeroed with ValidHardware = FALSE until real BQ28Z610 read succeeds
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath
) {
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, BattEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
