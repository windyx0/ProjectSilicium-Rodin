#include <ntddk.h>
#include <wdf.h>
#include "mt6899_hw.h"

#define MT6899_NFC_TAG 'cfNM'

// Verified from fdt.dts & nxp_i2c.ko (I2C3 @ 0x11F00000, slave 0x28)
#define NXP_NFC_I2C_ADDR         0x28
#define NXP_GPIO_IRQ             37   // 0x25
#define NXP_GPIO_VEN             38   // 0x26
#define NXP_GPIO_CLKREQ          84   // 0x54

#define NFC_MAX_PKT_LEN          260
#define NFC_RX_RING_CAP          32

#define IOCTL_MT6899_NFC_RESET         CTL_CODE(FILE_DEVICE_UNKNOWN, 0x850, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_NFC_SEND_NCI      CTL_CODE(FILE_DEVICE_UNKNOWN, 0x851, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_NFC_RECV_NCI      CTL_CODE(FILE_DEVICE_UNKNOWN, 0x852, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_NFC_SET_DISCOVERY CTL_CODE(FILE_DEVICE_UNKNOWN, 0x853, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_NFC_GET_LAST_TAG  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x854, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899_NFC_GET_STATUS    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x855, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _NFC_PKT {
    ULONG   Len;
    UCHAR   Data[NFC_MAX_PKT_LEN];
} NFC_PKT, *PNFC_PKT;

typedef struct _NFC_TAG_INFO {
    BOOLEAN Detected;
    UCHAR   RfProtocol;
    UCHAR   RfTechMode;
    UCHAR   UidLen;
    UCHAR   Uid[16];
    USHORT  Atqa;
    UCHAR   Sak;
    LARGE_INTEGER DetectedTime;
} NFC_TAG_INFO, *PNFC_TAG_INFO;

typedef struct _NFC_STATUS {
    BOOLEAN HwReady;
    BOOLEAN DiscoveryActive;
    UCHAR   NciVersion;
    UCHAR   ChipType;
    ULONG   RxPacketCount;
    ULONG   TxPacketCount;
    NFC_TAG_INFO LastTag;
} NFC_STATUS, *PNFC_STATUS;

typedef struct _NFC_DEVICE_CONTEXT {
    WDFDEVICE       WdfDevice;
    WDFWAITLOCK     Lock;
    volatile UCHAR* I2c3Base;
    ULONG           I2c3Len;
    volatile UCHAR* GpioBase;

    NFC_PKT         RxRing[NFC_RX_RING_CAP];
    ULONG           RxHead;
    ULONG           RxTail;
    ULONG           RxCount;

    NFC_STATUS      Status;
    KEVENT          StopEvent;
    PKTHREAD        PollThread;
} NFC_DEVICE_CONTEXT, *PNFC_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(NFC_DEVICE_CONTEXT, GetNfcContext);

static VOID NfcQueuePush(_In_ PNFC_DEVICE_CONTEXT Ctx, _In_reads_bytes_(Len) const UCHAR* Buf, _In_ ULONG Len) {
    if (Len == 0 || Len > NFC_MAX_PKT_LEN) return;
    if (Ctx->RxCount >= NFC_RX_RING_CAP) {
        Ctx->RxHead = (Ctx->RxHead + 1) % NFC_RX_RING_CAP;
        Ctx->RxCount--;
    }
    PNFC_PKT slot = &Ctx->RxRing[Ctx->RxTail];
    slot->Len = Len;
    RtlCopyMemory(slot->Data, Buf, Len);
    Ctx->RxTail = (Ctx->RxTail + 1) % NFC_RX_RING_CAP;
    Ctx->RxCount++;
}

static BOOLEAN NfcQueuePop(_In_ PNFC_DEVICE_CONTEXT Ctx, _Out_ PNFC_PKT OutPkt) {
    if (Ctx->RxCount == 0) return FALSE;
    *OutPkt = Ctx->RxRing[Ctx->RxHead];
    Ctx->RxHead = (Ctx->RxHead + 1) % NFC_RX_RING_CAP;
    Ctx->RxCount--;
    return TRUE;
}

