#include <ntddk.h>
#include <wdm.h>
#include <wdf.h>
#include <netadaptercx.h>
#include <net/virtualaddress.h>
#include <net/wifi/exemptionaction.h>
#include <wificx.h>

#include "mt6899_wifi_hw.h"
#include "mt6899_wfdma.h"
#include "mt6899_mcu.h"
#include "mt6899_wdi_tlv.h"

#define MT6899_WIFI_TAG 'iFMW'

//
// Pending WDI Command Item (queued from EvtWifiDeviceSendCommand -> passive WDFWORKITEM)
//
#define MAX_PENDING_WDI_CMDS 32
#define MAX_PRIVACY_EXEMPTIONS 8

typedef struct _WF_PRIVACY_EXEMPTION {
    UINT16 EtherType;   // host byte order, e.g. 0x888E
    UCHAR  Action;      // WDI_EXEMPTION_ACTION_TYPE (0/1/2)
    UCHAR  PacketType;  // WDI_EXEMPTION_PACKET_TYPE
} WF_PRIVACY_EXEMPTION;

typedef struct _WDI_CMD_ITEM {
    WIFIREQUEST  Request;
    UINT16       MsgId;
    UINT16       PortId;
    UINT32       TxId;
} WDI_CMD_ITEM;

//
// Device Context
//
typedef struct _MT6899_WIFI_CTX {
    WDFDEVICE       WdfDevice;
    WDFINTERRUPT    Interrupt0;
    WDFINTERRUPT    Interrupt1;
    NETADAPTER      NetAdapter;
    NETPACKETQUEUE  TxQueue;
    NETPACKETQUEUE  RxQueue;
    BOOLEAN         TxNotifyEnabled;
    BOOLEAN         RxNotifyEnabled;

    WIFI_HW_REGS    Hw;
    WF_WFDMA_CTX    Dma;
    WF_MCU_CTX      Mcu;

    BOOLEAN         HwReady;
    BOOLEAN         RadioSwOn;
    BOOLEAN         PortCreated;
    UINT16          StaPortId;

    // Passive WDI command queue
    KSPIN_LOCK      WdiLock;
    WDI_CMD_ITEM    WdiQueue[MAX_PENDING_WDI_CMDS];
    ULONG           WdiHead;
    ULONG           WdiTail;
    ULONG           WdiCount;
    WDFWORKITEM     WdiWorkItem;

    // Deferred scan-complete indication workitem
    WDFWORKITEM     ScanDoneWorkItem;
    UINT16          ScanPortId;
    UINT32          ScanTxId;

    // Deferred deauth indication workitem (passive IRQL)
    WDFWORKITEM     DeauthWorkItem;
    volatile LONG   PendingDeauthReason;

    // Privacy exemption list (from WDI_SET_PRIVACY_EXEMPTION_LIST)
    WF_PRIVACY_EXEMPTION Exemptions[MAX_PRIVACY_EXEMPTIONS];
    ULONG           ExemptionCount;

    // NetAdapterCx packet/fragment extensions
    NET_EXTENSION   TxVaExt;
    NET_EXTENSION   RxVaExt;
    NET_EXTENSION   TxExemptionExt;
    NET_EXTENSION   RxExemptionExt;
    volatile LONG   RxDot11Seq;
} MT6899_WIFI_CTX, *PMT6899_WIFI_CTX;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MT6899_WIFI_CTX, GetWifiCtx);

//
// NetAdapterCx Queue Contexts
//
typedef struct _WIFI_QUEUE_CTX {
    PMT6899_WIFI_CTX DevCtx;
} WIFI_QUEUE_CTX, *PWIFI_QUEUE_CTX;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(WIFI_QUEUE_CTX, GetQueueCtx);

//
// Forward Declarations
//
extern "C" {
DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD EvtWifiDeviceAdd;
EVT_WDF_DRIVER_UNLOAD EvtWifiDriverUnload;
EVT_WDF_DEVICE_PREPARE_HARDWARE EvtWifiPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE EvtWifiReleaseHardware;
EVT_WDF_DEVICE_D0_ENTRY EvtWifiD0Entry;
EVT_WDF_DEVICE_D0_EXIT EvtWifiD0Exit;
EVT_WDF_INTERRUPT_ISR EvtWifiInterruptIsr;
EVT_WDF_INTERRUPT_DPC EvtWifiInterruptDpc;
EVT_WDF_WORKITEM EvtWdiWorkItem;
EVT_WDF_WORKITEM EvtScanDoneWorkItem;
EVT_WDF_WORKITEM EvtDeauthWorkItem;

EVT_WIFI_DEVICE_SEND_COMMAND EvtWifiSendCommand;
EVT_WIFI_DEVICE_CREATE_ADAPTER EvtWifiCreateAdapter;
EVT_WIFI_DEVICE_CREATE_WIFIDIRECTDEVICE EvtWifiCreateP2pDevice;

EVT_NET_ADAPTER_CREATE_TXQUEUE EvtAdapterCreateTxQueue;
EVT_NET_ADAPTER_CREATE_RXQUEUE EvtAdapterCreateRxQueue;
EVT_NET_ADAPTER_SET_RECEIVE_FILTER EvtAdapterSetReceiveFilter;
EVT_PACKET_QUEUE_ADVANCE EvtTxQueueAdvance;
EVT_PACKET_QUEUE_SET_NOTIFICATION_ENABLED EvtTxQueueSetNotif;
EVT_PACKET_QUEUE_CANCEL EvtTxQueueCancel;
EVT_PACKET_QUEUE_ADVANCE EvtRxQueueAdvance;
EVT_PACKET_QUEUE_SET_NOTIFICATION_ENABLED EvtRxQueueSetNotif;
EVT_PACKET_QUEUE_CANCEL EvtRxQueueCancel;
}

//
// Helper: Emit WDI Indication using a buffer already generated with
// ReservedHeaderLength = sizeof(WDI_MESSAGE_HEADER) by WificxTLVGenParse.lib.
//
static VOID EmitWdiGeneratedIndication(
    _In_ PMT6899_WIFI_CTX Ctx,
    _In_ UINT16 MessageId,
    _In_ UINT16 PortId,
    _In_ UINT32 TxId,
    _In_ NDIS_STATUS Status,
    _In_reads_bytes_(GenLen) PUCHAR GenBuf,
    _In_ ULONG GenLen
) {
    if (!GenBuf || GenLen < sizeof(WDI_MESSAGE_HEADER)) {
        if (GenBuf) FreeGenerated(GenBuf);
        return;
    }

    WDFMEMORY mem = NULL;
    PVOID buf = NULL;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = Ctx->WdfDevice;

    NTSTATUS st = WdfMemoryCreate(&attrs, NonPagedPoolNx, MT6899_WIFI_TAG, GenLen, &mem, &buf);
    if (!NT_SUCCESS(st) || !mem || !buf) {
        WifiLog("ERROR: WdfMemoryCreate failed for ind 0x%04X (%lu B): 0x%08X", MessageId, GenLen, st);
        FreeGenerated(GenBuf);
        return;
    }

    RtlCopyMemory(buf, GenBuf, GenLen);
    FreeGenerated(GenBuf);

    WDI_MESSAGE_HEADER *hdr = (WDI_MESSAGE_HEADER *)buf;
    RtlZeroMemory(hdr, sizeof(*hdr));
    hdr->PortId = PortId;
    hdr->Status = Status;
    hdr->TransactionId = TxId;

    WifiDeviceReceiveIndication(Ctx->WdfDevice, MessageId, mem);
}

//
// Helper: Emit header-only WDI Indication (no TLVs)
//
static VOID EmitWdiHeaderIndication(
    _In_ PMT6899_WIFI_CTX Ctx,
    _In_ UINT16 MessageId,
    _In_ UINT16 PortId,
    _In_ UINT32 TxId,
    _In_ NDIS_STATUS Status
) {
    WDFMEMORY mem = NULL;
    PVOID buf = NULL;
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT(&attrs);
    attrs.ParentObject = Ctx->WdfDevice;

    NTSTATUS st = WdfMemoryCreate(&attrs, NonPagedPoolNx, MT6899_WIFI_TAG, sizeof(WDI_MESSAGE_HEADER), &mem, &buf);
    if (!NT_SUCCESS(st) || !mem || !buf) {
        WifiLog("ERROR: WdfMemoryCreate failed for ind 0x%04X: 0x%08X", MessageId, st);
        return;
    }

    WDI_MESSAGE_HEADER *hdr = (WDI_MESSAGE_HEADER *)buf;
    RtlZeroMemory(hdr, sizeof(*hdr));
    hdr->PortId = PortId;
    hdr->Status = Status;
    hdr->TransactionId = TxId;

    WifiDeviceReceiveIndication(Ctx->WdfDevice, MessageId, mem);
}

//
// MCU Callbacks
//
static VOID OnMcuScanDone(_In_ PVOID Context) {
    PMT6899_WIFI_CTX Ctx = (PMT6899_WIFI_CTX)Context;
    if (Ctx && Ctx->ScanDoneWorkItem) {
        WdfWorkItemEnqueue(Ctx->ScanDoneWorkItem);
    }
}

static UCHAR LookupPrivacyExemption(_In_ PMT6899_WIFI_CTX Ctx, _In_ UINT16 EtherType, _In_ BOOLEAN IsMulticast) {
    ULONG cnt = Ctx->ExemptionCount;
    if (cnt > MAX_PRIVACY_EXEMPTIONS) cnt = MAX_PRIVACY_EXEMPTIONS;
    for (ULONG i = 0; i < cnt; i++) {
        const WF_PRIVACY_EXEMPTION *e = &Ctx->Exemptions[i];
        if (e->EtherType == EtherType) {
            if (e->PacketType == 0 || e->PacketType == 3 ||
                (e->PacketType == 1 && !IsMulticast) ||
                (e->PacketType == 2 && IsMulticast)) {
                return e->Action;
            }
        }
    }
    if (EtherType == 0x888E && !Ctx->Mcu.PairwiseKeyInstalled) {
        return (UCHAR)WDI_EXEMPT_ALWAYS;
    }
    return (UCHAR)WDI_EXEMPT_NO_EXEMPTION;
}

static VOID OnMcuDeauth(_In_ PVOID Context, _In_ UINT16 Reason) {
    PMT6899_WIFI_CTX Ctx = (PMT6899_WIFI_CTX)Context;
    if (!Ctx || !Ctx->DeauthWorkItem) return;
    InterlockedExchange(&Ctx->PendingDeauthReason, (LONG)Reason);
    WdfWorkItemEnqueue(Ctx->DeauthWorkItem);
}

VOID EvtDeauthWorkItem(_In_ WDFWORKITEM WorkItem) {
    PMT6899_WIFI_CTX Ctx = GetWifiCtx(WdfWorkItemGetParentObject(WorkItem));
    if (!Ctx) return;
    UINT16 reason = (UINT16)InterlockedExchange(&Ctx->PendingDeauthReason, 0);
    WifiLog("MCU Deauth received (passive): reason=%u", reason);
    WfMcuDisconnect(&Ctx->Mcu);

    TLV_CONTEXT tlvCtx = { 0, WDI_VERSION_1_1_11 };
    WDI_INDICATION_DISASSOCIATION_PARAMETERS dis;
    RtlCopyMemory(&dis.DisconnectIndicationParameters.MacAddress, Ctx->Mcu.TargetBssid, 6);
    dis.DisconnectIndicationParameters.DisassociationWABIReason = WDI_ASSOC_STATUS_DISASSOCIATE_UNABLE_TO_MAINTAIN;

    ULONG genLen = 0;
    UINT8 *genBuf = NULL;
    NDIS_STATUS nst = GenerateWdiIndicationDisassociation(&dis, sizeof(WDI_MESSAGE_HEADER), &tlvCtx, &genLen, &genBuf);
    if (nst == NDIS_STATUS_SUCCESS && genBuf) {
        EmitWdiGeneratedIndication(Ctx, WDI_INDICATION_DISASSOCIATION, Ctx->StaPortId, WDI_TRANSACTION_ID_UNSOLICIT, NDIS_STATUS_SUCCESS, genBuf, genLen);
    } else {
        WifiLog("ERROR: GenerateWdiIndicationDisassociation failed: 0x%08X", nst);
    }
}

