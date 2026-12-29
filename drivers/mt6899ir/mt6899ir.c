#include <ntddk.h>
#include <wdf.h>
#include "mt6899_hw.h"

#define MT6899_IR_TAG 'rITM'

// Verified from fdt.dts, mtk-pwm.ko, mtk_irtx_pwm.ko
#define IRTX_LED_GPIO         119   // 0x77 (mode 0 = idle GPIO OUT LOW, mode 1 = PWM)
#define PWM_GLOBAL_ENABLE_OFF 0x0000UL
#define PWM_CH0_OFF           0x0010UL
#define PWM_CH1_OFF           0x0030UL

#define PWM_CH_CON_OFF        0x0000UL
#define PWM_CH_HDUR_OFF       0x0004UL
#define PWM_CH_LDUR_OFF       0x0008UL
#define PWM_CH_GDUR_OFF       0x000CUL
#define PWM_CH_BUF0_ADDR_OFF  0x0010UL
#define PWM_CH_BUF0_SIZE_OFF  0x0014UL
#define PWM_CH_BUF0_ADDRH_OFF 0x003CUL

#define IR_DMA_MAX_WORDS      256
#define IR_MAX_PATTERNS       256

#define IOCTL_MT6899_IR_SET_CARRIER   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x840, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_IR_TRANSMIT_RAW  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x841, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_IR_TRANSMIT_NEC  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x842, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_IR_GET_STATUS    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x843, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _MT6899_IR_CARRIER_REQ {
    ULONG CarrierHz;   // 20000..60000, default 38000
    ULONG DutyPct;     // 10..50, default 33
    ULONG PwmChannel;  // 0 or 1, default 0
} MT6899_IR_CARRIER_REQ, *PMT6899_IR_CARRIER_REQ;

typedef struct _MT6899_IR_RAW_REQ {
    ULONG PatternCount;
    ULONG DurationsUs[IR_MAX_PATTERNS]; // alternating mark, space, mark, ...
} MT6899_IR_RAW_REQ, *PMT6899_IR_RAW_REQ;

typedef struct _MT6899_IR_NEC_REQ {
    ULONG NecCode32; // LSB or standard 32-bit NEC frame (addr, ~addr, cmd, ~cmd)
} MT6899_IR_NEC_REQ, *PMT6899_IR_NEC_REQ;

typedef struct _MT6899_IR_STATUS {
    BOOLEAN HwReady;
    ULONG   CarrierHz;
    ULONG   DutyPct;
    ULONG   PwmChannel;
    ULONG   TxCount;
} MT6899_IR_STATUS, *PMT6899_IR_STATUS;

typedef struct _IR_DEVICE_CONTEXT {
    WDFDEVICE       WdfDevice;
    WDFWAITLOCK     TxLock;

    volatile UCHAR* PwmBase;
    ULONG           PwmLen;
    volatile UCHAR* GpioBase;

    PULONG          DmaBufVa;
    PHYSICAL_ADDRESS DmaBufPa;

    ULONG           CarrierHz;
    ULONG           DutyPct;
    ULONG           PwmChannel;
    ULONG           TxCount;
} IR_DEVICE_CONTEXT, *PIR_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(IR_DEVICE_CONTEXT, GetIrContext);

static VOID IrSetLedIdle(_In_ PIR_DEVICE_CONTEXT Ctx) {
    if (Ctx->PwmBase) {
        ULONG en = MtkRegRead32(Ctx->PwmBase, PWM_GLOBAL_ENABLE_OFF);
        en &= ~(1UL << Ctx->PwmChannel);
        MtkRegWrite32(Ctx->PwmBase, PWM_GLOBAL_ENABLE_OFF, en);
    }
    if (Ctx->GpioBase) {
        // Never leave IR LED active at idle
        MtkGpioSetMode(Ctx->GpioBase, IRTX_LED_GPIO, 0);
        MtkGpioSetDir(Ctx->GpioBase, IRTX_LED_GPIO, TRUE);
        MtkGpioSetOut(Ctx->GpioBase, IRTX_LED_GPIO, FALSE);
    }
}