static VOID NfcParseNciPacket(_In_ PNFC_DEVICE_CONTEXT Ctx, _In_reads_bytes_(Len) const UCHAR* Pkt, _In_ ULONG Len) {
    if (Len < 3) return;
    UCHAR mt = (Pkt[0] >> 5) & 0x07U;
    UCHAR gid = Pkt[0] & 0x0FU;
    UCHAR oid = Pkt[1] & 0x3FU;

    // CORE_RESET_NTF (60 00) -> NCI version & NXP chip info
    if (mt == 3 && gid == 0 && oid == 0 && Len >= 6) {
        Ctx->Status.NciVersion = Pkt[4];
        if (Len >= 9) Ctx->Status.ChipType = Pkt[Len - 4];
    }
    // RF_INTF_ACTIVATED_NTF (61 05) -> extract NFC-A/B/F tag UID
    if (mt == 3 && gid == 1 && oid == 5 && Len >= 12) {
        Ctx->Status.LastTag.Detected = TRUE;
        Ctx->Status.LastTag.RfProtocol = Pkt[5];
        Ctx->Status.LastTag.RfTechMode = Pkt[6];
        KeQuerySystemTimePrecise(&Ctx->Status.LastTag.DetectedTime);
        // Technology-specific params start after RF Data Exchange params (idx ~10)
        if (Len >= 16) {
            UCHAR nfcidLen = Pkt[13];
            if (nfcidLen > 0 && nfcidLen <= 10 && (ULONG)(14 + nfcidLen) <= Len) {
                Ctx->Status.LastTag.UidLen = nfcidLen;
                RtlCopyMemory(Ctx->Status.LastTag.Uid, &Pkt[14], nfcidLen);
                Ctx->Status.LastTag.Atqa = (USHORT)Pkt[10] | ((USHORT)Pkt[11] << 8);
                Ctx->Status.LastTag.Sak = Pkt[Len - 1];
            }
        }
    }
}

static BOOLEAN NfcReadOnePacket(_In_ PNFC_DEVICE_CONTEXT Ctx) {
    if (!Ctx->I2c3Base || !Ctx->GpioBase) return FALSE;
    if (!MtkGpioGetIn(Ctx->GpioBase, NXP_GPIO_IRQ)) return FALSE;

    UCHAR hdr[3] = {0, 0, 0};
    if (!MtkI2cRawRead(Ctx->I2c3Base, NXP_NFC_I2C_ADDR, hdr, 3)) {
        return FALSE;
    }
    ULONG plen = hdr[2];
    UCHAR pkt[NFC_MAX_PKT_LEN];
    pkt[0] = hdr[0]; pkt[1] = hdr[1]; pkt[2] = hdr[2];
    if (plen > 0) {
        if (plen > NFC_MAX_PKT_LEN - 3) plen = NFC_MAX_PKT_LEN - 3;
        if (!MtkI2cRawRead(Ctx->I2c3Base, NXP_NFC_I2C_ADDR, &pkt[3], (USHORT)plen)) {
            return FALSE;
        }
    }
    ULONG total = 3 + plen;
    Ctx->Status.RxPacketCount++;
    NfcParseNciPacket(Ctx, pkt, total);
    NfcQueuePush(Ctx, pkt, total);
    return TRUE;
}

static BOOLEAN NfcSendNci(_In_ PNFC_DEVICE_CONTEXT Ctx, _In_reads_bytes_(Len) const UCHAR* Buf, _In_ ULONG Len) {
    if (!Ctx->I2c3Base || !Buf || Len < 3 || Len > NFC_MAX_PKT_LEN) return FALSE;
    if (!MtkI2cRawWrite(Ctx->I2c3Base, NXP_NFC_I2C_ADDR, Buf, (USHORT)Len)) return FALSE;
    Ctx->Status.TxPacketCount++;
    return TRUE;
}

static BOOLEAN NfcColdResetAndInit(_In_ PNFC_DEVICE_CONTEXT Ctx) {
    if (!Ctx->GpioBase || !Ctx->I2c3Base || MtkRegRead16(Ctx->I2c3Base, MTK_I2C_TIMING) == 0) {
        Ctx->Status.HwReady = FALSE;
        return FALSE;
    }

    MtkGpioSetMode(Ctx->GpioBase, NXP_GPIO_IRQ, 0);
    MtkGpioSetDir(Ctx->GpioBase, NXP_GPIO_IRQ, FALSE);
    MtkGpioSetMode(Ctx->GpioBase, NXP_GPIO_CLKREQ, 0);
    MtkGpioSetDir(Ctx->GpioBase, NXP_GPIO_CLKREQ, FALSE);
    MtkGpioSetMode(Ctx->GpioBase, NXP_GPIO_VEN, 0);
    MtkGpioSetDir(Ctx->GpioBase, NXP_GPIO_VEN, TRUE);

    // VEN LOW -> HIGH -> LOW -> HIGH (10 ms steps per nxp_i2c.ko gpio_set_ven)
    MtkGpioSetOut(Ctx->GpioBase, NXP_GPIO_VEN, FALSE);
    MtkDelayMs(10);
    MtkGpioSetOut(Ctx->GpioBase, NXP_GPIO_VEN, TRUE);
    MtkDelayMs(10);

    // NCI CORE_RESET_CMD (keep config)
    const UCHAR coreReset[] = { 0x20, 0x00, 0x01, 0x00 };
    if (!NfcSendNci(Ctx, coreReset, sizeof(coreReset))) {
        Ctx->Status.HwReady = FALSE;
        return FALSE;
    }

    for (int i = 0; i < 20; i++) {
        MtkDelayMs(5);
        (VOID)NfcReadOnePacket(Ctx);
    }

    // NCI CORE_INIT_CMD (NCI 2.0 feature bytes 00 00)
    const UCHAR coreInit[] = { 0x20, 0x01, 0x02, 0x00, 0x00 };
    (VOID)NfcSendNci(Ctx, coreInit, sizeof(coreInit));
    for (int i = 0; i < 10; i++) {
        MtkDelayMs(5);
        (VOID)NfcReadOnePacket(Ctx);
    }

    Ctx->Status.HwReady = TRUE;
    return TRUE;
}