//
// Deferred Scan-Complete WorkItem -> emits real BSS entries + SCAN_COMPLETE to WiFiCx
//
VOID EvtScanDoneWorkItem(_In_ WDFWORKITEM WorkItem) {
    PMT6899_WIFI_CTX Ctx = GetWifiCtx(WdfWorkItemGetParentObject(WorkItem));
    if (!Ctx) return;

    // Final RX drain before reporting BSS entries & diagnostics
    WfMcuPollAllRx(&Ctx->Mcu);

    TLV_CONTEXT tlvCtx = { 0, WDI_VERSION_1_1_11 };
    WifiLog("ScanDone: bss=%lu bcn=%llu evts=%llu (scanDoneEvts=%ld rxEvt=%ld rxData=%ld rxTxd=%ld rxOth=%ld irqs=%lu)",
        Ctx->Mcu.BssCount, Ctx->Mcu.BeaconCount, Ctx->Mcu.EvtCount,
        Ctx->Mcu.ScanDoneEvtCount, Ctx->Mcu.RxEvtTotal, Ctx->Mcu.RxDataTotal,
        Ctx->Mcu.RxTxDoneTotal, Ctx->Mcu.RxOtherTotal, Ctx->Dma.IrqCount);
    if (Ctx->Mcu.RxEvtTotal > 0) {
        CHAR evLine[256] = { 0 };
        ULONG count = (Ctx->Mcu.LastEvtIdx < 16) ? (ULONG)Ctx->Mcu.LastEvtIdx : 16;
        SIZE_T pos = 0;
        for (ULONG ei = 0; ei < count && pos + 16 < sizeof(evLine); ei++) {
            LONG idx = (Ctx->Mcu.LastEvtIdx - (LONG)count + (LONG)ei) & 15;
            CHAR tmp[16];
            if (NT_SUCCESS(RtlStringCbPrintfA(tmp, sizeof(tmp), "%02X/%u ", Ctx->Mcu.LastEvtEids[idx], Ctx->Mcu.LastEvtSeqs[idx]))) {
                SIZE_T tl = strlen(tmp);
                if (pos + tl < sizeof(evLine)) {
                    RtlCopyMemory(evLine + pos, tmp, tl);
                    pos += tl;
                }
            }
        }
        evLine[pos] = '\0';
        WifiLog("  LastEVTs(eid/seq): %s", evLine);
    }
    if (Ctx->Mcu.RxDataTotal > 0) {
        WifiLog("  LastRXD: DW=(%08X %08X %08X %08X) len=%lu hdrOff=%lu fc=0x%04X hdrTran=%u ch=%u s=%02X%02X%02X%02X%02X%02X%02X%02X",
            Ctx->Mcu.LastRxDataDw0, Ctx->Mcu.LastRxDataDw1, Ctx->Mcu.LastRxDataDw2, Ctx->Mcu.LastRxDataDw3,
            Ctx->Mcu.LastRxDataLen, Ctx->Mcu.LastRxDataHdrOff, Ctx->Mcu.LastRxDataFc, Ctx->Mcu.LastRxDataHdrTran, Ctx->Mcu.LastRxDataCh,
            Ctx->Mcu.LastRxDataSample[0], Ctx->Mcu.LastRxDataSample[1], Ctx->Mcu.LastRxDataSample[2], Ctx->Mcu.LastRxDataSample[3],
            Ctx->Mcu.LastRxDataSample[4], Ctx->Mcu.LastRxDataSample[5], Ctx->Mcu.LastRxDataSample[6], Ctx->Mcu.LastRxDataSample[7]);
    }
    WfWfdmaLogScanDiag(&Ctx->Dma, "SCAN_DONE");
    if (Ctx->Mcu.DiagRxIdx > 0 || Ctx->Mcu.DiagTxIdx > 0 || Ctx->Mcu.DiagEapolRxIdx > 0 || Ctx->Mcu.DiagDeauthCount > 0) {
        WfMcuDumpPostConnDiag(&Ctx->Mcu, "SCAN_DONE");
    }

    // Emit each cached BSS entry as WDI_INDICATION_BSS_ENTRY_LIST via official Microsoft TLV generator
    for (ULONG i = 0; i < Ctx->Mcu.BssCount && i < WF_MAX_BSS_CACHE; i++) {
        WF_BSS_CACHE_ENTRY entry;
        KIRQL old;
        KeAcquireSpinLock(&Ctx->Mcu.BssLock, &old);
        entry = Ctx->Mcu.BssCache[i];
        KeReleaseSpinLock(&Ctx->Mcu.BssLock, old);
        if (!entry.Valid) continue;

        WDI_BSS_ENTRY_CONTAINER bss;
        RtlCopyMemory(&bss.BSSID, entry.Bssid, 6);

        // WDI expects 802.11 Beacon / Probe Response frame BODY (starting AFTER 24-byte MAC header)
        if (entry.FrameLen > 24) {
            PUCHAR bodyPtr = entry.Frame + 24;
            UINT32 bodyLen = (UINT32)(entry.FrameLen - 24);
            if (entry.IsProbeResp) {
                bss.Optional.ProbeResponseFrame_IsPresent = 1;
                bss.ProbeResponseFrame.SimpleAssign(bodyPtr, bodyLen);
            } else {
                bss.Optional.BeaconFrame_IsPresent = 1;
                bss.BeaconFrame.SimpleAssign(bodyPtr, bodyLen);
            }
        }

        bss.SignalInfo.RSSI = entry.RssiDbm;
        INT32 lq = (entry.RssiDbm + 100) * 2;
        if (lq < 0) lq = 0;
        if (lq > 100) lq = 100;
        bss.SignalInfo.LinkQuality = (UINT32)lq;

        bss.ChannelInfo.ChannelNumber = entry.Channel;
        bss.ChannelInfo.BandId = (entry.Band == 2) ? WDI_BAND_ID_5000 : WDI_BAND_ID_2400;

        WDI_INDICATION_BSS_ENTRY_LIST_PARAMETERS ind;
        ind.Optional.DeviceDescriptor_IsPresent = 1;
        ind.DeviceDescriptor.SimpleAssign(&bss, 1);

        ULONG genLen = 0;
        UINT8 *genBuf = NULL;
        NDIS_STATUS nst = GenerateWdiIndicationBssEntryList(&ind, sizeof(WDI_MESSAGE_HEADER), &tlvCtx, &genLen, &genBuf);
        if (nst == NDIS_STATUS_SUCCESS && genBuf) {
            EmitWdiGeneratedIndication(Ctx, WDI_INDICATION_BSS_ENTRY_LIST, Ctx->ScanPortId, WDI_TRANSACTION_ID_UNSOLICIT, NDIS_STATUS_SUCCESS, genBuf, genLen);
        } else {
            WifiLog("WARN: GenerateWdiIndicationBssEntryList[%lu] failed: 0x%08X", i, nst);
        }

        CHAR ssidStr[33] = { 0 };
        ULONG sl = (entry.SsidLen > 32) ? 32 : entry.SsidLen;
        if (sl > 0) RtlCopyMemory(ssidStr, entry.Ssid, sl);
        WifiLog("  BSS[%lu]: %02X:%02X:%02X:%02X:%02X:%02X ch=%u band=%u rssi=%d SSID=\"%s\"",
            i,
            entry.Bssid[0], entry.Bssid[1], entry.Bssid[2],
            entry.Bssid[3], entry.Bssid[4], entry.Bssid[5],
            entry.Channel, entry.Band, entry.RssiDbm, ssidStr);
    }

    EmitWdiHeaderIndication(Ctx, WDI_INDICATION_SCAN_COMPLETE, Ctx->ScanPortId, Ctx->ScanTxId, NDIS_STATUS_SUCCESS);
}