static NTSTATUS IrTransmitPattern(_In_ PIR_DEVICE_CONTEXT Ctx, _In_ const ULONG* DurationsUs, _In_ ULONG Count) {
    if (!Ctx->PwmBase || !Ctx->DmaBufVa || !DurationsUs || Count == 0 || Count > IR_MAX_PATTERNS) {
        return STATUS_INVALID_PARAMETER;
    }

    ULONG carrier = (Ctx->CarrierHz >= 20000 && Ctx->CarrierHz <= 60000) ? Ctx->CarrierHz : 38000;
    ULONG duty = (Ctx->DutyPct >= 10 && Ctx->DutyPct <= 50) ? Ctx->DutyPct : 33;

    // 26 MHz base clock, one carrier cycle period in microseconds = 1e6 / carrier
    ULONG periodClks = 26000000UL / carrier;
    ULONG hiDur = (periodClks * duty) / 100UL;
    ULONG loDur = periodClks - hiDur;
    if (hiDur == 0) hiDur = 1;
    if (loDur == 0) loDur = 1;

    // Pack bit pattern into DMA words (1 bit = 1 carrier cycle = 1e6/carrier us)
    RtlZeroMemory(Ctx->DmaBufVa, IR_DMA_MAX_WORDS * sizeof(ULONG));
    ULONG bitPos = 0;
    ULONG maxBits = IR_DMA_MAX_WORDS * 32UL;
    ULONG totalUs = 0;

    for (ULONG i = 0; i < Count; i++) {
        ULONG durUs = DurationsUs[i];
        if (durUs > 50000) durUs = 50000;
        totalUs += durUs;
        ULONG cycles = (ULONG)(((ULONGLONG)durUs * carrier + 500000ULL) / 1000000ULL);
        BOOLEAN mark = ((i & 1U) == 0);
        for (ULONG c = 0; c < cycles && bitPos < maxBits; c++, bitPos++) {
            if (mark) {
                Ctx->DmaBufVa[bitPos >> 5] |= (1UL << (bitPos & 31U));
            }
        }
    }

    if (bitPos == 0) return STATUS_INVALID_PARAMETER;
    ULONG wordCount = (bitPos + 31UL) / 32UL;
    ULONG chOff = (Ctx->PwmChannel == 1) ? PWM_CH1_OFF : PWM_CH0_OFF;
    volatile UCHAR* ch = Ctx->PwmBase + chOff;

    // Switch GPIO119 to PWM mode
    if (Ctx->GpioBase) {
        MtkGpioSetMode(Ctx->GpioBase, IRTX_LED_GPIO, 1);
    }

    // Program MTK PWM memory mode (CON: datasrc=1 memory mode, clk=26MHz)
    MtkRegWrite32(ch, PWM_CH_CON_OFF, 0x00000020UL);
    MtkRegWrite32(ch, PWM_CH_HDUR_OFF, (hiDur - 1UL) & 0xFFFFUL);
    MtkRegWrite32(ch, PWM_CH_LDUR_OFF, (loDur - 1UL) & 0xFFFFUL);
    MtkRegWrite32(ch, PWM_CH_GDUR_OFF, 0);
    MtkRegWrite32(ch, PWM_CH_BUF0_ADDR_OFF, Ctx->DmaBufPa.LowPart);
    MtkRegModify32(ch, PWM_CH_BUF0_ADDRH_OFF, 0xFUL, (ULONG)(Ctx->DmaBufPa.QuadPart >> 32) & 0xFUL);
    MtkRegWrite32(ch, PWM_CH_BUF0_SIZE_OFF, wordCount & 0xFFFFUL);

    MtkRegModify32(Ctx->PwmBase, PWM_GLOBAL_ENABLE_OFF, 0, (1UL << Ctx->PwmChannel));
    MtkDelayUs(totalUs + 500);
    IrSetLedIdle(Ctx);

    Ctx->TxCount++;
    return STATUS_SUCCESS;
}

static VOID IrEvtIoControl(
    _In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength, _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    PIR_DEVICE_CONTEXT ctx = GetIrContext(WdfIoQueueGetDevice(Queue));
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    size_t bytes = 0;

    switch (IoControlCode) {
        case IOCTL_MT6899_IR_SET_CARRIER: {
            PMT6899_IR_CARRIER_REQ req = NULL;
            st = WdfRequestRetrieveInputBuffer(Request, sizeof(*req), (PVOID*)&req, NULL);
            if (NT_SUCCESS(st)) {
                WdfWaitLockAcquire(ctx->TxLock, NULL);
                if (req->CarrierHz >= 20000 && req->CarrierHz <= 60000) ctx->CarrierHz = req->CarrierHz;
                if (req->DutyPct >= 10 && req->DutyPct <= 50) ctx->DutyPct = req->DutyPct;
                if (req->PwmChannel <= 1) ctx->PwmChannel = req->PwmChannel;
                WdfWaitLockRelease(ctx->TxLock);
            }
            break;
        }
        case IOCTL_MT6899_IR_TRANSMIT_RAW: {
            PMT6899_IR_RAW_REQ req = NULL;
            st = WdfRequestRetrieveInputBuffer(Request, sizeof(*req), (PVOID*)&req, NULL);
            if (NT_SUCCESS(st)) {
                WdfWaitLockAcquire(ctx->TxLock, NULL);
                st = IrTransmitPattern(ctx, req->DurationsUs, req->PatternCount);
                WdfWaitLockRelease(ctx->TxLock);
            }
            break;
        }
        case IOCTL_MT6899_IR_TRANSMIT_NEC: {
            PMT6899_IR_NEC_REQ req = NULL;
            st = WdfRequestRetrieveInputBuffer(Request, sizeof(*req), (PVOID*)&req, NULL);
            if (NT_SUCCESS(st)) {
                // Encode 32-bit NEC frame: 9ms/4.5ms AGC + 32 bits + 560us stop
                ULONG pat[67];
                ULONG p = 0;
                pat[p++] = 9000;
                pat[p++] = 4500;
                for (ULONG b = 0; b < 32; b++) {
                    pat[p++] = 560;
                    pat[p++] = ((req->NecCode32 >> b) & 1UL) ? 1690 : 560;
                }
                pat[p++] = 560;
                WdfWaitLockAcquire(ctx->TxLock, NULL);
                st = IrTransmitPattern(ctx, pat, p);
                WdfWaitLockRelease(ctx->TxLock);
            }
            break;
        }
        case IOCTL_MT6899_IR_GET_STATUS: {
            PMT6899_IR_STATUS out = NULL;
            st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*out), (PVOID*)&out, NULL);
            if (NT_SUCCESS(st)) {
                WdfWaitLockAcquire(ctx->TxLock, NULL);
                out->HwReady = (ctx->PwmBase != NULL && ctx->DmaBufVa != NULL);
                out->CarrierHz = ctx->CarrierHz;
                out->DutyPct = ctx->DutyPct;
                out->PwmChannel = ctx->PwmChannel;
                out->TxCount = ctx->TxCount;
                WdfWaitLockRelease(ctx->TxLock);
                bytes = sizeof(*out);
            }
            break;
        }
    }
    WdfRequestCompleteWithInformation(Request, st, bytes);
}