static VOID NfcSetDiscovery(_In_ PNFC_DEVICE_CONTEXT Ctx, _In_ BOOLEAN Enable) {
    if (!Ctx->Status.HwReady) return;
    if (Enable) {
        const UCHAR discMap[] = { 0x21, 0x00, 0x0A, 0x03, 0x01, 0x01, 0x01, 0x02, 0x01, 0x02, 0x03, 0x01, 0x03 };
        const UCHAR startDisc[] = { 0x21, 0x03, 0x07, 0x03, 0x00, 0x01, 0x01, 0x01, 0x02, 0x01 };
        (VOID)NfcSendNci(Ctx, discMap, sizeof(discMap));
        MtkDelayMs(5);
        (VOID)NfcSendNci(Ctx, startDisc, sizeof(startDisc));
        Ctx->Status.DiscoveryActive = TRUE;
    } else {
        const UCHAR stopDisc[] = { 0x21, 0x06, 0x01, 0x00 }; // RF_DEACTIVATE(IDLE)
        (VOID)NfcSendNci(Ctx, stopDisc, sizeof(stopDisc));
        Ctx->Status.DiscoveryActive = FALSE;
    }
}

static VOID NfcPollThreadProc(_In_ PVOID StartContext) {
    PNFC_DEVICE_CONTEXT ctx = (PNFC_DEVICE_CONTEXT)StartContext;
    LARGE_INTEGER interval;
    interval.QuadPart = -200000LL; // 20 ms

    while (TRUE) {
        if (KeWaitForSingleObject(&ctx->StopEvent, Executive, KernelMode, FALSE, &interval) == STATUS_SUCCESS) {
            break;
        }
        if (ctx->Status.HwReady && ctx->GpioBase && MtkGpioGetIn(ctx->GpioBase, NXP_GPIO_IRQ)) {
            WdfWaitLockAcquire(ctx->Lock, NULL);
            for (int n = 0; n < 4; n++) {
                if (!NfcReadOnePacket(ctx)) break;
            }
            WdfWaitLockRelease(ctx->Lock);
        }
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID NfcEvtIoControl(
    _In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength, _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    PNFC_DEVICE_CONTEXT ctx = GetNfcContext(WdfIoQueueGetDevice(Queue));
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    size_t bytes = 0;

    switch (IoControlCode) {
        case IOCTL_MT6899_NFC_RESET:
            WdfWaitLockAcquire(ctx->Lock, NULL);
            st = NfcColdResetAndInit(ctx) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
            WdfWaitLockRelease(ctx->Lock);
            break;

        case IOCTL_MT6899_NFC_SEND_NCI: {
            PUCHAR buf = NULL;
            size_t len = 0;
            st = WdfRequestRetrieveInputBuffer(Request, 3, (PVOID*)&buf, &len);
            if (NT_SUCCESS(st)) {
                WdfWaitLockAcquire(ctx->Lock, NULL);
                st = NfcSendNci(ctx, buf, (ULONG)len) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
                WdfWaitLockRelease(ctx->Lock);
            }
            break;
        }

        case IOCTL_MT6899_NFC_RECV_NCI: {
            PUCHAR out = NULL;
            size_t outLen = 0;
            st = WdfRequestRetrieveOutputBuffer(Request, 3, (PVOID*)&out, &outLen);
            if (NT_SUCCESS(st)) {
                NFC_PKT pkt;
                WdfWaitLockAcquire(ctx->Lock, NULL);
                BOOLEAN ok = NfcQueuePop(ctx, &pkt);
                WdfWaitLockRelease(ctx->Lock);
                if (!ok) {
                    st = STATUS_NO_MORE_ENTRIES;
                } else if (outLen < pkt.Len) {
                    st = STATUS_BUFFER_TOO_SMALL;
                    bytes = pkt.Len;
                } else {
                    RtlCopyMemory(out, pkt.Data, pkt.Len);
                    bytes = pkt.Len;
                    st = STATUS_SUCCESS;
                }
            }
            break;
        }

        case IOCTL_MT6899_NFC_SET_DISCOVERY: {
            PBOOLEAN en = NULL;
            st = WdfRequestRetrieveInputBuffer(Request, sizeof(BOOLEAN), (PVOID*)&en, NULL);
            if (NT_SUCCESS(st)) {
                WdfWaitLockAcquire(ctx->Lock, NULL);
                NfcSetDiscovery(ctx, *en);
                WdfWaitLockRelease(ctx->Lock);
            }
            break;
        }

        case IOCTL_MT6899_NFC_GET_LAST_TAG: {
            PNFC_TAG_INFO out = NULL;
            st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*out), (PVOID*)&out, NULL);
            if (NT_SUCCESS(st)) {
                WdfWaitLockAcquire(ctx->Lock, NULL);
                *out = ctx->Status.LastTag;
                WdfWaitLockRelease(ctx->Lock);
                bytes = sizeof(*out);
            }
            break;
        }

        case IOCTL_MT6899_NFC_GET_STATUS: {
            PNFC_STATUS out = NULL;
            st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*out), (PVOID*)&out, NULL);
            if (NT_SUCCESS(st)) {
                WdfWaitLockAcquire(ctx->Lock, NULL);
                *out = ctx->Status;
                WdfWaitLockRelease(ctx->Lock);
                bytes = sizeof(*out);
            }
            break;
        }
    }
    WdfRequestCompleteWithInformation(Request, st, bytes);
}