//
// WDI Passive Command Worker
//
VOID EvtWdiWorkItem(_In_ WDFWORKITEM WorkItem) {
    PMT6899_WIFI_CTX Ctx = GetWifiCtx(WdfWorkItemGetParentObject(WorkItem));
    if (!Ctx) return;

    while (TRUE) {
        WDI_CMD_ITEM item;
        KIRQL old;
        KeAcquireSpinLock(&Ctx->WdiLock, &old);
        if (Ctx->WdiCount == 0) {
            KeReleaseSpinLock(&Ctx->WdiLock, old);
            break;
        }
        item = Ctx->WdiQueue[Ctx->WdiHead];
        Ctx->WdiHead = (Ctx->WdiHead + 1) % MAX_PENDING_WDI_CMDS;
        Ctx->WdiCount--;
        KeReleaseSpinLock(&Ctx->WdiLock, old);

        UINT inLen = 0, outLen = 0;
        PUCHAR inOut = (PUCHAR)WifiRequestGetInOutBuffer(item.Request, &inLen, &outLen);
        const UCHAR *tlvIn = (inOut && inLen > sizeof(WDI_MESSAGE_HEADER)) ? (inOut + sizeof(WDI_MESSAGE_HEADER)) : NULL;
        ULONG tlvInLen = (inOut && inLen > sizeof(WDI_MESSAGE_HEADER)) ? (inLen - (ULONG)sizeof(WDI_MESSAGE_HEADER)) : 0;

        WifiLog("WDI cmd: msgId=%u port=%u txId=%u in=%u out=%u", item.MsgId, item.PortId, item.TxId, inLen, outLen);

        // Helper macro to ack request header
        UINT bytesWritten = 0;
        if (inOut && outLen >= sizeof(WDI_MESSAGE_HEADER)) {
            WDI_MESSAGE_HEADER *resp = (WDI_MESSAGE_HEADER *)inOut;
            resp->PortId = item.PortId;
            resp->Status = NDIS_STATUS_SUCCESS;
            resp->TransactionId = item.TxId;
            bytesWritten = sizeof(WDI_MESSAGE_HEADER);
        }

        TLV_CONTEXT tlvCtx = { 0, WDI_VERSION_1_1_11 };

        switch (item.MsgId) {
        case WDI_TASK_OPEN:
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            EmitWdiHeaderIndication(Ctx, WDI_INDICATION_OPEN_COMPLETE, item.PortId, item.TxId, NDIS_STATUS_SUCCESS);
            break;

        case WDI_TASK_CLOSE:
            WfMcuDisconnect(&Ctx->Mcu);
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            EmitWdiHeaderIndication(Ctx, WDI_INDICATION_CLOSE_COMPLETE, item.PortId, item.TxId, NDIS_STATUS_SUCCESS);
            break;

        case WDI_TASK_CREATE_PORT: {
            if (tlvIn && tlvInLen > 0) {
                WDI_TASK_CREATE_PORT_PARAMETERS cp;
                if (ParseWdiTaskCreatePortToIhv(tlvInLen, tlvIn, &tlvCtx, &cp) == NDIS_STATUS_SUCCESS) {
                    WifiLog("CREATE_PORT opModeMask=0x%X ndisPort=%u", cp.CreatePortParameters.OpModeMask, cp.CreatePortParameters.NdisPortNumber);
                    CleanupParsedWdiTaskCreatePortToIhv(&cp);
                }
            }
            Ctx->StaPortId = item.PortId;
            Ctx->PortCreated = TRUE;
            (VOID)WfMcuSetDevInfoActive(&Ctx->Mcu, TRUE);
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);

            WDI_INDICATION_CREATE_PORT_COMPLETE_PARAMETERS ind;
            RtlCopyMemory(&ind.PortAttributes.MacAddress, Ctx->Mcu.MacAddr, 6);
            ind.PortAttributes.PortNumber = item.PortId;

            ULONG genLen = 0;
            UINT8 *genBuf = NULL;
            NDIS_STATUS nst = GenerateWdiIndicationCreatePortComplete(&ind, sizeof(WDI_MESSAGE_HEADER), &tlvCtx, &genLen, &genBuf);
            if (nst == NDIS_STATUS_SUCCESS && genBuf) {
                EmitWdiGeneratedIndication(Ctx, WDI_INDICATION_CREATE_PORT_COMPLETE, item.PortId, item.TxId, NDIS_STATUS_SUCCESS, genBuf, genLen);
            } else {
                WifiLog("ERROR: GenerateWdiIndicationCreatePortComplete failed: 0x%08X", nst);
                EmitWdiHeaderIndication(Ctx, WDI_INDICATION_CREATE_PORT_COMPLETE, item.PortId, item.TxId, NDIS_STATUS_FAILURE);
            }
            break;
        }

        case WDI_TASK_DELETE_PORT:
            Ctx->PortCreated = FALSE;
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            EmitWdiHeaderIndication(Ctx, WDI_INDICATION_DELETE_PORT_COMPLETE, item.PortId, item.TxId, NDIS_STATUS_SUCCESS);
            break;

        case WDI_TASK_SET_RADIO_STATE: {
            Ctx->RadioSwOn = TRUE;
            if (tlvIn && tlvInLen > 0) {
                WDI_SET_RADIO_STATE_PARAMETERS rsp;
                if (ParseWdiTaskSetRadioStateToIhv(tlvInLen, tlvIn, &tlvCtx, &rsp) == NDIS_STATUS_SUCCESS) {
                    Ctx->RadioSwOn = (rsp.SoftwareRadioState != 0);
                    CleanupParsedWdiTaskSetRadioStateToIhv(&rsp);
                }
            }
            WifiLog("SET_RADIO_STATE sw=%u", Ctx->RadioSwOn ? 1 : 0);
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            EmitWdiHeaderIndication(Ctx, WDI_INDICATION_SET_RADIO_STATE_COMPLETE, item.PortId, item.TxId, NDIS_STATUS_SUCCESS);

            WDI_INDICATION_RADIO_STATUS_PARAMETERS rstat;
            rstat.RadioState.HardwareState = TRUE;
            rstat.RadioState.SoftwareState = Ctx->RadioSwOn;
            ULONG genLen = 0;
            UINT8 *genBuf = NULL;
            NDIS_STATUS nst = GenerateWdiIndicationRadioStatus(&rstat, sizeof(WDI_MESSAGE_HEADER), &tlvCtx, &genLen, &genBuf);
            if (nst == NDIS_STATUS_SUCCESS && genBuf) {
                EmitWdiGeneratedIndication(Ctx, WDI_INDICATION_RADIO_STATUS, WDI_PORT_ID_ADAPTER, WDI_TRANSACTION_ID_UNSOLICIT, NDIS_STATUS_SUCCESS, genBuf, genLen);
            }
            break;
        }

        case WDI_TASK_SET_READY_TO_RECEIVE_INDICATIONS:
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            EmitWdiHeaderIndication(Ctx, WDI_INDICATION_SET_READY_TO_RECEIVE_INDICATIONS_COMPLETE, item.PortId, item.TxId, NDIS_STATUS_SUCCESS);
            break;

        case WDI_TASK_SCAN: {
            Ctx->ScanPortId = item.PortId;
            Ctx->ScanTxId = item.TxId;
            UCHAR reqSsid[32] = { 0 };
            UCHAR reqSsidLen = 0;
            if (tlvIn && tlvInLen > 0) {
                WDI_SCAN_PARAMETERS sp;
                if (ParseWdiTaskScanToIhv(tlvInLen, tlvIn, &tlvCtx, &sp) == NDIS_STATUS_SUCCESS) {
                    if (sp.SSIDList.ElementCount > 0 && sp.SSIDList.pElements[0].ElementCount > 0 && sp.SSIDList.pElements[0].ElementCount <= 32) {
                        reqSsidLen = (UCHAR)sp.SSIDList.pElements[0].ElementCount;
                        RtlCopyMemory(reqSsid, sp.SSIDList.pElements[0].pElements, reqSsidLen);
                    }
                    CleanupParsedWdiTaskScanToIhv(&sp);
                }
            }
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);

            NTSTATUS scSt = WfMcuStartScan(&Ctx->Mcu, (reqSsidLen > 0) ? reqSsid : NULL, reqSsidLen);
            if (!NT_SUCCESS(scSt)) {
                EmitWdiHeaderIndication(Ctx, WDI_INDICATION_SCAN_COMPLETE, item.PortId, item.TxId, NDIS_STATUS_FAILURE);
            } else {
                // Actively poll RX rings every 20 ms (up to 7000 ms for 38-channel scan incl. DFS)
                for (int w = 0; w < 350; w++) {
                    WfMcuPollAllRx(&Ctx->Mcu);
                    if (InterlockedCompareExchange(&Ctx->Mcu.ScanInProgress, 0, 0) == 0) {
                        break;
                    }
                    MtkDelayMs(20);
                }
                if (InterlockedCompareExchange(&Ctx->Mcu.ScanInProgress, 0, 1) == 1) {
                    OnMcuScanDone(Ctx);
                }
            }
            break;
        }

        case WDI_TASK_CONNECT: {
            UCHAR bssid[6] = { 0 };
            UCHAR ssid[32] = { 0 };
            UCHAR ssidLen = 0;
            UCHAR ch = 1;
            WDI_AUTH_ALGORITHM chosenAuth = WDI_AUTH_ALGO_80211_OPEN;
            WDI_CIPHER_ALGORITHM chosenUcast = WDI_CIPHER_ALGO_NONE;
            WDI_CIPHER_ALGORITHM chosenMcast = WDI_CIPHER_ALGO_NONE;
            WDI_CIPHER_ALGORITHM osUcast[8] = {};
            UINT32 osUcastCnt = 0;
            WDI_CIPHER_ALGORITHM osMcast[8] = {};
            UINT32 osMcastCnt = 0;
            WDI_AUTH_ALGORITHM osAuth[8] = {};
            UINT32 osAuthCnt = 0;

            if (tlvIn && tlvInLen > 0) {
                WDI_TASK_CONNECT_PARAMETERS cp;
                NDIS_STATUS pst = ParseWdiTaskConnectToIhv(tlvInLen, tlvIn, &tlvCtx, &cp);
                if (pst == NDIS_STATUS_SUCCESS) {
                    if (cp.ConnectParameters.SSIDList.ElementCount > 0 &&
                        cp.ConnectParameters.SSIDList.pElements[0].ElementCount > 0 &&
                        cp.ConnectParameters.SSIDList.pElements[0].ElementCount <= 32) {
                        ssidLen = (UCHAR)cp.ConnectParameters.SSIDList.pElements[0].ElementCount;
                        RtlCopyMemory(ssid, cp.ConnectParameters.SSIDList.pElements[0].pElements, ssidLen);
                    }
                    if (cp.PreferredBSSEntryList.ElementCount > 0) {
                        const WDI_CONNECT_BSS_ENTRY_CONTAINER *be = &cp.PreferredBSSEntryList.pElements[0];
                        RtlCopyMemory(bssid, &be->BSSID, 6);
                        if (be->ChannelInfo.ChannelNumber > 0) {
                            ch = (UCHAR)be->ChannelInfo.ChannelNumber;
                        }
                    }
                    if (cp.ConnectParameters.AuthenticationAlgorithms.ElementCount > 0) {
                        chosenAuth = cp.ConnectParameters.AuthenticationAlgorithms.pElements[0];
                        for (UINT32 ai = 0; ai < cp.ConnectParameters.AuthenticationAlgorithms.ElementCount; ai++) {
                            WDI_AUTH_ALGORITHM a = cp.ConnectParameters.AuthenticationAlgorithms.pElements[ai];
                            if (osAuthCnt < 8) osAuth[osAuthCnt++] = a;
                            if (a == WDI_AUTH_ALGO_RSNA_PSK || a == WDI_AUTH_ALGO_RSNA) {
                                chosenAuth = a;
                                break;
                            }
                        }
                    }
                    if (cp.ConnectParameters.UnicastCipherAlgorithms.ElementCount > 0) {
                        chosenUcast = cp.ConnectParameters.UnicastCipherAlgorithms.pElements[0];
                        for (UINT32 ci = 0; ci < cp.ConnectParameters.UnicastCipherAlgorithms.ElementCount; ci++) {
                            WDI_CIPHER_ALGORITHM c = cp.ConnectParameters.UnicastCipherAlgorithms.pElements[ci];
                            if (osUcastCnt < 8) osUcast[osUcastCnt++] = c;
                            if (c == WDI_CIPHER_ALGO_CCMP) {
                                chosenUcast = WDI_CIPHER_ALGO_CCMP;
                            }
                        }
                    }
                    if (cp.ConnectParameters.MulticastCipherAlgorithms.ElementCount > 0) {
                        chosenMcast = cp.ConnectParameters.MulticastCipherAlgorithms.pElements[0];
                        for (UINT32 mi = 0; mi < cp.ConnectParameters.MulticastCipherAlgorithms.ElementCount; mi++) {
                            if (osMcastCnt < 8) osMcast[osMcastCnt++] = cp.ConnectParameters.MulticastCipherAlgorithms.pElements[mi];
                        }
                    }
                    CleanupParsedWdiTaskConnectToIhv(&cp);
                } else {
                    WifiLog("WARN: ParseWdiTaskConnectToIhv failed: 0x%08X", pst);
                }
            }
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);

            // Match channel/BSSID/SSID and inspect AP's actual Beacon/ProbeResp RSN/WPA IEs
            BOOLEAN apHasRsn = FALSE;
            UCHAR apGroupOui = 0;
            UCHAR apPairs[4] = { 0 };
            ULONG apPairCnt = 0;
            UCHAR apAkms[4] = { 0 };
            ULONG apAkmCnt = 0;
            UINT16 apRsnCap = 0;
            UINT16 apCap = 0;
            UCHAR apRsnRaw[64] = { 0 };
            ULONG apRsnRawLen = 0;
            UCHAR apWpaRaw[64] = { 0 };
            ULONG apWpaRawLen = 0;

            for (ULONG i = 0; i < Ctx->Mcu.BssCount; i++) {
                if (Ctx->Mcu.BssCache[i].Valid &&
                    ((bssid[0] | bssid[1] | bssid[2]) != 0
                        ? RtlCompareMemory(Ctx->Mcu.BssCache[i].Bssid, bssid, 6) == 6
                        : (ssidLen > 0 && Ctx->Mcu.BssCache[i].SsidLen == ssidLen &&
                           RtlCompareMemory(Ctx->Mcu.BssCache[i].Ssid, ssid, ssidLen) == ssidLen))) {
                    RtlCopyMemory(bssid, Ctx->Mcu.BssCache[i].Bssid, 6);
                    ch = Ctx->Mcu.BssCache[i].Channel;
                    apCap = Ctx->Mcu.BssCache[i].Capability;
                    if (ssidLen == 0) {
                        ssidLen = Ctx->Mcu.BssCache[i].SsidLen;
                        RtlCopyMemory(ssid, Ctx->Mcu.BssCache[i].Ssid, ssidLen);
                    }
                    const UCHAR *frm = Ctx->Mcu.BssCache[i].Frame;
                    ULONG flen = Ctx->Mcu.BssCache[i].FrameLen;
                    ULONG iePos = 36;
                    while (iePos + 2 <= flen) {
                        UCHAR eid = frm[iePos];
                        UCHAR elen = frm[iePos + 1];
                        if (iePos + 2 + elen > flen) break;
                        const UCHAR *eval = frm + iePos + 2;
                        if (eid == 0x30 && elen >= 6) {
                            apHasRsn = TRUE;
                            apRsnRawLen = (elen + 2 <= sizeof(apRsnRaw)) ? (elen + 2) : sizeof(apRsnRaw);
                            RtlCopyMemory(apRsnRaw, frm + iePos, apRsnRawLen);
                            if (eval[2] == 0x00 && eval[3] == 0x0F && eval[4] == 0xAC) {
                                apGroupOui = eval[5];
                            }
                            ULONG rOff = 6;
                            if (rOff + 2 <= elen) {
                                UINT16 pCnt = (UINT16)(eval[rOff] | (eval[rOff + 1] << 8));
                                rOff += 2;
                                for (UINT16 pi = 0; pi < pCnt && rOff + 4 <= elen; pi++, rOff += 4) {
                                    if (eval[rOff] == 0x00 && eval[rOff + 1] == 0x0F && eval[rOff + 2] == 0xAC && apPairCnt < 4) {
                                        apPairs[apPairCnt++] = eval[rOff + 3];
                                    }
                                }
                            }
                            if (rOff + 2 <= elen) {
                                UINT16 aCnt = (UINT16)(eval[rOff] | (eval[rOff + 1] << 8));
                                rOff += 2;
                                for (UINT16 ai = 0; ai < aCnt && rOff + 4 <= elen; ai++, rOff += 4) {
                                    if (eval[rOff] == 0x00 && eval[rOff + 1] == 0x0F && eval[rOff + 2] == 0xAC && apAkmCnt < 4) {
                                        apAkms[apAkmCnt++] = eval[rOff + 3];
                                    }
                                }
                            }
                            if (rOff + 2 <= elen) {
                                apRsnCap = (UINT16)(eval[rOff] | (eval[rOff + 1] << 8));
                            }
                        } else if (eid == 0xDD && elen >= 4 &&
                                   eval[0] == 0x00 && eval[1] == 0x50 && eval[2] == 0xF2 && eval[3] == 0x01) {
                            apWpaRawLen = (elen + 2 <= sizeof(apWpaRaw)) ? (elen + 2) : sizeof(apWpaRaw);
                            RtlCopyMemory(apWpaRaw, frm + iePos, apWpaRawLen);
                        }
                        iePos += 2 + elen;
                    }
                    break;
                }
            }

            WifiLog("CONNECT_OS_LISTS: cap=0x%04X authCnt=%u(%u,%u) ucastCnt=%u(%u,%u) mcastCnt=%u(%u,%u)",
                apCap, osAuthCnt, osAuthCnt > 0 ? (UINT)osAuth[0] : 0, osAuthCnt > 1 ? (UINT)osAuth[1] : 0,
                osUcastCnt, osUcastCnt > 0 ? (UINT)osUcast[0] : 0, osUcastCnt > 1 ? (UINT)osUcast[1] : 0,
                osMcastCnt, osMcastCnt > 0 ? (UINT)osMcast[0] : 0, osMcastCnt > 1 ? (UINT)osMcast[1] : 0);
            if (apRsnRawLen > 0) {
                WifiLogHex("AP_RSN_IE", apRsnRaw, apRsnRawLen);
                WifiLog("AP_RSN_PARSED: grp=%u pairs=%lu(%u,%u) akms=%lu(%u,%u) rsnCap=0x%04X",
                    apGroupOui, apPairCnt, apPairCnt > 0 ? apPairs[0] : 0, apPairCnt > 1 ? apPairs[1] : 0,
                    apAkmCnt, apAkmCnt > 0 ? apAkms[0] : 0, apAkmCnt > 1 ? apAkms[1] : 0, apRsnCap);
            }
            if (apWpaRawLen > 0) {
                WifiLogHex("AP_WPA_IE", apWpaRaw, apWpaRawLen);
            }

            UCHAR rsnIe[22];
            ULONG rsnIeLen = 0;
            if (chosenAuth == WDI_AUTH_ALGO_RSNA_PSK || chosenAuth == WDI_AUTH_ALGO_RSNA || chosenAuth == WDI_AUTH_ALGO_WPA_PSK) {
                if (chosenUcast == WDI_CIPHER_ALGO_NONE) chosenUcast = WDI_CIPHER_ALGO_CCMP;
                if (chosenMcast == WDI_CIPHER_ALGO_NONE) chosenMcast = chosenUcast;
                if (apHasRsn && apGroupOui != 0) {
                    WDI_CIPHER_ALGORITHM apGrpWdi = chosenMcast;
                    switch (apGroupOui) {
                    case 2:  apGrpWdi = WDI_CIPHER_ALGO_TKIP; break;
                    case 4:  apGrpWdi = WDI_CIPHER_ALGO_CCMP; break;
                    case 8:  apGrpWdi = WDI_CIPHER_ALGO_GCMP; break;
                    case 9:  apGrpWdi = WDI_CIPHER_ALGO_GCMP_256; break;
                    case 10: apGrpWdi = WDI_CIPHER_ALGO_CCMP_256; break;
                    default: break;
                    }
                    chosenMcast = apGrpWdi;
                }
                if (apHasRsn && apPairCnt > 0) {
                    BOOLEAN apHasCcmp = FALSE;
                    BOOLEAN apHasTkip = FALSE;
                    for (ULONG pi = 0; pi < apPairCnt; pi++) {
                        if (apPairs[pi] == 4) apHasCcmp = TRUE;
                        if (apPairs[pi] == 2) apHasTkip = TRUE;
                    }
                    BOOLEAN osHasCcmp = FALSE;
                    for (UINT32 ci = 0; ci < osUcastCnt; ci++) {
                        if (osUcast[ci] == WDI_CIPHER_ALGO_CCMP) osHasCcmp = TRUE;
                    }
                    if (apHasCcmp && (osHasCcmp || osUcastCnt == 0)) {
                        chosenUcast = WDI_CIPHER_ALGO_CCMP;
                    } else if (!apHasCcmp && apHasTkip) {
                        chosenUcast = WDI_CIPHER_ALGO_TKIP;
                    }
                }
                rsnIeLen = BuildWpa2RsnIe(rsnIe, chosenMcast, chosenUcast, chosenAuth);
                WifiLogHex("REQ_RSN_IE", rsnIe, rsnIeLen);
            }
            WifiLog("CONNECT req: %02X:%02X:%02X:%02X:%02X:%02X ch=%u auth=%u ucast=%u mcast=%u rsnLen=%lu",
                bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5],
                ch, (UINT)chosenAuth, (UINT)chosenUcast, (UINT)chosenMcast, rsnIeLen);

            NTSTATUS cSt = WfMcuConnectOpenOrWpa(&Ctx->Mcu, bssid, ch, ssid, ssidLen, (rsnIeLen > 0) ? rsnIe : NULL, rsnIeLen);
            NDIS_STATUS ndisSt = NT_SUCCESS(cSt) ? NDIS_STATUS_SUCCESS : NDIS_STATUS_FAILURE;

            if (NT_SUCCESS(cSt)) {
                WDI_ASSOCIATION_RESULT_CONTAINER arc;
                RtlCopyMemory(&arc.BSSID, bssid, 6);
                arc.AssociationResultParameters.AssociationStatus = WDI_ASSOC_STATUS_SUCCESS;
                arc.AssociationResultParameters.StatusCode = 0;
                arc.AssociationResultParameters.ReAssociation = FALSE;
                arc.AssociationResultParameters.AuthAlgorithm = chosenAuth;
                arc.AssociationResultParameters.UnicastCipherAlgorithm = chosenUcast;
                arc.AssociationResultParameters.MulticastDataCipherAlgorithm = chosenMcast;
                arc.AssociationResultParameters.MulticastMgmtCipherAlgorithm = WDI_CIPHER_ALGO_NONE;
                arc.AssociationResultParameters.FourAddressSupported = FALSE;
                arc.AssociationResultParameters.PortAuthorized = (chosenAuth == WDI_AUTH_ALGO_80211_OPEN) ? TRUE : FALSE;
                arc.AssociationResultParameters.WMMQoSEnabled = TRUE;
                arc.AssociationResultParameters.DSInfo = WDI_DS_CHANGED;
                arc.AssociationResultParameters.AssociationComebackTime = 0;
                arc.AssociationResultParameters.BandID = (ch > 14) ? WDI_BAND_ID_5000 : WDI_BAND_ID_2400;
                arc.AssociationResultParameters.IHVAssociationStatus = 0;
                arc.AssociationResultParameters.DisableDataPathOffloadsScenario = WDI_DISABLE_DATA_PATH_OFFLOADS_SCENARIO_NONE;

                // Mandatory ActivePhyTypeList for WDI_VERSION_1_1_12
                WDI_PHY_TYPE activePhy = Ctx->Mcu.ApCap.HasVht
                    ? WDI_PHY_TYPE_VHT
                    : (Ctx->Mcu.ApCap.HasHt ? WDI_PHY_TYPE_HT : ((ch > 14) ? WDI_PHY_TYPE_OFDM : WDI_PHY_TYPE_ERP));
                arc.ActivePhyTypeList.SimpleAssign(&activePhy, 1);

                // Pass Assoc Req / Assoc Resp bodies (after 24-byte 802.11 MAC header) for 4-way handshake
                if (Ctx->Mcu.LastAssocReqLen > 24) {
                    arc.Optional.AssociationRequestFrame_IsPresent = 1;
                    arc.AssociationRequestFrame.SimpleAssign(Ctx->Mcu.LastAssocReq + 24, (UINT32)(Ctx->Mcu.LastAssocReqLen - 24));
                }
                if (Ctx->Mcu.LastAssocRespLen > 24) {
                    arc.Optional.AssociationResponseFrame_IsPresent = 1;
                    arc.AssociationResponseFrame.SimpleAssign(Ctx->Mcu.LastAssocResp + 24, (UINT32)(Ctx->Mcu.LastAssocRespLen - 24));
                }

                WDI_INDICATION_ASSOCIATION_RESULT_LIST arl;
                arl.AssociationResults.SimpleAssign(&arc, 1);
                ULONG genLen = 0;
                UINT8 *genBuf = NULL;
                NDIS_STATUS nst = GenerateWdiIndicationAssociationResult(&arl, sizeof(WDI_MESSAGE_HEADER), &tlvCtx, &genLen, &genBuf);
                if (nst == NDIS_STATUS_SUCCESS && genBuf) {
                    EmitWdiGeneratedIndication(Ctx, WDI_INDICATION_ASSOCIATION_RESULT, item.PortId, WDI_TRANSACTION_ID_UNSOLICIT, NDIS_STATUS_SUCCESS, genBuf, genLen);
                } else {
                    WifiLog("ERROR: GenerateWdiIndicationAssociationResult failed: 0x%08X", nst);
                }

                WDI_INDICATION_LINK_STATE_CHANGE_PARAMETERS lsc;
                RtlCopyMemory(&lsc.LinkStateChangeParameters.PeerMACAddress, bssid, 6);
                UINT32 speedKbps = (Ctx->Mcu.ApCap.LinkSpeedKbps > 0)
                    ? Ctx->Mcu.ApCap.LinkSpeedKbps
                    : ((ch > 14) ? 400000U : 144400U);
                lsc.LinkStateChangeParameters.TxLinkSpeed = speedKbps;
                lsc.LinkStateChangeParameters.RxLinkSpeed = speedKbps;
                lsc.LinkStateChangeParameters.LinkQuality = 80;
                ULONG lscLen = 0;
                UINT8 *lscBuf = NULL;
                NDIS_STATUS lscSt = GenerateWdiIndicationLinkStateChangeFromIhv(&lsc, sizeof(WDI_MESSAGE_HEADER), &tlvCtx, &lscLen, &lscBuf);
                if (lscSt == NDIS_STATUS_SUCCESS && lscBuf) {
                    EmitWdiGeneratedIndication(Ctx, WDI_INDICATION_LINK_STATE_CHANGE, item.PortId, WDI_TRANSACTION_ID_UNSOLICIT, NDIS_STATUS_SUCCESS, lscBuf, lscLen);
                } else {
                    WifiLog("WARN: GenerateWdiIndicationLinkStateChangeFromIhv failed: 0x%08X", lscSt);
                }

                if (Ctx->RxQueue && Ctx->RxNotifyEnabled && Ctx->Mcu.RxCount > 0) {
                    NetRxQueueNotifyMoreReceivedPacketsAvailable(Ctx->RxQueue);
                }
            }
            EmitWdiHeaderIndication(Ctx, WDI_INDICATION_CONNECT_COMPLETE, item.PortId, item.TxId, ndisSt);
            break;
        }

        case WDI_SET_PRIVACY_EXEMPTION_LIST: {
            ULONG cnt = 0;
            if (tlvIn && tlvInLen > 0) {
                WDI_SET_PRIVACY_EXEMPTION_LIST_PARAMETERS p;
                NDIS_STATUS pst = ParseWdiSetPrivacyExemptionListToIhv(tlvInLen, tlvIn, &tlvCtx, &p);
                if (pst == NDIS_STATUS_SUCCESS) {
                    if (p.Optional.PrivacyExemptionEntry_IsPresent) {
                        for (UINT32 ei = 0; ei < p.PrivacyExemptionEntry.ElementCount && cnt < MAX_PRIVACY_EXEMPTIONS; ei++) {
                            const WDI_PRIVACY_EXEMPTION_LIST_CONTAINER *e = &p.PrivacyExemptionEntry.pElements[ei];
                            Ctx->Exemptions[cnt].EtherType = RtlUshortByteSwap(e->EtherType);
                            Ctx->Exemptions[cnt].Action = (UCHAR)e->ExemptionActionType;
                            Ctx->Exemptions[cnt].PacketType = (UCHAR)e->ExemptionPacketType;
                            WifiLog("PRIVACY_EXEMPTION[%lu]: eth=0x%04X action=%u pktType=%u",
                                cnt, Ctx->Exemptions[cnt].EtherType, Ctx->Exemptions[cnt].Action, Ctx->Exemptions[cnt].PacketType);
                            cnt++;
                        }
                    }
                    CleanupParsedWdiSetPrivacyExemptionListToIhv(&p);
                } else {
                    WifiLog("WARN: ParseWdiSetPrivacyExemptionListToIhv failed: 0x%08X", pst);
                }
            }
            Ctx->ExemptionCount = cnt;
            WifiLog("PRIVACY_EXEMPTION_LIST updated: count=%lu", cnt);
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            break;
        }

        case WDI_SET_ADD_CIPHER_KEYS: {
            WfMcuDumpPostConnDiag(&Ctx->Mcu, "ADD_KEY");
            if (tlvIn && tlvInLen > 0) {
                WDI_SET_ADD_CIPHER_KEYS_PARAMETERS kp;
                NDIS_STATUS pst = ParseWdiSetAddCipherKeysToIhv(tlvInLen, tlvIn, &tlvCtx, &kp);
                if (pst == NDIS_STATUS_SUCCESS) {
                    for (UINT32 ki = 0; ki < kp.SetCipherKey.ElementCount; ki++) {
                        const WDI_SET_ADD_CIPHER_KEYS_CONTAINER *k = &kp.SetCipherKey.pElements[ki];
                        BOOLEAN isPairwise = (k->CipherKeyTypeInfo.KeyType == WDI_CIPHER_KEY_TYPE_PAIRWISE_KEY) ||
                            (k->CipherKeyTypeInfo.KeyType == WDI_CIPHER_KEY_TYPE_NONE &&
                             k->Optional.PeerMacAddress_IsPresent &&
                             ((k->PeerMacAddress.Address[0] & 1) == 0));
                        UCHAR peer[6];
                        if (k->Optional.PeerMacAddress_IsPresent) {
                            RtlCopyMemory(peer, &k->PeerMacAddress, 6);
                        } else {
                            RtlCopyMemory(peer, Ctx->Mcu.TargetBssid, 6);
                        }
                        UINT8 keyId = k->Optional.CipherKeyID_IsPresent ? (UINT8)k->CipherKeyID.CipherKeyID : 0;
                        const UCHAR *rsc = k->Optional.ReceiveSequenceCount_IsPresent ? k->ReceiveSequenceCount.ReceiveSequenceCount : NULL;
                        ULONG rscLen = rsc ? 6 : 0;

                        const UCHAR *keyBytes = NULL;
                        ULONG keyLen = 0;
                        UCHAR tkipBuf[32] = { 0 };
                        if (k->Optional.CCMPKey_IsPresent && k->CCMPKey.ElementCount > 0) {
                            keyBytes = k->CCMPKey.pElements;
                            keyLen = k->CCMPKey.ElementCount;
                        } else if (k->Optional.GCMPKey_IsPresent && k->GCMPKey.ElementCount > 0) {
                            keyBytes = k->GCMPKey.pElements;
                            keyLen = k->GCMPKey.ElementCount;
                        } else if (k->Optional.GCMP_256Key_IsPresent && k->GCMP_256Key.ElementCount > 0) {
                            keyBytes = k->GCMP_256Key.pElements;
                            keyLen = k->GCMP_256Key.ElementCount;
                        } else if (k->Optional.TKIPInfo_IsPresent && k->TKIPInfo.TKIPKey.ElementCount > 0) {
                            ULONG kl = (k->TKIPInfo.TKIPKey.ElementCount > 16) ? 16 : k->TKIPInfo.TKIPKey.ElementCount;
                            RtlCopyMemory(tkipBuf, k->TKIPInfo.TKIPKey.pElements, kl);
                            if (k->TKIPInfo.TKIPMIC.ElementCount > 0) {
                                ULONG ml = (k->TKIPInfo.TKIPMIC.ElementCount > 16) ? 16 : k->TKIPInfo.TKIPMIC.ElementCount;
                                RtlCopyMemory(tkipBuf + 16, k->TKIPInfo.TKIPMIC.pElements, ml);
                                keyLen = 16 + ml;
                            } else {
                                keyLen = kl;
                            }
                            keyBytes = tkipBuf;
                        } else if (k->Optional.BIPKey_IsPresent && k->BIPKey.ElementCount > 0) {
                            keyBytes = k->BIPKey.pElements;
                            keyLen = k->BIPKey.ElementCount;
                        } else if (k->Optional.WEPKey_IsPresent && k->WEPKey.ElementCount > 0) {
                            keyBytes = k->WEPKey.pElements;
                            keyLen = k->WEPKey.ElementCount;
                        }

                        (VOID)WfMcuAddRemoveKey(&Ctx->Mcu, TRUE, isPairwise, peer,
                            (ULONG)k->CipherKeyTypeInfo.CipherAlgorithm, keyId, keyBytes, keyLen, rsc, rscLen);
                    }
                    CleanupParsedWdiSetAddCipherKeysToIhv(&kp);
                } else {
                    WifiLog("WARN: ParseWdiSetAddCipherKeysToIhv failed: 0x%08X", pst);
                }
            }
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            break;
        }

        case WDI_SET_DELETE_CIPHER_KEYS: {
            if (tlvIn && tlvInLen > 0) {
                WDI_SET_DELETE_CIPHER_KEYS_PARAMETERS kp;
                if (ParseWdiSetDeleteCipherKeysToIhv(tlvInLen, tlvIn, &tlvCtx, &kp) == NDIS_STATUS_SUCCESS) {
                    for (UINT32 ki = 0; ki < kp.CipherKeyInfo.ElementCount; ki++) {
                        const WDI_SET_DELETE_CIPHER_KEYS_CONTAINER *k = &kp.CipherKeyInfo.pElements[ki];
                        BOOLEAN isPairwise = (k->CipherKeyTypeInfo.KeyType == WDI_CIPHER_KEY_TYPE_PAIRWISE_KEY) ||
                            (k->CipherKeyTypeInfo.KeyType == WDI_CIPHER_KEY_TYPE_NONE &&
                             k->Optional.PeerMacAddress_IsPresent &&
                             ((k->PeerMacAddress.Address[0] & 1) == 0));
                        UCHAR peer[6];
                        if (k->Optional.PeerMacAddress_IsPresent) {
                            RtlCopyMemory(peer, &k->PeerMacAddress, 6);
                        } else {
                            RtlCopyMemory(peer, Ctx->Mcu.TargetBssid, 6);
                        }
                        UINT8 keyId = k->Optional.CipherKeyID_IsPresent ? (UINT8)k->CipherKeyID.CipherKeyID : 0;
                        (VOID)WfMcuAddRemoveKey(&Ctx->Mcu, FALSE, isPairwise, peer,
                            (ULONG)k->CipherKeyTypeInfo.CipherAlgorithm, keyId, NULL, 0, NULL, 0);
                    }
                    CleanupParsedWdiSetDeleteCipherKeysToIhv(&kp);
                }
            }
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            break;
        }

        case WDI_SET_DEFAULT_KEY_ID: {
            if (tlvIn && tlvInLen > 0) {
                WDI_SET_DEFAULT_KEY_ID_PARAMETERS dk;
                if (ParseWdiSetDefaultKeyIdToIhv(tlvInLen, tlvIn, &tlvCtx, &dk) == NDIS_STATUS_SUCCESS) {
                    (VOID)WfMcuSetDefaultKeyId(&Ctx->Mcu, (UINT8)dk.DefaultKeyIdParameters.KeyID);
                    CleanupParsedWdiSetDefaultKeyIdToIhv(&dk);
                }
            }
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            break;
        }

        case WDI_TASK_DISCONNECT:
            WfMcuDumpPostConnDiag(&Ctx->Mcu, "PRE_DISCONN");
            WfMcuDisconnect(&Ctx->Mcu);
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            EmitWdiHeaderIndication(Ctx, WDI_INDICATION_DISCONNECT_COMPLETE, item.PortId, item.TxId, NDIS_STATUS_SUCCESS);
            break;

        case WDI_TASK_DOT11_RESET:
            if (Ctx->Mcu.DiagRxIdx > 0 || Ctx->Mcu.DiagTxIdx > 0 || Ctx->Mcu.DiagEapolRxIdx > 0 || Ctx->Mcu.DiagDeauthCount > 0) {
                WfMcuDumpPostConnDiag(&Ctx->Mcu, "PRE_RESET");
            }
            WfMcuDisconnect(&Ctx->Mcu);
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            EmitWdiHeaderIndication(Ctx, WDI_INDICATION_DOT11_RESET_COMPLETE, item.PortId, item.TxId, NDIS_STATUS_SUCCESS);
            break;

        default:
            // Complete SET/GET commands cleanly so WiFiCx state machine never hangs
            WifiRequestComplete(item.Request, STATUS_SUCCESS, bytesWritten);
            break;
        }
    }
}

