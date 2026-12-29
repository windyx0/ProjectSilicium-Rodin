#include <ntddk.h>
#include <wdf.h>
#include <vhf.h>
#include "mt6899_hw.h"

#define MT6899_HAPTIC_TAG 'paHM'

// AW86927 I2C address & registers (verified from fdt.dts & haptic.ko)
#define AW86927_I2C_ADDR          0x5A
#define AW86927_RST_GPIO          22
#define AW86927_IRQ_GPIO          21

#define AW_REG_PLAYCFG1           0x06
#define AW_REG_PLAYCFG2           0x07
#define AW_REG_PLAYCFG4           0x09
#define AW_REG_CONTCFG1           0x1D
#define AW_REG_GLBRD5             0x3F
#define AW_REG_EFRD9              0x61
#define AW_REG_CHIPID_H           0x64
#define AW_REG_CHIPID_L           0x65

#define AW_PLAYCFG4_GO            0x01
#define AW_PLAYCFG4_STOP          0x02

#define HAPTIC_MAX_DURATION_MS    500UL

// Custom diagnostic IOCTLs on \\.\MT6899Haptic
#define IOCTL_MT6899_HAPTIC_TRIGGER CTL_CODE(FILE_DEVICE_UNKNOWN, 0x810, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_HAPTIC_STOP    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x811, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_HAPTIC_STATUS  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x812, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _MT6899_HAPTIC_REQ {
    ULONG DurationMs;
    UCHAR IntensityPct; // 0..100
    UCHAR Reserved[3];
} MT6899_HAPTIC_REQ, *PMT6899_HAPTIC_REQ;

typedef struct _MT6899_HAPTIC_STATUS {
    BOOLEAN HwReady;
    BOOLEAN Active;
    USHORT  ChipId;
    UCHAR   GlbState;
    UCHAR   Gain;
    UCHAR   BoostVol;
    UCHAR   Reserved;
} MT6899_HAPTIC_STATUS, *PMT6899_HAPTIC_STATUS;

// Standard Windows HID Simple Haptics Controller Descriptor (Usage Page 0x0E)
// Report ID 1: Output Report (Manual Trigger: WaveformIndex(u16), Intensity(u8), RepeatCount(u8), RetriggerPeriodMs(u16))
// Report ID 2: Feature Report (AutoTrigger waveform + Intensity)
static const UCHAR g_HapticHidReportDesc[] = {
    0x05, 0x0E,       // Usage Page (Haptics)
    0x09, 0x01,       // Usage (Simple Haptics Controller)
    0xA1, 0x01,       // Collection (Application)

    0x05, 0x0E,       //   Usage Page (Haptics)
    0x09, 0x20,       //   Usage (Auto Trigger)
    0x85, 0x02,       //   Report ID (2)
    0x15, 0x00,       //   Logical Minimum (0)
    0x27, 0xFF, 0xFF, 0x00, 0x00, // Logical Maximum (65535)
    0x75, 0x10,       //   Report Size (16)
    0x95, 0x01,       //   Report Count (1)
    0xB1, 0x02,       //   Feature (Data,Var,Abs)

    0x09, 0x23,       //   Usage (Intensity)
    0x15, 0x00,
    0x26, 0x64, 0x00, //   Logical Maximum (100)
    0x75, 0x08,       //   Report Size (8)
    0x95, 0x01,
    0xB1, 0x02,       //   Feature (Data,Var,Abs)

    0x09, 0x21,       //   Usage (Manual Trigger)
    0x85, 0x01,       //   Report ID (1)
    0x09, 0x20,       //   Usage (Waveform List - fallback scalar ID)
    0x15, 0x00,
    0x27, 0xFF, 0xFF, 0x00, 0x00,
    0x75, 0x10,       //   Report Size (16)
    0x95, 0x01,
    0x91, 0x02,       //   Output (Data,Var,Abs)

    0x09, 0x23,       //   Usage (Intensity)
    0x15, 0x00,
    0x26, 0x64, 0x00,
    0x75, 0x08,
    0x95, 0x01,
    0x91, 0x02,       //   Output (Data,Var,Abs)

    0x09, 0x24,       //   Usage (Repeat Count)
    0x15, 0x00,
    0x26, 0xFF, 0x00,
    0x75, 0x08,
    0x95, 0x01,
    0x91, 0x02,       //   Output (Data,Var,Abs)

    0x09, 0x25,       //   Usage (Retrigger Period)
    0x15, 0x00,
    0x27, 0xFF, 0xFF, 0x00, 0x00,
    0x75, 0x10,
    0x95, 0x01,
    0x91, 0x02,       //   Output (Data,Var,Abs)

    0xC0              // End Collection
};

