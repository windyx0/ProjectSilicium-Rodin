#include <ntddk.h>
#include <wdf.h>
#include <initguid.h>
#ifndef BOOL
typedef int BOOL;
#endif
#ifndef BYTE
typedef unsigned char BYTE;
#endif
#ifndef MAX_PATH
#define MAX_PATH 260
#endif
#ifndef _FILETIME_
#define _FILETIME_
typedef struct _FILETIME {
    ULONG dwLowDateTime;
    ULONG dwHighDateTime;
} FILETIME, *PFILETIME, *LPFILETIME;
#endif
#include <gnssdriver.h>
#include "mt6899_hw.h"

#define MT6899_GNSS_TAG 'snGM'

// Verified from fdt.dts & gps_drv_dl_v051.ko:
// _CRS Mem0 = CONN_GPS @ 0x18C00000 (0x100000), IRQ = 0x1C3 (0x1A3 + 32)
#define MTK_GPS_EMI_PHYS          0x88A00000ULL
#define MTK_GPS_EMI_LEN           0x00100000UL
#define MTK_TIA2_PHYS             0x1CC00000ULL
#define MTK_SMC_GPS_PWR           0xC2000537ULL

// GPS EMI NMEA shared ring offsets (from gps_drv_dl_v051.ko)
#define GPS_EMI_MAGIC             0x47505330UL
#define GPS_EMI_NMEA_RING_OFF     0x00010000UL
#define GPS_EMI_NMEA_RING_SIZE    0x00004000UL

typedef struct _GNSS_DEVICE_CONTEXT {
    WDFDEVICE        WdfDevice;
    WDFINTERRUPT     Interrupt;
    WDFWAITLOCK      Lock;
    WDFQUEUE         FixQueue;
    WDFQUEUE         NmeaQueue;
    WDFQUEUE         DriverReqQueue;
    WDFQUEUE         AgnssQueue;
    WDFQUEUE         NiQueue;
    WDFQUEUE         ErrorQueue;
    WDFTIMER         PollTimer;

    volatile UCHAR*  GpsBase;
    ULONG            GpsLen;
    volatile UCHAR*  ConnInfraBase;
    volatile UCHAR*  GpsEmiBase;

    BOOLEAN          HwReady;
    BOOLEAN          LocationEnabled;
    BOOLEAN          FixSessionActive;
    ULONG            ActiveSessionId;
    ULONG            FixLevelOfDetails;

    ULONG            RingReadIdx;
    CHAR             LineBuf[256];
    ULONG            LineLen;

    BOOLEAN          HasValidFix;
    double           LastLat;
    double           LastLon;
    double           LastAlt;
    double           LastSpeed;
    double           LastHeading;
    float            LastHdop;
} GNSS_DEVICE_CONTEXT, *PGNSS_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(GNSS_DEVICE_CONTEXT, GetGnssContext);

static double ParseDecDouble(_In_ const CHAR* s, _In_ ULONG len) {
    if (!s || len == 0) return 0.0;
    BOOLEAN neg = FALSE;
    ULONG i = 0;
    if (s[0] == '-') { neg = TRUE; i++; }
    else if (s[0] == '+') { i++; }

    double val = 0.0;
    double frac = 0.0;
    double div = 1.0;
    BOOLEAN inFrac = FALSE;
    for (; i < len; i++) {
        CHAR c = s[i];
        if (c == '.') { inFrac = TRUE; continue; }
        if (c < '0' || c > '9') break;
        if (!inFrac) val = val * 10.0 + (double)(c - '0');
        else { div *= 10.0; frac += (double)(c - '0') / div; }
    }
    val += frac;
    return neg ? -val : val;
}

static double NmeaCoordToDeg(_In_ const CHAR* field, _In_ ULONG len, _In_ CHAR hemi, _In_ BOOLEAN isLon) {
    double raw = ParseDecDouble(field, len);
    int degDigits = isLon ? 3 : 2;
    (VOID)degDigits;
    int deg = (int)(raw / 100.0);
    double mins = raw - (double)(deg * 100);
    double res = (double)deg + (mins / 60.0);
    if (hemi == 'S' || hemi == 'W') res = -res;
    return res;
}