//
// WiFiCx Callbacks
//
VOID EvtWifiSendCommand(_In_ WDFDEVICE Device, _In_ WIFIREQUEST SendRequest) {
    PMT6899_WIFI_CTX Ctx = GetWifiCtx(Device);
    UINT inLen = 0, outLen = 0;
    PWDI_MESSAGE_HEADER hdr = (PWDI_MESSAGE_HEADER)WifiRequestGetInOutBuffer(SendRequest, &inLen, &outLen);
    UINT16 msgId = WifiRequestGetMessageId(SendRequest);

    WDI_CMD_ITEM item;
    item.Request = SendRequest;
    item.MsgId = msgId;
    item.PortId = hdr ? hdr->PortId : WDI_PORT_ID_ADAPTER;
    item.TxId = hdr ? hdr->TransactionId : 0;

    KIRQL old;
    KeAcquireSpinLock(&Ctx->WdiLock, &old);
    if (Ctx->WdiCount < MAX_PENDING_WDI_CMDS) {
        Ctx->WdiQueue[Ctx->WdiTail] = item;
        Ctx->WdiTail = (Ctx->WdiTail + 1) % MAX_PENDING_WDI_CMDS;
        Ctx->WdiCount++;
        KeReleaseSpinLock(&Ctx->WdiLock, old);
        WdfWorkItemEnqueue(Ctx->WdiWorkItem);
    } else {
        KeReleaseSpinLock(&Ctx->WdiLock, old);
        WifiRequestComplete(SendRequest, STATUS_DEVICE_BUSY, 0);
    }
}