static NTSTATUS NfcPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesRaw);
    PNFC_DEVICE_CONTEXT ctx = GetNfcContext(Device);

    ULONG cnt = WdfCmResourceListGetCount(ResourcesTranslated);
    for (ULONG i = 0; i < cnt; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (d && d->Type == CmResourceTypeMemory && !ctx->I2c3Base) {
            ctx->I2c3Len = d->u.Memory.Length;
            ctx->I2c3Base = (volatile UCHAR*)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        }
    }

    PHYSICAL_ADDRESS gpioPa;
    gpioPa.QuadPart = (LONGLONG)MT6899_GPIO_PHYS;
    ctx->GpioBase = (volatile UCHAR*)MmMapIoSpaceEx(gpioPa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);

    (VOID)NfcColdResetAndInit(ctx);

    KeInitializeEvent(&ctx->StopEvent, NotificationEvent, FALSE);
    HANDLE hThread = NULL;
    if (NT_SUCCESS(PsCreateSystemThread(&hThread, THREAD_ALL_ACCESS, NULL, NULL, NULL, NfcPollThreadProc, ctx))) {
        (VOID)ObReferenceObjectByHandle(hThread, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, (PVOID*)&ctx->PollThread, NULL);
        ZwClose(hThread);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS NfcReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated) {
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PNFC_DEVICE_CONTEXT ctx = GetNfcContext(Device);
    if (ctx->PollThread) {
        KeSetEvent(&ctx->StopEvent, IO_NO_INCREMENT, FALSE);
        KeWaitForSingleObject(ctx->PollThread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(ctx->PollThread);
        ctx->PollThread = NULL;
    }
    if (ctx->GpioBase) {
        MtkGpioSetOut(ctx->GpioBase, NXP_GPIO_VEN, FALSE);
        MmUnmapIoSpace((PVOID)ctx->GpioBase, 0x1000);
        ctx->GpioBase = NULL;
    }
    if (ctx->I2c3Base) { MmUnmapIoSpace((PVOID)ctx->I2c3Base, ctx->I2c3Len); ctx->I2c3Base = NULL; }
    return STATUS_SUCCESS;
}

static NTSTATUS NfcDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit) {
    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = NfcPrepareHardware;
    pnp.EvtDeviceReleaseHardware = NfcReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, NFC_DEVICE_CONTEXT);

    WDFDEVICE device;
    NTSTATUS st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st)) return st;

    PNFC_DEVICE_CONTEXT ctx = GetNfcContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;

    WDF_OBJECT_ATTRIBUTES lockAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&lockAttr);
    lockAttr.ParentObject = device;
    st = WdfWaitLockCreate(&lockAttr, &ctx->Lock);
    if (!NT_SUCCESS(st)) return st;

    DECLARE_CONST_UNICODE_STRING(dosName, L"\\DosDevices\\MT6899NFC");
    (VOID)WdfDeviceCreateSymbolicLink(device, &dosName);

    WDF_IO_QUEUE_CONFIG qcfg;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qcfg, WdfIoQueueDispatchSequential);
    qcfg.EvtIoDeviceControl = NfcEvtIoControl;
    WDF_OBJECT_ATTRIBUTES qAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&qAttr);
    qAttr.ExecutionLevel = WdfExecutionLevelPassive;
    return WdfIoQueueCreate(device, &qcfg, &qAttr, NULL);
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath) {
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, NfcDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