static VOID GnssParseNmeaSentence(_In_ PGNSS_DEVICE_CONTEXT Ctx, _In_ const CHAR* Line, _In_ ULONG Len) {
    if (Len < 12 || Line[0] != '$') return;

    // Complete pending IOCTL_GNSS_LISTEN_NMEA if queued
    WDFREQUEST nmeaReq = NULL;
    if (NT_SUCCESS(WdfIoQueueRetrieveNextRequest(Ctx->NmeaQueue, &nmeaReq))) {
        PGNSS_EVENT ev = NULL;
        size_t evLen = 0;
        if (NT_SUCCESS(WdfRequestRetrieveOutputBuffer(nmeaReq, sizeof(GNSS_EVENT), (PVOID*)&ev, &evLen))) {
            RtlZeroMemory(ev, sizeof(GNSS_EVENT));
            ev->Size = sizeof(GNSS_EVENT);
            ev->Version = GNSS_DRIVER_VERSION_5;
            ev->EventType = GNSS_Event_NmeaData;
            ev->EventDataSize = sizeof(GNSS_NMEA_DATA);
            ev->NmeaData.Size = sizeof(GNSS_NMEA_DATA);
            ev->NmeaData.Version = GNSS_DRIVER_VERSION_5;
            ULONG copyLen = (Len < sizeof(ev->NmeaData.NmeaSentences) - 1) ? Len : (ULONG)(sizeof(ev->NmeaData.NmeaSentences) - 1);
            RtlCopyMemory(ev->NmeaData.NmeaSentences, Line, copyLen);
            WdfRequestCompleteWithInformation(nmeaReq, STATUS_SUCCESS, sizeof(GNSS_EVENT));
        } else {
            WdfRequestComplete(nmeaReq, STATUS_BUFFER_TOO_SMALL);
        }
    }

    // Parse GGA or RMC sentences ($GPGGA / $GNGGA / $GPRMC / $GNRMC)
    BOOLEAN isGga = (Len > 6 && Line[3] == 'G' && Line[4] == 'G' && Line[5] == 'A');
    BOOLEAN isRmc = (Len > 6 && Line[3] == 'R' && Line[4] == 'M' && Line[5] == 'C');
    if (!isGga && !isRmc) return;

    const CHAR* fields[16] = {0};
    ULONG flens[16] = {0};
    ULONG fidx = 0;
    ULONG start = 0;
    for (ULONG i = 0; i <= Len && fidx < 16; i++) {
        if (i == Len || Line[i] == ',' || Line[i] == '*') {
            fields[fidx] = &Line[start];
            flens[fidx] = i - start;
            fidx++;
            start = i + 1;
            if (i < Len && Line[i] == '*') break;
        }
    }

    if (isGga && fidx >= 10) {
        if (flens[6] > 0 && fields[6][0] != '0' && flens[2] >= 4 && flens[4] >= 5) {
            CHAR ns = (flens[3] > 0) ? fields[3][0] : 'N';
            CHAR ew = (flens[5] > 0) ? fields[5][0] : 'E';
            Ctx->LastLat = NmeaCoordToDeg(fields[2], flens[2], ns, FALSE);
            Ctx->LastLon = NmeaCoordToDeg(fields[4], flens[4], ew, TRUE);
            Ctx->LastAlt = ParseDecDouble(fields[9], flens[9]);
            Ctx->LastHdop = (float)ParseDecDouble(fields[8], flens[8]);
            Ctx->HasValidFix = TRUE;
        }
    } else if (isRmc && fidx >= 9) {
        if (flens[2] > 0 && fields[2][0] == 'A' && flens[3] >= 4 && flens[5] >= 5) {
            CHAR ns = (flens[4] > 0) ? fields[4][0] : 'N';
            CHAR ew = (flens[6] > 0) ? fields[6][0] : 'E';
            Ctx->LastLat = NmeaCoordToDeg(fields[3], flens[3], ns, FALSE);
            Ctx->LastLon = NmeaCoordToDeg(fields[5], flens[5], ew, TRUE);
            Ctx->LastSpeed = ParseDecDouble(fields[7], flens[7]) * 0.514444; // knots -> m/s
            Ctx->LastHeading = ParseDecDouble(fields[8], flens[8]);
            Ctx->HasValidFix = TRUE;
        }
    }
}