NTSTATUS EvtWifiCreateP2pDevice(_In_ WDFDEVICE Device, _Inout_ WIFIDIRECT_DEVICE_INIT *Init) {
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Init);
    return STATUS_NOT_SUPPORTED;
}

//
// NetAdapterCx Data Path Queues
//
VOID EvtTxQueueAdvance(_In_ NETPACKETQUEUE Queue) {
    PMT6899_WIFI_CTX Ctx = GetQueueCtx(Queue)->DevCtx;
    const NET_RING_COLLECTION *rings = NetTxQueueGetRingCollection(Queue);
    NET_RING *pr = NetRingCollectionGetPacketRing(rings);
    NET_RING *fr = NetRingCollectionGetFragmentRing(rings);

    while (pr->BeginIndex != pr->EndIndex) {
        UINT32 pktIdx = pr->BeginIndex;
        NET_PACKET *pkt = NetRingGetPacketAtIndex(pr, pktIdx);
        if (!pkt->Ignore && pkt->FragmentCount > 0) {
            UCHAR raw[WF_MAX_ETH_FRAME + 64];
            ULONG off = 0;
            UINT32 fragIdx = pkt->FragmentIndex;
            for (UINT32 fi = 0; fi < pkt->FragmentCount; fi++) {
                NET_FRAGMENT *frag = NetRingGetFragmentAtIndex(fr, fragIdx);
                NET_FRAGMENT_VIRTUAL_ADDRESS *va = NetExtensionGetFragmentVirtualAddress(&Ctx->TxVaExt, fragIdx);
                if (va && va->VirtualAddress && frag->ValidLength > 0 && off + frag->ValidLength <= sizeof(raw)) {
                    RtlCopyMemory(raw + off, (PUCHAR)va->VirtualAddress + frag->Offset, (SIZE_T)frag->ValidLength);
                    off += (ULONG)frag->ValidLength;
                }
                fragIdx = NetRingIncrementIndex(fr, fragIdx);
            }
            UCHAR txExempt = Ctx->TxExemptionExt.Enabled
                ? WifiExtensionGetExemptionAction(&Ctx->TxExemptionExt, pktIdx)->ExemptionAction
                : (UCHAR)WDI_EXEMPT_NO_EXEMPTION;

            UCHAR eth[WF_MAX_ETH_FRAME];
            ULONG ethLen = 0;
            if (off >= 32) {
                UINT16 fc = *(const UINT16 *)raw;
                if ((fc & 0x000CU) == 0x0008U && (fc & 0x0300U) == 0x0100U) {
                    ULONG hLen = 24UL + ((fc & 0x0080U) ? 2UL : 0UL) + ((fc & 0x8000U) ? 4UL : 0UL);
                    if (off >= hLen + 8UL &&
                        raw[hLen] == 0xAA && raw[hLen + 1] == 0xAA && raw[hLen + 2] == 0x03 &&
                        raw[hLen + 3] == 0x00 && raw[hLen + 4] == 0x00 &&
                        (raw[hLen + 5] == 0x00 || raw[hLen + 5] == 0xF8)) {
                        ULONG payLen = off - (hLen + 8UL);
                        if (14UL + payLen <= sizeof(eth)) {
                            RtlCopyMemory(eth + 0, raw + 16, 6); // DA = Addr3
                            RtlCopyMemory(eth + 6, raw + 10, 6); // SA = Addr2
                            eth[12] = raw[hLen + 6];
                            eth[13] = raw[hLen + 7];
                            if (payLen > 0) {
                                RtlCopyMemory(eth + 14, raw + hLen + 8UL, payLen);
                            }
                            ethLen = 14UL + payLen;
                        }
                    }
                }
            }
            if (ethLen == 0 && off >= 14 && off <= sizeof(eth)) {
                RtlCopyMemory(eth, raw, off);
                ethLen = off;
            }
            if (ethLen >= 14) {
                UINT16 ethType = (UINT16)(((UINT16)eth[12] << 8) | eth[13]);
                BOOLEAN encrypt;
                if (txExempt == WDI_EXEMPT_ALWAYS) {
                    encrypt = FALSE;
                } else if (txExempt == WDI_EXEMPT_ON_KEY_MAPPING_KEY_UNAVAILABLE) {
                    encrypt = Ctx->Mcu.PairwiseKeyInstalled;
                } else if (ethType == 0x888E && !Ctx->Mcu.PairwiseKeyInstalled) {
                    encrypt = FALSE;
                } else {
                    encrypt = Ctx->Mcu.PairwiseKeyInstalled;
                }
                if (Ctx->Mcu.Connected) {
                    NTSTATUS txSt = WfMcuTxData8023(&Ctx->Mcu, eth, ethLen, encrypt);
                    if (txSt == STATUS_DEVICE_BUSY) {
                        break;
                    }
                } else {
                    InterlockedIncrement(&Ctx->Mcu.DiagTxSkipConn);
                }
                InterlockedIncrement(&Ctx->Mcu.DiagTxPopCount);
            }
        }
        if (pkt->FragmentCount > 0) {
            fr->BeginIndex = NetRingAdvanceIndex(fr, pkt->FragmentIndex, (INT32)pkt->FragmentCount);
        }
        pr->BeginIndex = NetRingIncrementIndex(pr, pr->BeginIndex);
    }
}