typedef struct _HAPTIC_DEVICE_CONTEXT {
    WDFDEVICE       WdfDevice;
    VHFHANDLE       VhfHandle;
    WDFWAITLOCK     HwLock;
    WDFTIMER        StopTimer;
    WDFWORKITEM     PlayWorkItem;
    LONG            PendingDurMs;
    LONG            PendingIntensity;

    volatile UCHAR* I2c0Base;
    ULONG           I2c0Len;
    volatile UCHAR* GpioBase;

    BOOLEAN         HwReady;
    BOOLEAN         Active;
    USHORT          ChipId;
    UCHAR           CurrentGain;
    UCHAR           BoostVol;
    USHORT          AutoWaveform;
    UCHAR           AutoIntensity;
} HAPTIC_DEVICE_CONTEXT, *PHAPTIC_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(HAPTIC_DEVICE_CONTEXT, GetHapticContext);

static VOID Aw86927StopMotor(_In_ PHAPTIC_DEVICE_CONTEXT Ctx) {
    if (!Ctx->HwReady || !Ctx->I2c0Base) {
        Ctx->Active = FALSE;
        return;
    }
    MtkI2cWriteReg8(Ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_PLAYCFG4, AW_PLAYCFG4_STOP);
    for (int i = 0; i < 15; i++) {
        UCHAR st = 0;
        if (MtkI2cReadReg8(Ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_GLBRD5, &st)) {
            if ((st & 0x0FU) == 0x00U) break;
        }
        MtkDelayMs(2);
    }
    Ctx->Active = FALSE;
}

static VOID Aw86927PlayPulse(_In_ PHAPTIC_DEVICE_CONTEXT Ctx, _In_ ULONG DurationMs, _In_ UCHAR IntensityPct) {
    if (DurationMs == 0) DurationMs = 30;
    if (DurationMs > HAPTIC_MAX_DURATION_MS) DurationMs = HAPTIC_MAX_DURATION_MS;
    if (IntensityPct > 100) IntensityPct = 100;
    if (IntensityPct == 0) {
        WdfTimerStop(Ctx->StopTimer, FALSE);
        Aw86927StopMotor(Ctx);
        return;
    }

    UCHAR gain = (UCHAR)(((ULONG)IntensityPct * 0x80UL) / 100UL);
    if (gain < 0x10) gain = 0x10;
    Ctx->CurrentGain = gain;

    if (Ctx->HwReady && Ctx->I2c0Base) {
        Aw86927StopMotor(Ctx);
        MtkI2cWriteReg8(Ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_PLAYCFG2, gain);
        MtkI2cUpdateBits8(Ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_CONTCFG1, 0x80, 0x80);
        MtkI2cWriteReg8(Ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_PLAYCFG4, AW_PLAYCFG4_GO);
        Ctx->Active = TRUE;
    }

    WdfTimerStart(Ctx->StopTimer, WDF_REL_TIMEOUT_IN_MS(DurationMs));
}

static BOOLEAN Aw86927InitHardware(_In_ PHAPTIC_DEVICE_CONTEXT Ctx) {
    if (Ctx->GpioBase) {
        MtkGpioSetMode(Ctx->GpioBase, AW86927_RST_GPIO, 0);
        MtkGpioSetDir(Ctx->GpioBase, AW86927_RST_GPIO, TRUE);
        MtkGpioSetOut(Ctx->GpioBase, AW86927_RST_GPIO, FALSE);
        MtkDelayMs(2);
        MtkGpioSetOut(Ctx->GpioBase, AW86927_RST_GPIO, TRUE);
        MtkDelayMs(5);

        MtkGpioSetMode(Ctx->GpioBase, AW86927_IRQ_GPIO, 0);
        MtkGpioSetDir(Ctx->GpioBase, AW86927_IRQ_GPIO, FALSE);
    }

    if (!Ctx->I2c0Base || MtkRegRead16(Ctx->I2c0Base, MTK_I2C_TIMING) == 0) {
        return FALSE;
    }

    UCHAR idH = 0, idL = 0, qual = 0;
    if (!MtkI2cReadReg8(Ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_CHIPID_H, &idH) ||
        !MtkI2cReadReg8(Ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_CHIPID_L, &idL)) {
        return FALSE;
    }
    Ctx->ChipId = (USHORT)(((USHORT)idH << 8) | (USHORT)idL);

    if (MtkI2cReadReg8(Ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_EFRD9, &qual)) {
        if ((qual & 0x80U) == 0) {
            return FALSE;
        }
    }

    // Program boost voltage clamped [0x28..0x70] -> DT default 0x64
    Ctx->BoostVol = 0x64;
    MtkI2cUpdateBits8(Ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_PLAYCFG1, 0x7F, Ctx->BoostVol);
    Ctx->CurrentGain = 0x80;
    MtkI2cWriteReg8(Ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_PLAYCFG2, Ctx->CurrentGain);
    MtkI2cWriteReg8(Ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_PLAYCFG4, AW_PLAYCFG4_STOP);
    Ctx->HwReady = TRUE;
    return TRUE;
}