static VOID GnssTryCompletePendingFix(_In_ PGNSS_DEVICE_CONTEXT Ctx) {
    if (!Ctx->HasValidFix || !Ctx->FixSessionActive) return;

    WDFREQUEST req = NULL;
    if (!NT_SUCCESS(WdfIoQueueRetrieveNextRequest(Ctx->FixQueue, &req))) return;

    PGNSS_EVENT ev = NULL;
    if (!NT_SUCCESS(WdfRequestRetrieveOutputBuffer(req, sizeof(GNSS_EVENT), (PVOID*)&ev, NULL))) {
        WdfRequestComplete(req, STATUS_BUFFER_TOO_SMALL);
        return;
    }

    RtlZeroMemory(ev, sizeof(GNSS_EVENT));
    ev->Size = sizeof(GNSS_EVENT);
    ev->Version = GNSS_DRIVER_VERSION_5;
    ev->EventType = GNSS_Event_FixAvailable;
    ev->EventDataSize = sizeof(GNSS_FIXDATA);

    PGNSS_FIXDATA fix = &ev->FixData;
    fix->Size = sizeof(GNSS_FIXDATA);
    fix->Version = GNSS_DRIVER_VERSION_5;
    fix->FixSessionID = Ctx->ActiveSessionId;
    LARGE_INTEGER sysTime;
    KeQuerySystemTimePrecise(&sysTime);
    fix->FixTimeStamp.dwLowDateTime = sysTime.LowPart;
    fix->FixTimeStamp.dwHighDateTime = (ULONG)sysTime.HighPart;
    fix->IsFinalFix = TRUE;
    fix->FixStatus = STATUS_SUCCESS;
    fix->FixLevelOfDetails = GNSS_FIXDETAIL_BASIC | GNSS_FIXDETAIL_ACCURACY;

    fix->BasicData.Size = sizeof(GNSS_FIXDATA_BASIC);
    fix->BasicData.Version = GNSS_DRIVER_VERSION_5;
    fix->BasicData.Latitude = Ctx->LastLat;
    fix->BasicData.Longitude = Ctx->LastLon;
    fix->BasicData.Altitude = Ctx->LastAlt;
    fix->BasicData.Speed = Ctx->LastSpeed;
    fix->BasicData.Heading = Ctx->LastHeading;

    fix->AccuracyData.Size = sizeof(GNSS_FIXDATA_ACCURACY);
    fix->AccuracyData.Version = GNSS_DRIVER_VERSION_5;
    fix->AccuracyData.HorizontalAccuracy = 15;
    fix->AccuracyData.HorizontalConfidence = 68;
    fix->AccuracyData.HorizontalDilutionOfPrecision = (Ctx->LastHdop > 0.0f) ? Ctx->LastHdop : 1.5f;

    WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, sizeof(GNSS_EVENT));
}

static VOID GnssDrainEmiNmea(_In_ PGNSS_DEVICE_CONTEXT Ctx) {
    if (!Ctx->GpsEmiBase) return;
    volatile UCHAR* ring = Ctx->GpsEmiBase + GPS_EMI_NMEA_RING_OFF;
    ULONG wrIdx = *(volatile ULONG*)Ctx->GpsEmiBase;
    if (wrIdx == 0 || wrIdx == 0xFFFFFFFFUL || wrIdx >= GPS_EMI_NMEA_RING_SIZE) return;

    ULONG steps = 0;
    while (Ctx->RingReadIdx != wrIdx && steps++ < 1024) {
        CHAR c = (CHAR)ring[Ctx->RingReadIdx];
        Ctx->RingReadIdx = (Ctx->RingReadIdx + 1) % GPS_EMI_NMEA_RING_SIZE;
        if (c == '\r' || c == '\n') {
            if (Ctx->LineLen > 0) {
                Ctx->LineBuf[Ctx->LineLen] = '\0';
                GnssParseNmeaSentence(Ctx, Ctx->LineBuf, Ctx->LineLen);
                Ctx->LineLen = 0;
            }
        } else if (Ctx->LineLen < sizeof(Ctx->LineBuf) - 1) {
            Ctx->LineBuf[Ctx->LineLen++] = c;
        }
    }
    GnssTryCompletePendingFix(Ctx);
}