VOID EvtTxQueueSetNotif(_In_ NETPACKETQUEUE Queue, _In_ BOOLEAN Enabled) {
    PMT6899_WIFI_CTX Ctx = GetQueueCtx(Queue)->DevCtx;
    Ctx->TxNotifyEnabled = Enabled;
    if (Enabled && WfWfdmaFreeTxTokenCount(&Ctx->Dma) > 0) {
        NetTxQueueNotifyMoreCompletedPacketsAvailable(Queue);
    }
}

VOID EvtTxQueueCancel(_In_ NETPACKETQUEUE Queue) {
    const NET_RING_COLLECTION *rings = NetTxQueueGetRingCollection(Queue);
    NET_RING *pr = NetRingCollectionGetPacketRing(rings);
    NET_RING *fr = NetRingCollectionGetFragmentRing(rings);
    pr->BeginIndex = pr->EndIndex;
    fr->BeginIndex = fr->EndIndex;
}

VOID EvtRxQueueAdvance(_In_ NETPACKETQUEUE Queue) {
    PMT6899_WIFI_CTX Ctx = GetQueueCtx(Queue)->DevCtx;
    const NET_RING_COLLECTION *rings = NetRxQueueGetRingCollection(Queue);
    NET_RING *pr = NetRingCollectionGetPacketRing(rings);
    NET_RING *fr = NetRingCollectionGetFragmentRing(rings);

    while (pr->BeginIndex != pr->EndIndex && fr->BeginIndex != fr->EndIndex) {
        NET_FRAGMENT *frag = NetRingGetFragmentAtIndex(fr, fr->BeginIndex);
        NET_FRAGMENT_VIRTUAL_ADDRESS *va = NetExtensionGetFragmentVirtualAddress(&Ctx->RxVaExt, fr->BeginIndex);
        if (!va || !va->VirtualAddress) break;

        UCHAR ethBuf[WF_MAX_ETH_FRAME];
        ULONG ethLen = 0;
        UCHAR rxProt = 0;
        if (!WfMcuPopRxEth(&Ctx->Mcu, ethBuf, sizeof(ethBuf), &ethLen, &rxProt)) {
            break;
        }
        if (ethLen < 14 || 32UL + (ethLen - 14UL) > (ULONG)frag->Capacity) {
            continue;
        }

        PUCHAR dst = (PUCHAR)va->VirtualAddress;
        RtlZeroMemory(dst, 24);
        *(UINT16 *)(dst + 0) = 0x0208; // Data + FromDS, non-QoS, non-Protected
        RtlCopyMemory(dst + 4,  ethBuf + 0, 6); // Addr1 = DA
        RtlCopyMemory(dst + 10, Ctx->Mcu.TargetBssid, 6); // Addr2 = BSSID
        RtlCopyMemory(dst + 16, ethBuf + 6, 6); // Addr3 = SA
        *(UINT16 *)(dst + 22) = (UINT16)((InterlockedIncrement(&Ctx->RxDot11Seq) & 0x0FFF) << 4);
        UINT16 ethType = (UINT16)(((UINT16)ethBuf[12] << 8) | ethBuf[13]);
        dst[24] = 0xAA; dst[25] = 0xAA; dst[26] = 0x03; dst[27] = 0x00; dst[28] = 0x00;
        dst[29] = (ethType == 0x80F3 || ethType == 0x8137) ? 0xF8 : 0x00;
        dst[30] = ethBuf[12]; dst[31] = ethBuf[13];
        if (ethLen > 14) {
            RtlCopyMemory(dst + 32, ethBuf + 14, ethLen - 14);
        }
        ULONG dot11Len = 32UL + (ethLen - 14UL);

        frag->Offset = 0;
        frag->ValidLength = dot11Len;

        NET_PACKET *pkt = NetRingGetPacketAtIndex(pr, pr->BeginIndex);
        RtlZeroMemory(&pkt->Layout, sizeof(pkt->Layout));
        pkt->Ignore = 0;
        pkt->FragmentIndex = fr->BeginIndex;
        pkt->FragmentCount = 1;
        pkt->Layout.Layer2Type = NetPacketLayer2TypeIeee80211;
        pkt->Layout.Layer2HeaderLength = 24;
        if (Ctx->RxExemptionExt.Enabled) {
            UCHAR rxExAction = (!rxProt)
                ? LookupPrivacyExemption(Ctx, ethType, (ethBuf[0] & 1) != 0)
                : (UCHAR)WDI_EXEMPT_NO_EXEMPTION;
            WifiExtensionGetExemptionAction(&Ctx->RxExemptionExt, pr->BeginIndex)->ExemptionAction = rxExAction;
        }
        InterlockedIncrement(&Ctx->Mcu.DiagRxPopCount);
        Ctx->Mcu.DiagRxLastLen = (LONG)dot11Len;
        Ctx->Mcu.DiagRxNotifySeen = Ctx->RxNotifyEnabled ? 1 : 0;

        fr->BeginIndex = NetRingIncrementIndex(fr, fr->BeginIndex);
        pr->BeginIndex = NetRingIncrementIndex(pr, pr->BeginIndex);
    }
}

VOID EvtRxQueueSetNotif(_In_ NETPACKETQUEUE Queue, _In_ BOOLEAN Enabled) {
    PMT6899_WIFI_CTX Ctx = GetQueueCtx(Queue)->DevCtx;
    Ctx->RxNotifyEnabled = Enabled;
    if (Enabled && Ctx->Mcu.RxCount > 0) {
        NetRxQueueNotifyMoreReceivedPacketsAvailable(Queue);
    }
}

VOID EvtRxQueueCancel(_In_ NETPACKETQUEUE Queue) {
    const NET_RING_COLLECTION *rings = NetRxQueueGetRingCollection(Queue);
    NET_RING *pr = NetRingCollectionGetPacketRing(rings);
    NET_RING *fr = NetRingCollectionGetFragmentRing(rings);
    for (UINT32 i = pr->BeginIndex; i != pr->EndIndex; i = NetRingIncrementIndex(pr, i)) {
        NetRingGetPacketAtIndex(pr, i)->Ignore = 1;
    }
    pr->BeginIndex = pr->EndIndex;
    fr->BeginIndex = fr->EndIndex;
}

VOID EvtAdapterSetReceiveFilter(_In_ NETADAPTER Adapter, _In_ NETRECEIVEFILTER Handle) {
    UNREFERENCED_PARAMETER(Adapter);
    UNREFERENCED_PARAMETER(Handle);
}

NTSTATUS EvtAdapterCreateTxQueue(_In_ NETADAPTER Adapter, _Inout_ NETTXQUEUE_INIT *TxQueueInit) {
    PMT6899_WIFI_CTX Ctx = GetQueueCtx(Adapter)->DevCtx;
    NET_PACKET_QUEUE_CONFIG cfg;
    NET_PACKET_QUEUE_CONFIG_INIT(&cfg, EvtTxQueueAdvance, EvtTxQueueSetNotif, EvtTxQueueCancel);
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, WIFI_QUEUE_CTX);
    NETPACKETQUEUE q = NULL;
    NTSTATUS st = NetTxQueueCreate(TxQueueInit, &attrs, &cfg, &q);
    if (NT_SUCCESS(st)) {
        GetQueueCtx(q)->DevCtx = Ctx;
        NET_EXTENSION_QUERY extQ;
        NET_EXTENSION_QUERY_INIT(&extQ, NET_FRAGMENT_EXTENSION_VIRTUAL_ADDRESS_NAME, NET_FRAGMENT_EXTENSION_VIRTUAL_ADDRESS_VERSION_1, NetExtensionTypeFragment);
        NetTxQueueGetExtension(q, &extQ, &Ctx->TxVaExt);
        NET_EXTENSION_QUERY_INIT(&extQ, NET_PACKET_EXTENSION_WIFI_EXEMPTION_ACTION_NAME, NET_PACKET_EXTENSION_WIFI_EXEMPTION_ACTION_VERSION_1, NetExtensionTypePacket);
        NetTxQueueGetExtension(q, &extQ, &Ctx->TxExemptionExt);
        Ctx->TxQueue = q;
        WifiLog("TxQueue created (exemption=%u)", Ctx->TxExemptionExt.Enabled ? 1 : 0);
    }
    return st;
}

NTSTATUS EvtAdapterCreateRxQueue(_In_ NETADAPTER Adapter, _Inout_ NETRXQUEUE_INIT *RxQueueInit) {
    PMT6899_WIFI_CTX Ctx = GetQueueCtx(Adapter)->DevCtx;
    NET_PACKET_QUEUE_CONFIG cfg;
    NET_PACKET_QUEUE_CONFIG_INIT(&cfg, EvtRxQueueAdvance, EvtRxQueueSetNotif, EvtRxQueueCancel);
    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, WIFI_QUEUE_CTX);
    NETPACKETQUEUE q = NULL;
    NTSTATUS st = NetRxQueueCreate(RxQueueInit, &attrs, &cfg, &q);
    if (NT_SUCCESS(st)) {
        GetQueueCtx(q)->DevCtx = Ctx;
        NET_EXTENSION_QUERY extQ;
        NET_EXTENSION_QUERY_INIT(&extQ, NET_FRAGMENT_EXTENSION_VIRTUAL_ADDRESS_NAME, NET_FRAGMENT_EXTENSION_VIRTUAL_ADDRESS_VERSION_1, NetExtensionTypeFragment);
        NetRxQueueGetExtension(q, &extQ, &Ctx->RxVaExt);
        NET_EXTENSION_QUERY_INIT(&extQ, NET_PACKET_EXTENSION_WIFI_EXEMPTION_ACTION_NAME, NET_PACKET_EXTENSION_WIFI_EXEMPTION_ACTION_VERSION_1, NetExtensionTypePacket);
        NetRxQueueGetExtension(q, &extQ, &Ctx->RxExemptionExt);
        Ctx->RxQueue = q;
        WifiLog("RxQueue created (exemption=%u)", Ctx->RxExemptionExt.Enabled ? 1 : 0);
    }
    return st;
}