static NTSTATUS IrPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesRaw);
    PIR_DEVICE_CONTEXT ctx = GetIrContext(Device);

    ULONG cnt = WdfCmResourceListGetCount(ResourcesTranslated);
    for (ULONG i = 0; i < cnt; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (d && d->Type == CmResourceTypeMemory && !ctx->PwmBase) {
            ctx->PwmLen = d->u.Memory.Length;
            ctx->PwmBase = (volatile UCHAR*)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        }
    }

    PHYSICAL_ADDRESS pa;
    pa.QuadPart = (LONGLONG)MT6899_GPIO_PHYS;
    ctx->GpioBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);

    PHYSICAL_ADDRESS low, high, boundary;
    low.QuadPart = 0;
    high.QuadPart = 0xFFFFFFFFULL;
    boundary.QuadPart = 0;
    ctx->DmaBufVa = (PULONG)MmAllocateContiguousMemorySpecifyCache(
        IR_DMA_MAX_WORDS * sizeof(ULONG), low, high, boundary, MmNonCached);
    if (ctx->DmaBufVa) {
        RtlZeroMemory(ctx->DmaBufVa, IR_DMA_MAX_WORDS * sizeof(ULONG));
        ctx->DmaBufPa = MmGetPhysicalAddress(ctx->DmaBufVa);
    }

    IrSetLedIdle(ctx);
    return STATUS_SUCCESS;
}

static NTSTATUS IrReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated) {
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PIR_DEVICE_CONTEXT ctx = GetIrContext(Device);
    IrSetLedIdle(ctx);
    if (ctx->DmaBufVa) { MmFreeContiguousMemorySpecifyCache(ctx->DmaBufVa, IR_DMA_MAX_WORDS * sizeof(ULONG), MmNonCached); ctx->DmaBufVa = NULL; }
    if (ctx->PwmBase)  { MmUnmapIoSpace((PVOID)ctx->PwmBase, ctx->PwmLen); ctx->PwmBase = NULL; }
    if (ctx->GpioBase) { MmUnmapIoSpace((PVOID)ctx->GpioBase, 0x1000); ctx->GpioBase = NULL; }
    return STATUS_SUCCESS;
}

static NTSTATUS IrDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit) {
    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = IrPrepareHardware;
    pnp.EvtDeviceReleaseHardware = IrReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, IR_DEVICE_CONTEXT);

    WDFDEVICE device;
    NTSTATUS st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st)) return st;

    PIR_DEVICE_CONTEXT ctx = GetIrContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;
    ctx->CarrierHz = 38000;
    ctx->DutyPct = 33;
    ctx->PwmChannel = 0;

    WDF_OBJECT_ATTRIBUTES lockAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&lockAttr);
    lockAttr.ParentObject = device;
    st = WdfWaitLockCreate(&lockAttr, &ctx->TxLock);
    if (!NT_SUCCESS(st)) return st;

    DECLARE_CONST_UNICODE_STRING(dosName, L"\\DosDevices\\MT6899IR");
    (VOID)WdfDeviceCreateSymbolicLink(device, &dosName);

    WDF_IO_QUEUE_CONFIG qcfg;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qcfg, WdfIoQueueDispatchSequential);
    qcfg.EvtIoDeviceControl = IrEvtIoControl;
    WDF_OBJECT_ATTRIBUTES qAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&qAttr);
    qAttr.ExecutionLevel = WdfExecutionLevelPassive;
    return WdfIoQueueCreate(device, &qcfg, &qAttr, NULL);
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath) {
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, IrDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