static VOID GnssPollTimerEvt(_In_ WDFTIMER Timer) {
    PGNSS_DEVICE_CONTEXT ctx = GetGnssContext(WdfTimerGetParentObject(Timer));
    WdfWaitLockAcquire(ctx->Lock, NULL);
    GnssDrainEmiNmea(ctx);
    WdfWaitLockRelease(ctx->Lock);
}

static BOOLEAN GnssIsr(_In_ WDFINTERRUPT Interrupt, _In_ ULONG MessageID) {
    UNREFERENCED_PARAMETER(MessageID);
    PGNSS_DEVICE_CONTEXT ctx = GetGnssContext(WdfInterruptGetDevice(Interrupt));
    if (!ctx->GpsBase) return FALSE;
    return FALSE; // Handled safely by timer drain until full GPS DMA ACK is enabled
}

static VOID GnssEvtIoControl(
    _In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength, _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    PGNSS_DEVICE_CONTEXT ctx = GetGnssContext(WdfIoQueueGetDevice(Queue));
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    size_t bytes = 0;

    switch (IoControlCode) {
        case IOCTL_GNSS_GET_DEVICE_CAPABILITY: {
            PGNSS_DEVICE_CAPABILITY cap = NULL;
            st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*cap), (PVOID*)&cap, NULL);
            if (NT_SUCCESS(st)) {
                RtlZeroMemory(cap, sizeof(*cap));
                cap->Size = sizeof(*cap);
                cap->Version = GNSS_DRIVER_VERSION_5;
                cap->SupportMultipleFixSessions = FALSE;
                cap->SupportMultipleAppSessions = FALSE;
                cap->RequireAGnssInjection = FALSE;
                cap->SupportDistanceTracking = TRUE;
                cap->SupportContinuousTracking = TRUE;
                bytes = sizeof(*cap);
            }
            break;
        }
        case IOCTL_GNSS_GET_CHIPSETINFO: {
            PGNSS_CHIPSETINFO info = NULL;
            st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*info), (PVOID*)&info, NULL);
            if (NT_SUCCESS(st)) {
                RtlZeroMemory(info, sizeof(*info));
                info->Size = sizeof(*info);
                info->Version = GNSS_DRIVER_VERSION_5;
                RtlCopyMemory(info->ManufacturerID, L"MediaTek", sizeof(L"MediaTek"));
                RtlCopyMemory(info->HardwareID, L"MT6899-GNSS", sizeof(L"MT6899-GNSS"));
                RtlCopyMemory(info->FirmwareVersion, L"v051", sizeof(L"v051"));
                bytes = sizeof(*info);
            }
            break;
        }
        case IOCTL_GNSS_SEND_PLATFORM_CAPABILITY:
        case IOCTL_GNSS_INJECT_AGNSS:
        case IOCTL_GNSS_SET_SUPL_HSLP:
        case IOCTL_GNSS_CONFIG_SUPL_CERT:
        case IOCTL_GNSS_SET_V2UPL_CONFIG:
        case IOCTL_GNSS_RESPOND_NI:
            st = STATUS_SUCCESS;
            break;

        case IOCTL_GNSS_SEND_DRIVERCOMMAND: {
            PGNSS_DRIVERCOMMAND_PARAM cmd = NULL;
            st = WdfRequestRetrieveInputBuffer(Request, sizeof(*cmd), (PVOID*)&cmd, NULL);
            if (NT_SUCCESS(st) && cmd->CommandType == GNSS_SetLocationServiceEnabled && cmd->CommandDataSize >= sizeof(BOOL)) {
                ctx->LocationEnabled = (*(BOOL*)cmd->CommandData) ? TRUE : FALSE;
            }
            break;
        }

        case IOCTL_GNSS_START_FIXSESSION:
        case IOCTL_GNSS_MODIFY_FIXSESSION: {
            PGNSS_FIXSESSION_PARAM p = NULL;
            st = WdfRequestRetrieveInputBuffer(Request, sizeof(*p), (PVOID*)&p, NULL);
            if (NT_SUCCESS(st)) {
                WdfWaitLockAcquire(ctx->Lock, NULL);
                ctx->FixSessionActive = TRUE;
                ctx->ActiveSessionId = p->FixSessionID;
                ctx->FixLevelOfDetails = p->FixLevelOfDetails;
                WdfWaitLockRelease(ctx->Lock);
            }
            break;
        }

        case IOCTL_GNSS_STOP_FIXSESSION: {
            WdfWaitLockAcquire(ctx->Lock, NULL);
            ctx->FixSessionActive = FALSE;
            WDFREQUEST pending = NULL;
            while (NT_SUCCESS(WdfIoQueueRetrieveNextRequest(ctx->FixQueue, &pending))) {
                WdfRequestComplete(pending, STATUS_CANCELLED);
            }
            WdfWaitLockRelease(ctx->Lock);
            st = STATUS_SUCCESS;
            break;
        }

        case IOCTL_GNSS_GET_FIXDATA:
            st = WdfRequestForwardToIoQueue(Request, ctx->FixQueue);
            if (NT_SUCCESS(st)) {
                WdfWaitLockAcquire(ctx->Lock, NULL);
                GnssTryCompletePendingFix(ctx);
                WdfWaitLockRelease(ctx->Lock);
                return;
            }
            break;

        case IOCTL_GNSS_LISTEN_NMEA:
            st = WdfRequestForwardToIoQueue(Request, ctx->NmeaQueue);
            if (NT_SUCCESS(st)) return;
            break;

        case IOCTL_GNSS_LISTEN_DRIVER_REQUEST:
            st = WdfRequestForwardToIoQueue(Request, ctx->DriverReqQueue);
            if (NT_SUCCESS(st)) return;
            break;

        case IOCTL_GNSS_LISTEN_AGNSS:
            st = WdfRequestForwardToIoQueue(Request, ctx->AgnssQueue);
            if (NT_SUCCESS(st)) return;
            break;

        case IOCTL_GNSS_LISTEN_NI:
            st = WdfRequestForwardToIoQueue(Request, ctx->NiQueue);
            if (NT_SUCCESS(st)) return;
            break;

        case IOCTL_GNSS_LISTEN_ERROR:
            st = WdfRequestForwardToIoQueue(Request, ctx->ErrorQueue);
            if (NT_SUCCESS(st)) return;
            break;
    }

    WdfRequestCompleteWithInformation(Request, st, bytes);
}