NTSTATUS EvtWifiCreateAdapter(_In_ WDFDEVICE Device, _Inout_ NETADAPTER_INIT *AdapterInit) {
    PMT6899_WIFI_CTX Ctx = GetWifiCtx(Device);
    WIFI_ADAPTER_TYPE adpType = WifiAdapterInitGetType(AdapterInit);
    WifiLog("EvtWifiCreateAdapter start (type=%d)", (int)adpType);

    NET_ADAPTER_DATAPATH_CALLBACKS dpCb;
    NET_ADAPTER_DATAPATH_CALLBACKS_INIT(&dpCb, EvtAdapterCreateTxQueue, EvtAdapterCreateRxQueue);
    NetAdapterInitSetDatapathCallbacks(AdapterInit, &dpCb);

    WDF_OBJECT_ATTRIBUTES adpAttrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&adpAttrs, WIFI_QUEUE_CTX);
    NETADAPTER adapter = NULL;
    NTSTATUS st = NetAdapterCreate(AdapterInit, &adpAttrs, &adapter);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: NetAdapterCreate failed: 0x%08X", st);
        return st;
    }
    WifiLog("NetAdapterCreate OK: %p", adapter);
    GetQueueCtx(adapter)->DevCtx = Ctx;

    st = WifiAdapterInitialize(adapter);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WifiAdapterInitialize failed: 0x%08X", st);
        return st;
    }
    WifiLog("WifiAdapterInitialize OK");

    NET_ADAPTER_LINK_LAYER_CAPABILITIES llCaps;
    NET_ADAPTER_LINK_LAYER_CAPABILITIES_INIT(&llCaps, 1200000000ULL, 1200000000ULL);
    NetAdapterSetLinkLayerCapabilities(adapter, &llCaps);
    NetAdapterSetLinkLayerMtuSize(adapter, 1500);

    NET_ADAPTER_LINK_LAYER_ADDRESS addr;
    NET_ADAPTER_LINK_LAYER_ADDRESS_INIT(&addr, 6, Ctx->Mcu.MacAddr);
    NetAdapterSetPermanentLinkLayerAddress(adapter, &addr);
    NetAdapterSetCurrentLinkLayerAddress(adapter, &addr);

    NET_ADAPTER_TX_CAPABILITIES txCaps;
    NET_ADAPTER_TX_CAPABILITIES_INIT(&txCaps, 1);
    NET_ADAPTER_RX_CAPABILITIES rxCaps;
    NET_ADAPTER_RX_CAPABILITIES_INIT_SYSTEM_MANAGED(&rxCaps, WF_DMA_BUF_SIZE, 1);
    NetAdapterSetDataPathCapabilities(adapter, &txCaps, &rxCaps);

    NET_ADAPTER_RECEIVE_FILTER_CAPABILITIES rfCaps;
    NET_ADAPTER_RECEIVE_FILTER_CAPABILITIES_INIT(&rfCaps, EvtAdapterSetReceiveFilter);
    rfCaps.SupportedPacketFilters = NetPacketFilterFlagDirected |
                                    NetPacketFilterFlagMulticast |
                                    NetPacketFilterFlagAllMulticast |
                                    NetPacketFilterFlagBroadcast |
                                    NetPacketFilterFlagPromiscuous;
    rfCaps.MaximumMulticastAddresses = 32;
    NetAdapterSetReceiveFilterCapabilities(adapter, &rfCaps);

    st = NetAdapterStart(adapter);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: NetAdapterStart failed: 0x%08X", st);
        return st;
    }

    Ctx->NetAdapter = adapter;
    WifiLog("NetAdapter started successfully! MAC=%02X:%02X:%02X:%02X:%02X:%02X",
        Ctx->Mcu.MacAddr[0], Ctx->Mcu.MacAddr[1], Ctx->Mcu.MacAddr[2],
        Ctx->Mcu.MacAddr[3], Ctx->Mcu.MacAddr[4], Ctx->Mcu.MacAddr[5]);
    return STATUS_SUCCESS;
}

//
// Interrupt Handling
//
BOOLEAN EvtWifiInterruptIsr(_In_ WDFINTERRUPT Interrupt, _In_ ULONG MessageID) {
    UNREFERENCED_PARAMETER(MessageID);
    PMT6899_WIFI_CTX Ctx = GetWifiCtx(WdfInterruptGetDevice(Interrupt));
    if (!Ctx || !Ctx->Dma.Initialized) return FALSE;

    ULONG sta = WfRd32(Ctx->Dma.DmaBase, WFDMA0_INT_STA);
    ULONG ena = WfRd32(Ctx->Dma.DmaBase, WFDMA0_INT_ENA);
    if (sta == 0 || sta == 0xFFFFFFFFUL) return FALSE;

    ULONG active = sta & (ena | WFDMA_INT_ALL_TRX_MASK);
    if (active == 0) return FALSE;

    if ((sta & WFDMA_INT_MCU2HOST_SW) != 0) {
        ULONG swSta = WfRd32(Ctx->Dma.DmaBase, WFDMA0_MCU2HOST_SW_INT_STA);
        Ctx->Dma.LastSwIntSta = swSta;
        if (swSta) WfWr32(Ctx->Dma.DmaBase, WFDMA0_MCU2HOST_SW_INT_STA, swSta);
    }

    // Acknowledge and mask while DPC drains rings
    WfWr32(Ctx->Dma.DmaBase, WFDMA0_INT_ENA_CLR, WFDMA_INT_ALL_TRX_MASK);
    WfWr32(Ctx->Dma.DmaBase, WFDMA0_INT_STA, active);
    Ctx->Dma.IrqCount++;
    WdfInterruptQueueDpcForIsr(Interrupt);
    return TRUE;
}

VOID EvtWifiInterruptDpc(_In_ WDFINTERRUPT Interrupt, _In_ WDFOBJECT AssociatedObject) {
    UNREFERENCED_PARAMETER(AssociatedObject);
    PMT6899_WIFI_CTX Ctx = GetWifiCtx(WdfInterruptGetDevice(Interrupt));
    if (!Ctx || !Ctx->Dma.Initialized) return;

    for (ULONG iter = 0; iter < 4; iter++) {
        if (WfMcuPollAllRx(&Ctx->Mcu) == 0) break;
    }
    if (Ctx->RxQueue && Ctx->RxNotifyEnabled && Ctx->Mcu.RxCount > 0) {
        NetRxQueueNotifyMoreReceivedPacketsAvailable(Ctx->RxQueue);
    }
    LONG freedTx = InterlockedExchange(&Ctx->Mcu.TxTokensFreedPending, 0);
    if (Ctx->TxQueue && Ctx->TxNotifyEnabled && freedTx > 0) {
        NetTxQueueNotifyMoreCompletedPacketsAvailable(Ctx->TxQueue);
    }

    WfWfdmaSetIrqMask(&Ctx->Dma, TRUE);
}

//
// WiFiCx Capabilities Registration
//
static NTSTATUS RegisterWifiCapabilities(_In_ PMT6899_WIFI_CTX Ctx) {
    WIFI_DEVICE_CAPABILITIES devCaps;
    WIFI_DEVICE_CAPABILITIES_INIT(&devCaps);
    devCaps.HardwareRadioState = TRUE;
    devCaps.SoftwareRadioState = TRUE;
    RtlStringCbCopyA((NTSTRSAFE_PSTR)devCaps.FirmwareVersion, sizeof(devCaps.FirmwareVersion), "soc7_0-t-neptune-mt6899");
    devCaps.NumRxStreams = 2;
    devCaps.NumTxStreams = 2;
    devCaps.ActionFramesSupported = FALSE;
    devCaps.SupportsNonWdiOidRequests = FALSE;
    NTSTATUS st = WifiDeviceSetDeviceCapabilities(Ctx->WdfDevice, &devCaps);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WifiDeviceSetDeviceCapabilities: 0x%08X", st);
        return st;
    }

    static DOT11_AUTH_CIPHER_PAIR kUcastPairs[] = {
        { DOT11_AUTH_ALGO_80211_OPEN,   DOT11_CIPHER_ALGO_NONE },
        { DOT11_AUTH_ALGO_RSNA_PSK,     DOT11_CIPHER_ALGO_CCMP },
        { DOT11_AUTH_ALGO_RSNA,         DOT11_CIPHER_ALGO_CCMP },
        { DOT11_AUTH_ALGO_WPA_PSK,      DOT11_CIPHER_ALGO_CCMP },
        { DOT11_AUTH_ALGO_WPA_PSK,      DOT11_CIPHER_ALGO_TKIP },
    };
    static DOT11_AUTH_CIPHER_PAIR kMcastPairs[] = {
        { DOT11_AUTH_ALGO_80211_OPEN,   DOT11_CIPHER_ALGO_NONE },
        { DOT11_AUTH_ALGO_RSNA_PSK,     DOT11_CIPHER_ALGO_CCMP },
        { DOT11_AUTH_ALGO_RSNA_PSK,     DOT11_CIPHER_ALGO_TKIP },
        { DOT11_AUTH_ALGO_RSNA,         DOT11_CIPHER_ALGO_CCMP },
        { DOT11_AUTH_ALGO_WPA_PSK,      DOT11_CIPHER_ALGO_CCMP },
        { DOT11_AUTH_ALGO_WPA_PSK,      DOT11_CIPHER_ALGO_TKIP },
    };

    WIFI_STATION_CAPABILITIES staCaps;
    WIFI_STATION_CAPABILITIES_INIT(&staCaps);
    staCaps.ScanSSIDListSize = 4;
    staCaps.DesiredSSIDListSize = 4;
    staCaps.PrivacyExemptionListSize = 4;
    staCaps.KeyMappingTableSize = 16;
    staCaps.DefaultKeyTableSize = 4;
    staCaps.WEPKeyValueMaxLength = 13;
    staCaps.MaxNumPerSTA = 4;
    staCaps.SupportedQOSFlags = 1;
    staCaps.BSSListCachemanagement = FALSE;
    staCaps.ConnectBSSSelectionOverride = TRUE;
    staCaps.NumSupportedUnicastAlgorithms = ARRAYSIZE(kUcastPairs);
    staCaps.UnicastAlgorithmsList = kUcastPairs;
    staCaps.NumSupportedMulticastDataAlgorithms = ARRAYSIZE(kMcastPairs);
    staCaps.MulticastDataAlgorithmsList = kMcastPairs;
    st = WifiDeviceSetStationCapabilities(Ctx->WdfDevice, &staCaps);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WifiDeviceSetStationCapabilities: 0x%08X", st);
        return st;
    }

    static WDI_PHY_TYPE kPhys2G[] = { WDI_PHY_TYPE_HRDSSS, WDI_PHY_TYPE_ERP, WDI_PHY_TYPE_HT };
    static WDI_PHY_TYPE kPhys5G[] = { WDI_PHY_TYPE_OFDM, WDI_PHY_TYPE_HT, WDI_PHY_TYPE_VHT, WDI_PHY_TYPE_HE };
    static WDI_CHANNEL_MAPPING_ENTRY kCh2G[] = {
        { 1, 2412 }, { 2, 2417 }, { 3, 2422 }, { 4, 2427 }, { 5, 2432 }, { 6, 2437 },
        { 7, 2442 }, { 8, 2447 }, { 9, 2452 }, { 10, 2457 }, { 11, 2462 }, { 12, 2467 }, { 13, 2472 },
    };
    static WDI_CHANNEL_MAPPING_ENTRY kCh5G[] = {
        { 36, 5180 }, { 40, 5200 }, { 44, 5220 }, { 48, 5240 },
        { 52, 5260 }, { 56, 5280 }, { 60, 5300 }, { 64, 5320 },
        { 100, 5500 }, { 104, 5520 }, { 108, 5540 }, { 112, 5560 },
        { 116, 5580 }, { 120, 5600 }, { 124, 5620 }, { 128, 5640 },
        { 132, 5660 }, { 136, 5680 }, { 140, 5700 }, { 144, 5720 },
        { 149, 5745 }, { 153, 5765 }, { 157, 5785 }, { 161, 5805 }, { 165, 5825 },
    };
    static UINT32 kBw2G[] = { 20, 40 };
    static UINT32 kBw5G[] = { 20, 40, 80, 160 };

    static WIFI_BAND_INFO kBands[2];
    RtlZeroMemory(kBands, sizeof(kBands));
    kBands[0].BandID = WDI_BAND_ID_2400;
    kBands[0].BandState = TRUE;
    kBands[0].NumValidPhyTypes = ARRAYSIZE(kPhys2G);
    kBands[0].ValidPhyTypeList = kPhys2G;
    kBands[0].NumValidChannelTypes = ARRAYSIZE(kCh2G);
    kBands[0].ValidChannelTypes = kCh2G;
    kBands[0].NumChannelWidths = ARRAYSIZE(kBw2G);
    kBands[0].ChannelWidthList = kBw2G;

    kBands[1].BandID = WDI_BAND_ID_5000;
    kBands[1].BandState = TRUE;
    kBands[1].NumValidPhyTypes = ARRAYSIZE(kPhys5G);
    kBands[1].ValidPhyTypeList = kPhys5G;
    kBands[1].NumValidChannelTypes = ARRAYSIZE(kCh5G);
    kBands[1].ValidChannelTypes = kCh5G;
    kBands[1].NumChannelWidths = ARRAYSIZE(kBw5G);
    kBands[1].ChannelWidthList = kBw5G;

    WIFI_BAND_CAPABILITIES bandCaps;
    WIFI_BAND_CAPABILITIES_INIT(&bandCaps);
    bandCaps.NumBands = 2;
    bandCaps.BandInfoList = kBands;
    st = WifiDeviceSetBandCapabilities(Ctx->WdfDevice, &bandCaps);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WifiDeviceSetBandCapabilities: 0x%08X", st);
        return st;
    }

    static WIFI_PHY_INFO kPhyInfo[6];
    RtlZeroMemory(kPhyInfo, sizeof(kPhyInfo));
    kPhyInfo[0].PhyType = WDI_PHY_TYPE_HRDSSS;
    kPhyInfo[0].NumberDataRateEntries = 4;
    kPhyInfo[0].DataRateList[0].DataRateValue = 2;   // 1 Mbps
    kPhyInfo[0].DataRateList[1].DataRateValue = 4;   // 2 Mbps
    kPhyInfo[0].DataRateList[2].DataRateValue = 11;  // 5.5 Mbps
    kPhyInfo[0].DataRateList[3].DataRateValue = 22;  // 11 Mbps

    kPhyInfo[1].PhyType = WDI_PHY_TYPE_ERP;
    kPhyInfo[1].NumberDataRateEntries = 8;
    kPhyInfo[1].DataRateList[0].DataRateValue = 12;  // 6 Mbps
    kPhyInfo[1].DataRateList[1].DataRateValue = 18;  // 9 Mbps
    kPhyInfo[1].DataRateList[2].DataRateValue = 24;  // 12 Mbps
    kPhyInfo[1].DataRateList[3].DataRateValue = 36;  // 18 Mbps
    kPhyInfo[1].DataRateList[4].DataRateValue = 48;  // 24 Mbps
    kPhyInfo[1].DataRateList[5].DataRateValue = 72;  // 36 Mbps
    kPhyInfo[1].DataRateList[6].DataRateValue = 96;  // 48 Mbps
    kPhyInfo[1].DataRateList[7].DataRateValue = 108; // 54 Mbps

    kPhyInfo[2].PhyType = WDI_PHY_TYPE_OFDM;
    kPhyInfo[2].NumberDataRateEntries = 8;
    kPhyInfo[2].DataRateList[0].DataRateValue = 12;  // 6 Mbps
    kPhyInfo[2].DataRateList[1].DataRateValue = 18;  // 9 Mbps
    kPhyInfo[2].DataRateList[2].DataRateValue = 24;  // 12 Mbps
    kPhyInfo[2].DataRateList[3].DataRateValue = 36;  // 18 Mbps
    kPhyInfo[2].DataRateList[4].DataRateValue = 48;  // 24 Mbps
    kPhyInfo[2].DataRateList[5].DataRateValue = 72;  // 36 Mbps
    kPhyInfo[2].DataRateList[6].DataRateValue = 96;  // 48 Mbps
    kPhyInfo[2].DataRateList[7].DataRateValue = 108; // 54 Mbps

    kPhyInfo[3].PhyType = WDI_PHY_TYPE_HT;
    kPhyInfo[3].NumberDataRateEntries = 1;
    kPhyInfo[3].DataRateList[0].DataRateValue = 300;  // 150 Mbps

    kPhyInfo[4].PhyType = WDI_PHY_TYPE_VHT;
    kPhyInfo[4].NumberDataRateEntries = 1;
    kPhyInfo[4].DataRateList[0].DataRateValue = 1733; // 866.7 Mbps

    kPhyInfo[5].PhyType = WDI_PHY_TYPE_HE;
    kPhyInfo[5].NumberDataRateEntries = 1;
    kPhyInfo[5].DataRateList[0].DataRateValue = 2400; // 1200 Mbps

    WIFI_PHY_CAPABILITIES phyCaps;
    WIFI_PHY_CAPABILITIES_INIT(&phyCaps);
    phyCaps.NumPhyTypes = ARRAYSIZE(kPhyInfo);
    phyCaps.PhyInfoList = kPhyInfo;
    st = WifiDeviceSetPhyCapabilities(Ctx->WdfDevice, &phyCaps);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WifiDeviceSetPhyCapabilities: 0x%08X", st);
        return st;
    }

    WifiLog("WiFiCx capabilities registered (2.4G+5G, b/g/n/a/ac/ax)");
    return STATUS_SUCCESS;
}