static VOID HapticStopTimerEvt(_In_ WDFTIMER Timer) {
    PHAPTIC_DEVICE_CONTEXT ctx = GetHapticContext(WdfTimerGetParentObject(Timer));
    WdfWaitLockAcquire(ctx->HwLock, NULL);
    Aw86927StopMotor(ctx);
    WdfWaitLockRelease(ctx->HwLock);
}

static VOID HapticPlayWorkItemEvt(_In_ WDFWORKITEM WorkItem) {
    PHAPTIC_DEVICE_CONTEXT ctx = GetHapticContext(WdfWorkItemGetParentObject(WorkItem));
    LONG durMs = InterlockedExchange(&ctx->PendingDurMs, 0);
    LONG intensity = InterlockedExchange(&ctx->PendingIntensity, -1);
    if (durMs > 0 && intensity >= 0) {
        WdfWaitLockAcquire(ctx->HwLock, NULL);
        Aw86927PlayPulse(ctx, (ULONG)durMs, (UCHAR)intensity);
        WdfWaitLockRelease(ctx->HwLock);
    }
}

static VOID HapticVhfWriteReport(
    _In_ PVOID VhfClientContext,
    _In_ VHFOPERATIONHANDLE VhfOperationHandle,
    _In_opt_ PVOID VhfOperationContext,
    _In_ PHID_XFER_PACKET HidTransferPacket
) {
    UNREFERENCED_PARAMETER(VhfOperationContext);
    PHAPTIC_DEVICE_CONTEXT ctx = (PHAPTIC_DEVICE_CONTEXT)VhfClientContext;
    if (HidTransferPacket && HidTransferPacket->reportBuffer && HidTransferPacket->reportBufferLen >= 7) {
        PUCHAR b = HidTransferPacket->reportBuffer;
        // [0]=ReportID(1), [1..2]=Waveform(u16), [3]=Intensity(0..100), [4]=Repeat, [5..6]=PeriodMs
        UCHAR intensity = b[3];
        USHORT waveform = (USHORT)b[1] | ((USHORT)b[2] << 8);
        ULONG durMs = (waveform == 0x1004) ? 100 : (waveform == 0x1005 ? 200 : 35);
        InterlockedExchange(&ctx->PendingDurMs, (LONG)durMs);
        InterlockedExchange(&ctx->PendingIntensity, (LONG)intensity);
        if (ctx->PlayWorkItem) {
            WdfWorkItemEnqueue(ctx->PlayWorkItem);
        }
    }
    VhfAsyncOperationComplete(VhfOperationHandle, STATUS_SUCCESS);
}

static VOID HapticVhfSetFeature(
    _In_ PVOID VhfClientContext,
    _In_ VHFOPERATIONHANDLE VhfOperationHandle,
    _In_opt_ PVOID VhfOperationContext,
    _In_ PHID_XFER_PACKET HidTransferPacket
) {
    UNREFERENCED_PARAMETER(VhfOperationContext);
    PHAPTIC_DEVICE_CONTEXT ctx = (PHAPTIC_DEVICE_CONTEXT)VhfClientContext;
    if (HidTransferPacket && HidTransferPacket->reportBuffer && HidTransferPacket->reportBufferLen >= 4) {
        PUCHAR b = HidTransferPacket->reportBuffer;
        ctx->AutoWaveform = (USHORT)b[1] | ((USHORT)b[2] << 8);
        ctx->AutoIntensity = b[3];
    }
    VhfAsyncOperationComplete(VhfOperationHandle, STATUS_SUCCESS);
}