static NTSTATUS GnssPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesRaw);
    PGNSS_DEVICE_CONTEXT ctx = GetGnssContext(Device);

    ULONG cnt = WdfCmResourceListGetCount(ResourcesTranslated);
    for (ULONG i = 0; i < cnt; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (d && d->Type == CmResourceTypeMemory && !ctx->GpsBase) {
            ctx->GpsLen = d->u.Memory.Length;
            ctx->GpsBase = (volatile UCHAR*)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        }
    }

    PHYSICAL_ADDRESS pa;
    pa.QuadPart = (LONGLONG)MT6899_CONNSYS_PHYS;
    ctx->ConnInfraBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x20000, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = (LONGLONG)MTK_GPS_EMI_PHYS;
    ctx->GpsEmiBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, MTK_GPS_EMI_LEN, PAGE_READWRITE | PAGE_NOCACHE);

    // Check ConnInfra & power GPS via ATF SMC (verified in gps_drv_dl_v051.ko)
    if (ctx->ConnInfraBase) {
        ULONG chipId = MtkRegRead32(ctx->ConnInfraBase, 0x01000UL);
        if (chipId != 0 && chipId != 0xFFFFFFFFUL) {
            (VOID)MtkSmcCall(MTK_SMC_GPS_PWR, 2, 0, 0);
            ctx->HwReady = TRUE;
        }
    }

    WdfTimerStart(ctx->PollTimer, WDF_REL_TIMEOUT_IN_MS(500));
    return STATUS_SUCCESS;
}