//
// WDF PnP / Power
//
NTSTATUS EvtWifiPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesRaw);
    PMT6899_WIFI_CTX Ctx = GetWifiCtx(Device);
    WifiLog("EvtWifiPrepareHardware start");

    ULONG count = WdfCmResourceListGetCount(ResourcesTranslated);
    for (ULONG i = 0; i < count; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeMemory) {
            WifiLog("CRS MEM[%lu]: start=0x%llX len=0x%X", i, (ULONGLONG)desc->u.Memory.Start.QuadPart, desc->u.Memory.Length);
            if (!Ctx->Hw.WfsysBase) {
                Ctx->Hw.WfsysLen = desc->u.Memory.Length;
                Ctx->Hw.WfsysBase = (PUCHAR)MmMapIoSpaceEx(desc->u.Memory.Start, desc->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
            }
        } else if (desc->Type == CmResourceTypeInterrupt) {
            WifiLog("CRS IRQ[%lu]: vector=0x%X level=%u", i, desc->u.Interrupt.Vector, desc->u.Interrupt.Level);
        }
    }

    NTSTATUS st = WfHwMapAuxRegions(&Ctx->Hw);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WfHwMapAuxRegions failed: 0x%08X", st);
        return st;
    }

    WfMcuInit(&Ctx->Mcu, &Ctx->Hw, &Ctx->Dma);
    Ctx->Mcu.UpperCtx = Ctx;
    Ctx->Mcu.OnScanDone = OnMcuScanDone;
    Ctx->Mcu.OnDeauth = OnMcuDeauth;

    st = WfHwPowerOn(&Ctx->Hw);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WfHwPowerOn failed: 0x%08X", st);
        return st;
    }

    st = WfWfdmaInit(&Ctx->Dma, &Ctx->Hw);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WfWfdmaInit failed: 0x%08X", st);
        return st;
    }

    st = WfMcuBootFirmware(&Ctx->Mcu);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WfMcuBootFirmware failed: 0x%08X", st);
        return st;
    }

    st = RegisterWifiCapabilities(Ctx);
    if (!NT_SUCCESS(st)) {
        return st;
    }

    // Drain any pending RX and clear stale latched status bits before enabling IRQ mask
    WfMcuPollAllRx(&Ctx->Mcu);
    WfWr32(Ctx->Dma.DmaBase, WFDMA0_INT_STA, 0xFFFFFFFFUL);
    WfWfdmaSetIrqMask(&Ctx->Dma, TRUE);
    Ctx->HwReady = TRUE;
    WifiLog("EvtWifiPrepareHardware SUCCESS!");
    return STATUS_SUCCESS;
}

NTSTATUS EvtWifiReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated) {
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PMT6899_WIFI_CTX Ctx = GetWifiCtx(Device);
    WifiLog("EvtWifiReleaseHardware (irqs=%lu tx=%llu rx=%llu bcn=%llu evts=%llu)",
        Ctx->Dma.IrqCount, Ctx->Mcu.TxPackets, Ctx->Mcu.RxPackets, Ctx->Mcu.BeaconCount, Ctx->Mcu.EvtCount);

    Ctx->HwReady = FALSE;
    WfWfdmaCleanup(&Ctx->Dma);
    if (Ctx->Hw.WfsysPowered) {
        WfHwWfsysPowerOff(&Ctx->Hw);
    } else if (Ctx->Hw.ConnInfraPowered && Ctx->Hw.ConnSysBase) {
        WfMod32(Ctx->Hw.ConnSysBase, WF_REG_WAKEPU_WF, 1UL, 0);
    }
    WfHwUnmapAuxRegions(&Ctx->Hw);
    if (Ctx->Hw.WfsysBase) {
        MmUnmapIoSpace(Ctx->Hw.WfsysBase, Ctx->Hw.WfsysLen);
        Ctx->Hw.WfsysBase = NULL;
    }
    return STATUS_SUCCESS;
}

NTSTATUS EvtWifiD0Entry(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE PrevState) {
    UNREFERENCED_PARAMETER(PrevState);
    PMT6899_WIFI_CTX Ctx = GetWifiCtx(Device);
    WifiLog("EvtWifiD0Entry (hwReady=%u)", Ctx->HwReady ? 1 : 0);
    if (Ctx->Dma.Initialized) {
        WfWfdmaSetIrqMask(&Ctx->Dma, TRUE);
    }
    return STATUS_SUCCESS;
}

NTSTATUS EvtWifiD0Exit(_In_ WDFDEVICE Device, _In_ WDF_POWER_DEVICE_STATE TargetState) {
    UNREFERENCED_PARAMETER(TargetState);
    PMT6899_WIFI_CTX Ctx = GetWifiCtx(Device);
    WifiLog("EvtWifiD0Exit");
    if (Ctx->Dma.Initialized) {
        WfWfdmaSetIrqMask(&Ctx->Dma, FALSE);
    }
    return STATUS_SUCCESS;
}

NTSTATUS EvtWifiDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit) {
    UNREFERENCED_PARAMETER(Driver);
    WifiLog("EvtWifiDeviceAdd");

    // Required order: NetDeviceInitConfig BEFORE WifiDeviceInitConfig
    NTSTATUS st = NetDeviceInitConfig(DeviceInit);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: NetDeviceInitConfig: 0x%08X", st);
        return st;
    }

    st = WifiDeviceInitConfig(DeviceInit);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WifiDeviceInitConfig: 0x%08X", st);
        return st;
    }

    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = EvtWifiPrepareHardware;
    pnp.EvtDeviceReleaseHardware = EvtWifiReleaseHardware;
    pnp.EvtDeviceD0Entry = EvtWifiD0Entry;
    pnp.EvtDeviceD0Exit = EvtWifiD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, MT6899_WIFI_CTX);
    WDFDEVICE device = NULL;
    st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WdfDeviceCreate: 0x%08X", st);
        return st;
    }

    PMT6899_WIFI_CTX Ctx = GetWifiCtx(device);
    RtlZeroMemory(Ctx, sizeof(*Ctx));
    Ctx->WdfDevice = device;
    Ctx->RadioSwOn = TRUE;
    KeInitializeSpinLock(&Ctx->WdiLock);

    WDF_WORKITEM_CONFIG wiCfg;
    WDF_OBJECT_ATTRIBUTES wiAttrs;
    WDF_WORKITEM_CONFIG_INIT(&wiCfg, EvtWdiWorkItem);
    WDF_OBJECT_ATTRIBUTES_INIT(&wiAttrs);
    wiAttrs.ParentObject = device;
    st = WdfWorkItemCreate(&wiCfg, &wiAttrs, &Ctx->WdiWorkItem);
    if (!NT_SUCCESS(st)) return st;

    WDF_WORKITEM_CONFIG_INIT(&wiCfg, EvtScanDoneWorkItem);
    st = WdfWorkItemCreate(&wiCfg, &wiAttrs, &Ctx->ScanDoneWorkItem);
    if (!NT_SUCCESS(st)) return st;

    WDF_WORKITEM_CONFIG_INIT(&wiCfg, EvtDeauthWorkItem);
    st = WdfWorkItemCreate(&wiCfg, &wiAttrs, &Ctx->DeauthWorkItem);
    if (!NT_SUCCESS(st)) return st;

    // Connect WFDMA IRQ (primary _CRS IRQ 0x1D5)
    WDF_INTERRUPT_CONFIG irqCfg;
    WDF_INTERRUPT_CONFIG_INIT(&irqCfg, EvtWifiInterruptIsr, EvtWifiInterruptDpc);
    st = WdfInterruptCreate(device, &irqCfg, WDF_NO_OBJECT_ATTRIBUTES, &Ctx->Interrupt0);
    if (!NT_SUCCESS(st)) {
        WifiLog("WARN: WdfInterruptCreate(0) failed: 0x%08X", st);
    }

    WIFI_DEVICE_CONFIG wifiCfg;
    WIFI_DEVICE_CONFIG_INIT(&wifiCfg, WDI_VERSION_1_1_11, EvtWifiSendCommand, EvtWifiCreateAdapter, EvtWifiCreateP2pDevice);
    st = WifiDeviceInitialize(device, &wifiCfg);
    if (!NT_SUCCESS(st)) {
        WifiLog("ERROR: WifiDeviceInitialize: 0x%08X", st);
        return st;
    }

    WifiLog("EvtWifiDeviceAdd DONE");
    return STATUS_SUCCESS;
}

VOID EvtWifiDriverUnload(_In_ WDFDRIVER Driver) {
    UNREFERENCED_PARAMETER(Driver);
    WifiLog("DriverUnload");
    WifiLogClose();
}

extern "C" NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath) {
    WifiLogInit();
    WifiLog("=== mt6899wifi DriverEntry (CONNAC2x soc7_0 + MT6637, WiFiCx 1.1 / NetAdapterCx 2.1) ===");

    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, EvtWifiDeviceAdd);
    cfg.EvtDriverUnload = EvtWifiDriverUnload;

    NTSTATUS st = WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
    WifiLog("DriverEntry WdfDriverCreate status=0x%08X", st);
    return st;
}