static VOID HapticVhfGetFeature(
    _In_ PVOID VhfClientContext,
    _In_ VHFOPERATIONHANDLE VhfOperationHandle,
    _In_opt_ PVOID VhfOperationContext,
    _In_ PHID_XFER_PACKET HidTransferPacket
) {
    UNREFERENCED_PARAMETER(VhfOperationContext);
    PHAPTIC_DEVICE_CONTEXT ctx = (PHAPTIC_DEVICE_CONTEXT)VhfClientContext;
    if (HidTransferPacket && HidTransferPacket->reportBuffer && HidTransferPacket->reportBufferLen >= 4) {
        PUCHAR b = HidTransferPacket->reportBuffer;
        b[0] = 2;
        b[1] = (UCHAR)(ctx->AutoWaveform & 0xFF);
        b[2] = (UCHAR)((ctx->AutoWaveform >> 8) & 0xFF);
        b[3] = ctx->AutoIntensity;
    }
    VhfAsyncOperationComplete(VhfOperationHandle, STATUS_SUCCESS);
}

static VOID HapticEvtIoDeviceControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    PHAPTIC_DEVICE_CONTEXT ctx = GetHapticContext(WdfIoQueueGetDevice(Queue));
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    size_t bytes = 0;

    switch (IoControlCode) {
        case IOCTL_MT6899_HAPTIC_TRIGGER: {
            PMT6899_HAPTIC_REQ req = NULL;
            st = WdfRequestRetrieveInputBuffer(Request, sizeof(*req), (PVOID*)&req, NULL);
            if (NT_SUCCESS(st)) {
                WdfWaitLockAcquire(ctx->HwLock, NULL);
                Aw86927PlayPulse(ctx, req->DurationMs, req->IntensityPct);
                WdfWaitLockRelease(ctx->HwLock);
            }
            break;
        }
        case IOCTL_MT6899_HAPTIC_STOP:
            WdfWaitLockAcquire(ctx->HwLock, NULL);
            WdfTimerStop(ctx->StopTimer, FALSE);
            Aw86927StopMotor(ctx);
            WdfWaitLockRelease(ctx->HwLock);
            st = STATUS_SUCCESS;
            break;
        case IOCTL_MT6899_HAPTIC_STATUS: {
            PMT6899_HAPTIC_STATUS out = NULL;
            st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*out), (PVOID*)&out, NULL);
            if (NT_SUCCESS(st)) {
                WdfWaitLockAcquire(ctx->HwLock, NULL);
                RtlZeroMemory(out, sizeof(*out));
                out->HwReady = ctx->HwReady;
                out->Active = ctx->Active;
                out->ChipId = ctx->ChipId;
                out->Gain = ctx->CurrentGain;
                out->BoostVol = ctx->BoostVol;
                if (ctx->HwReady && ctx->I2c0Base) {
                    MtkI2cReadReg8(ctx->I2c0Base, AW86927_I2C_ADDR, AW_REG_GLBRD5, &out->GlbState);
                }
                WdfWaitLockRelease(ctx->HwLock);
                bytes = sizeof(*out);
            }
            break;
        }
    }
    WdfRequestCompleteWithInformation(Request, st, bytes);
}