static NTSTATUS GnssReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated) {
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PGNSS_DEVICE_CONTEXT ctx = GetGnssContext(Device);
    WdfTimerStop(ctx->PollTimer, TRUE);
    if (ctx->GpsBase)       { MmUnmapIoSpace((PVOID)ctx->GpsBase, ctx->GpsLen);       ctx->GpsBase = NULL; }
    if (ctx->ConnInfraBase) { MmUnmapIoSpace((PVOID)ctx->ConnInfraBase, 0x20000);     ctx->ConnInfraBase = NULL; }
    if (ctx->GpsEmiBase)    { MmUnmapIoSpace((PVOID)ctx->GpsEmiBase, MTK_GPS_EMI_LEN); ctx->GpsEmiBase = NULL; }
    return STATUS_SUCCESS;
}

static NTSTATUS GnssDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit) {
    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = GnssPrepareHardware;
    pnp.EvtDeviceReleaseHardware = GnssReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, GNSS_DEVICE_CONTEXT);

    WDFDEVICE device;
    NTSTATUS st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st)) return st;

    PGNSS_DEVICE_CONTEXT ctx = GetGnssContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;

    WDF_OBJECT_ATTRIBUTES lockAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&lockAttr);
    lockAttr.ParentObject = device;
    st = WdfWaitLockCreate(&lockAttr, &ctx->Lock);
    if (!NT_SUCCESS(st)) return st;

    WDF_INTERRUPT_CONFIG icfg;
    WDF_INTERRUPT_CONFIG_INIT(&icfg, GnssIsr, NULL);
    (VOID)WdfInterruptCreate(device, &icfg, WDF_NO_OBJECT_ATTRIBUTES, &ctx->Interrupt);

    WDF_TIMER_CONFIG tcfg;
    WDF_TIMER_CONFIG_INIT_PERIODIC(&tcfg, GnssPollTimerEvt, 500);
    tcfg.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES tAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&tAttr);
    tAttr.ParentObject = device;
    tAttr.ExecutionLevel = WdfExecutionLevelPassive;
    st = WdfTimerCreate(&tcfg, &tAttr, &ctx->PollTimer);
    if (!NT_SUCCESS(st)) return st;

    WDF_IO_QUEUE_CONFIG qdef;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qdef, WdfIoQueueDispatchParallel);
    qdef.EvtIoDeviceControl = GnssEvtIoControl;
    WDF_OBJECT_ATTRIBUTES qAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&qAttr);
    qAttr.ExecutionLevel = WdfExecutionLevelPassive;
    st = WdfIoQueueCreate(device, &qdef, &qAttr, NULL);
    if (!NT_SUCCESS(st)) return st;

    WDF_IO_QUEUE_CONFIG qman;
    WDF_IO_QUEUE_CONFIG_INIT(&qman, WdfIoQueueDispatchManual);
    WDFQUEUE* manQueues[] = { &ctx->FixQueue, &ctx->NmeaQueue, &ctx->DriverReqQueue, &ctx->AgnssQueue, &ctx->NiQueue, &ctx->ErrorQueue };
    for (ULONG i = 0; i < ARRAYSIZE(manQueues); i++) {
        st = WdfIoQueueCreate(device, &qman, WDF_NO_OBJECT_ATTRIBUTES, manQueues[i]);
        if (!NT_SUCCESS(st)) return st;
    }

    st = WdfDeviceCreateDeviceInterface(device, &GUID_DEVINTERFACE_GNSS, NULL);
    return st;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath) {
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, GnssDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