static NTSTATUS HapticPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesRaw);
    PHAPTIC_DEVICE_CONTEXT ctx = GetHapticContext(Device);

    ULONG cnt = WdfCmResourceListGetCount(ResourcesTranslated);
    for (ULONG i = 0; i < cnt; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (d && d->Type == CmResourceTypeMemory && !ctx->I2c0Base) {
            ctx->I2c0Len = d->u.Memory.Length;
            ctx->I2c0Base = (volatile UCHAR*)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        }
    }

    PHYSICAL_ADDRESS gpioPa;
    gpioPa.QuadPart = (LONGLONG)MT6899_GPIO_PHYS;
    ctx->GpioBase = (volatile UCHAR*)MmMapIoSpaceEx(gpioPa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);

    (VOID)Aw86927InitHardware(ctx);

    VHF_CONFIG vhfCfg;
    VHF_CONFIG_INIT(&vhfCfg, WdfDeviceWdmGetDeviceObject(Device), sizeof(g_HapticHidReportDesc), (PUCHAR)g_HapticHidReportDesc);
    vhfCfg.VendorID = 0x3403;  // Awinic
    vhfCfg.ProductID = 0x8692; // AW86927
    vhfCfg.VersionNumber = 0x0100;
    vhfCfg.VhfClientContext = ctx;
    vhfCfg.EvtVhfAsyncOperationWriteReport = HapticVhfWriteReport;
    vhfCfg.EvtVhfAsyncOperationSetFeature = HapticVhfSetFeature;
    vhfCfg.EvtVhfAsyncOperationGetFeature = HapticVhfGetFeature;

    NTSTATUS st = VhfCreate(&vhfCfg, &ctx->VhfHandle);
    if (!NT_SUCCESS(st)) return st;
    st = VhfStart(ctx->VhfHandle);
    if (!NT_SUCCESS(st)) {
        VhfDelete(ctx->VhfHandle, TRUE);
        ctx->VhfHandle = NULL;
    }
    return st;
}

static NTSTATUS HapticReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated) {
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PHAPTIC_DEVICE_CONTEXT ctx = GetHapticContext(Device);
    WdfTimerStop(ctx->StopTimer, TRUE);
    if (ctx->PlayWorkItem) {
        WdfWorkItemFlush(ctx->PlayWorkItem);
    }
    Aw86927StopMotor(ctx);

    if (ctx->VhfHandle) {
        VhfDelete(ctx->VhfHandle, TRUE);
        ctx->VhfHandle = NULL;
    }
    if (ctx->I2c0Base) { MmUnmapIoSpace((PVOID)ctx->I2c0Base, ctx->I2c0Len); ctx->I2c0Base = NULL; }
    if (ctx->GpioBase) { MmUnmapIoSpace((PVOID)ctx->GpioBase, 0x1000); ctx->GpioBase = NULL; }
    return STATUS_SUCCESS;
}

static NTSTATUS HapticDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit) {
    UNREFERENCED_PARAMETER(Driver);
    WdfFdoInitSetFilter(DeviceInit);

    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = HapticPrepareHardware;
    pnp.EvtDeviceReleaseHardware = HapticReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, HAPTIC_DEVICE_CONTEXT);

    WDFDEVICE device;
    NTSTATUS st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st)) return st;

    PHAPTIC_DEVICE_CONTEXT ctx = GetHapticContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;
    ctx->AutoWaveform = 0x1003;
    ctx->AutoIntensity = 80;

    WDF_OBJECT_ATTRIBUTES lockAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&lockAttr);
    lockAttr.ParentObject = device;
    st = WdfWaitLockCreate(&lockAttr, &ctx->HwLock);
    if (!NT_SUCCESS(st)) return st;

    WDF_TIMER_CONFIG tcfg;
    WDF_TIMER_CONFIG_INIT(&tcfg, HapticStopTimerEvt);
    tcfg.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES tAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&tAttr);
    tAttr.ParentObject = device;
    tAttr.ExecutionLevel = WdfExecutionLevelPassive;
    st = WdfTimerCreate(&tcfg, &tAttr, &ctx->StopTimer);
    if (!NT_SUCCESS(st)) return st;

    WDF_WORKITEM_CONFIG wcfg;
    WDF_WORKITEM_CONFIG_INIT(&wcfg, HapticPlayWorkItemEvt);
    wcfg.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES wAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&wAttr);
    wAttr.ParentObject = device;
    st = WdfWorkItemCreate(&wcfg, &wAttr, &ctx->PlayWorkItem);
    if (!NT_SUCCESS(st)) return st;

    DECLARE_CONST_UNICODE_STRING(dosName, L"\\DosDevices\\MT6899Haptic");
    (VOID)WdfDeviceCreateSymbolicLink(device, &dosName);

    WDF_IO_QUEUE_CONFIG qcfg;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qcfg, WdfIoQueueDispatchSequential);
    qcfg.EvtIoDeviceControl = HapticEvtIoDeviceControl;
    WDF_OBJECT_ATTRIBUTES qAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&qAttr);
    qAttr.ExecutionLevel = WdfExecutionLevelPassive;
    return WdfIoQueueCreate(device, &qcfg, &qAttr, NULL);
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath) {
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, HapticDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
