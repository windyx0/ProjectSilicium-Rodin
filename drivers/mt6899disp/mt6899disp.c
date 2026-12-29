#include <ntddk.h>
#include <initguid.h>
#include <stdarg.h>
#include <ntstrsafe.h>
#include <dispmprt.h>
#include <d3dkmddi.h>

#define MT6899_DISP_TAG 'psDM'

// Hardware constants (verified against SimpleFb.c, mediatek-drm.ko, panel-o10-*.ko)
#define FALLBACK_FB_PHYS     0xFCC20000ULL
#define PANEL_WIDTH          1220UL
#define PANEL_HEIGHT         2712UL
#define PANEL_PITCH_BYTES    4992UL
#define PANEL_PITCH_PIXELS   (PANEL_PITCH_BYTES / 4UL)

#define DSI_START_OFF        0x0000UL
#define DSI_INTSTA_OFF       0x000CUL
#define DSI_MODE_CTRL_OFF    0x0014UL
#define DSI_VM_CMD_CON_OFF   0x0200UL
#define DSI_VM_CMD_DATA0_OFF 0x0208UL

#define DSI_START_VM_CMD     0x00010000UL
#define DSI_INTSTA_VM_DONE   0x00000020UL

#define OVL_MUTEX0_EN_OFF    0x1020UL
#define OVL_L0_CON_OFF       0x2024UL

typedef struct _DISP_DEVICE_CONTEXT {
    HANDLE                  DxgkHandle;
    DXGKRNL_INTERFACE       DxgkInterface;
    DXGK_DISPLAY_INFORMATION DispInfo;

    PUCHAR                  FbVa;
    SIZE_T                  FbSize;
    PUCHAR                  Dsi0Base;
    ULONG                   Dsi0Len;
    PUCHAR                  OvlBase;
    ULONG                   OvlLen;

    BOOLEAN                 SourceVisible;
    BOOLEAN                 LoggedPresent;
    D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Rotation;
    ULONG                   RefreshRateHz;
    UCHAR                   BrightnessPct;
    BOOLEAN                 BrightnessEnabled;
    DXGK_BACKLIGHT_OPTIMIZATION_LEVEL OptLevel;
    FAST_MUTEX              BrightMutex;
    ULONG                   BrightLogCount;
    PEX_TIMER               VsyncTimer;
    volatile LONG           VsyncEnabled;
} DISP_DEVICE_CONTEXT, *PDISP_DEVICE_CONTEXT;

#define DispLog(...) ((void)0)

static VOID DispBlLog(_In_z_ const char *Fmt, ...) {
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;
    char buf[256];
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
    RtlInitUnicodeString(&path, L"\\SystemRoot\\mt6899disp_bl.log");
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

static VOID ZeroFb(_In_ PDISP_DEVICE_CONTEXT Ctx) {
    if (!Ctx->FbVa || Ctx->FbSize == 0) return;
    PUCHAR p = Ctx->FbVa;
    SIZE_T rem = Ctx->FbSize;

    while (rem > 0 && (((ULONG_PTR)p) & 15UL) != 0) {
        *p++ = 0;
        rem--;
    }
    while (rem >= 64) {
        __asm__ __volatile__(
            "stnp xzr, xzr, [%0, #0]\n"
            "stnp xzr, xzr, [%0, #16]\n"
            "stnp xzr, xzr, [%0, #32]\n"
            "stnp xzr, xzr, [%0, #48]\n"
            :
            : "r"(p)
            : "memory"
        );
        p += 64;
        rem -= 64;
    }
    while (rem >= 16) {
        __asm__ __volatile__(
            "stnp xzr, xzr, [%0, #0]\n"
            :
            : "r"(p)
            : "memory"
        );
        p += 16;
        rem -= 16;
    }
    while (rem > 0) {
        *p++ = 0;
        rem--;
    }
    __asm__ __volatile__("dsb ishst" ::: "memory");
}

static VOID WriteOledBr14(_In_ PDISP_DEVICE_CONTEXT Ctx, _In_ ULONG Br14) {
    if (!Ctx->Dsi0Base) return;
    if (Br14 > 0x0FFFUL) Br14 = 0x0FFFUL;

    BOOLEAN locked = FALSE;
    if (KeGetCurrentIrql() <= APC_LEVEL) {
        ExAcquireFastMutex(&Ctx->BrightMutex);
        locked = TRUE;
    }

    ULONG modeCtrl = READ_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_MODE_CTRL_OFF));

    // 3-byte MIPI DCS 0x51 Long Write via DSI0 VM CMDQ + DSI_START.VM_CMD_START pulse (mipi_dsi_dcs_write_gce2)
    ULONG data0 = 0x51UL | (((Br14 >> 8) & 0xFFUL) << 8) | ((Br14 & 0xFFUL) << 16);
    WRITE_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_VM_CMD_DATA0_OFF), data0);
    WRITE_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_VM_CMD_CON_OFF), 0x00033923UL);
    __asm__ __volatile__("dsb sy" ::: "memory");

    ULONG intBefore = READ_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_INTSTA_OFF));
    WRITE_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_INTSTA_OFF), intBefore & ~DSI_INTSTA_VM_DONE);

    ULONG st = READ_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_START_OFF));
    WRITE_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_START_OFF), st & ~DSI_START_VM_CMD);
    __asm__ __volatile__("dsb sy" ::: "memory");
    WRITE_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_START_OFF), (st & ~DSI_START_VM_CMD) | DSI_START_VM_CMD);
    __asm__ __volatile__("dsb sy" ::: "memory");

    BOOLEAN done = FALSE;
    ULONG intAfter = 0;
    if (KeGetCurrentIrql() == PASSIVE_LEVEL) {
        LARGE_INTEGER delay1ms;
        delay1ms.QuadPart = -10000LL;
        for (ULONG i = 0; i < 30; i++) {
            intAfter = READ_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_INTSTA_OFF));
            if (intAfter & DSI_INTSTA_VM_DONE) {
                done = TRUE;
                break;
            }
            KeDelayExecutionThread(KernelMode, FALSE, &delay1ms);
        }
    } else {
        for (ULONG i = 0; i < 40; i++) {
            intAfter = READ_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_INTSTA_OFF));
            if (intAfter & DSI_INTSTA_VM_DONE) {
                done = TRUE;
                break;
            }
            KeStallExecutionProcessor(50);
        }
    }

    st = READ_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_START_OFF));
    WRITE_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_START_OFF), st & ~DSI_START_VM_CMD);
    intAfter = READ_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_INTSTA_OFF));
    WRITE_REGISTER_ULONG((volatile ULONG *)(Ctx->Dsi0Base + DSI_INTSTA_OFF), intAfter & ~DSI_INTSTA_VM_DONE);

    ULONG logIdx = Ctx->BrightLogCount;
    BOOLEAN doLog = (logIdx < 16 && KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (doLog) {
        Ctx->BrightLogCount++;
    }
    UCHAR pct = Ctx->BrightnessPct;

    if (locked) {
        ExReleaseFastMutex(&Ctx->BrightMutex);
    }

    if (doLog) {
        DispBlLog("WriteOledBr14 pct=%u br14=%u mode=0x%X intB=0x%X intA=0x%X done=%u",
            pct, Br14, modeCtrl, intBefore, intAfter, done ? 1U : 0U);
    }
}

static VOID SetHardwareOledBrightness(_In_ PDISP_DEVICE_CONTEXT Ctx, _In_ UCHAR Pct) {
    if (Pct > 100) Pct = 100;
    Ctx->BrightnessPct = Pct;

    // 12-bit hardware panel brightness (40..4095 matching fdt.dts max-hw-brightness = 0xFFF)
    ULONG p = (ULONG)Pct;
    ULONG weight = p * 20UL + (p * p * 80UL) / 100UL; // 0..10000
    ULONG br12 = 40UL + (weight * (0x0FFFUL - 40UL)) / 10000UL;
    WriteOledBr14(Ctx, br12);
}

static VOID EnsureOvlAlphaBlend(_In_ PDISP_DEVICE_CONTEXT Ctx) {
    if (!Ctx->OvlBase) return;
    volatile ULONG *con = (volatile ULONG *)(Ctx->OvlBase + OVL_L0_CON_OFF);
    ULONG val = READ_REGISTER_ULONG(con);
    if ((val & (1UL << 28)) == 0) {
        WRITE_REGISTER_ULONG(con, val | (1UL << 28));
        WRITE_REGISTER_ULONG((volatile ULONG *)(Ctx->OvlBase + OVL_MUTEX0_EN_OFF), 1UL);
    }
}

static VOID ArmVsyncTimer(_In_ PDISP_DEVICE_CONTEXT Ctx) {
    if (!Ctx->VsyncTimer) return;
    LONGLONG period = (Ctx->RefreshRateHz == 60UL) ? 166667LL : 83333LL;
    ExSetTimer(Ctx->VsyncTimer, -period, period, NULL);
}

static VOID DispVsyncTimerCb(_In_ PEX_TIMER Timer, _In_opt_ PVOID Context) {
    UNREFERENCED_PARAMETER(Timer);
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)Context;
    if (!ctx || InterlockedCompareExchange(&ctx->VsyncEnabled, 0, 0) == 0) return;
    if (!ctx->DxgkHandle || !ctx->DxgkInterface.DxgkCbNotifyInterrupt) return;

    DXGKARGCB_NOTIFY_INTERRUPT_DATA notify;
    RtlZeroMemory(&notify, sizeof(notify));
    notify.InterruptType = DXGK_INTERRUPT_DISPLAYONLY_VSYNC;
    notify.DisplayOnlyVsync.VidPnTargetId = 0;
    ctx->DxgkInterface.DxgkCbNotifyInterrupt(ctx->DxgkHandle, &notify);
    if (ctx->DxgkInterface.DxgkCbQueueDpc) {
        ctx->DxgkInterface.DxgkCbQueueDpc(ctx->DxgkHandle);
    }
}

static NTSTATUS APIENTRY DispDdiAddDevice(
    _In_ CONST PDEVICE_OBJECT PhysicalDeviceObject,
    _Outptr_ PVOID *MiniportDeviceContext
) {
    UNREFERENCED_PARAMETER(PhysicalDeviceObject);
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(DISP_DEVICE_CONTEXT), MT6899_DISP_TAG);
    if (!ctx) return STATUS_NO_MEMORY;

    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->SourceVisible = TRUE;
    ctx->Rotation = D3DKMDT_VPPR_IDENTITY;
    ctx->RefreshRateHz = 120;
    ctx->BrightnessPct = 50;
    ctx->BrightnessEnabled = TRUE;
    ctx->OptLevel = DxgkBacklightOptimizationDynamic;
    ExInitializeFastMutex(&ctx->BrightMutex);
    *MiniportDeviceContext = ctx;
    DispLog("AddDevice ctx=%p", ctx);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiRemoveDevice(_In_ PVOID MiniportDeviceContext) {
    DispLog("RemoveDevice ctx=%p", MiniportDeviceContext);
    if (MiniportDeviceContext) {
        ExFreePoolWithTag(MiniportDeviceContext, MT6899_DISP_TAG);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiStartDevice(
    _In_ PVOID MiniportDeviceContext,
    _In_ PDXGK_START_INFO DxgkStartInfo,
    _In_ PDXGKRNL_INTERFACE DxgkInterface,
    _Out_ PULONG NumberOfVideoPresentSources,
    _Out_ PULONG NumberOfChildren
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)MiniportDeviceContext;
    UNREFERENCED_PARAMETER(DxgkStartInfo);

    DispLog("StartDevice enter Size=%u Ver=%u", DxgkInterface->Size, DxgkInterface->Version);
    RtlZeroMemory(&ctx->DxgkInterface, sizeof(ctx->DxgkInterface));
    SIZE_T copySz = (DxgkInterface->Size < sizeof(ctx->DxgkInterface)) ? DxgkInterface->Size : sizeof(ctx->DxgkInterface);
    RtlCopyMemory(&ctx->DxgkInterface, DxgkInterface, copySz);
    ctx->DxgkHandle = DxgkInterface->DeviceHandle;

    DXGK_DEVICE_INFO devInfo;
    RtlZeroMemory(&devInfo, sizeof(devInfo));
    NTSTATUS devInfoSt = ctx->DxgkInterface.DxgkCbGetDeviceInformation(ctx->DxgkHandle, &devInfo);
    if (NT_SUCCESS(devInfoSt)) {
        PCM_RESOURCE_LIST resList = devInfo.TranslatedResourceList;
        if (resList && resList->Count > 0) {
            ULONG memIdx = 0;
            PCM_FULL_RESOURCE_DESCRIPTOR full = &resList->List[0];
            for (ULONG i = 0; i < full->PartialResourceList.Count; i++) {
                PCM_PARTIAL_RESOURCE_DESCRIPTOR d = &full->PartialResourceList.PartialDescriptors[i];
                if (d->Type == CmResourceTypeMemory) {
                    PVOID mapped = MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
                    if (mapped) {
                        if (memIdx == 0) { ctx->Dsi0Base = (PUCHAR)mapped; ctx->Dsi0Len = d->u.Memory.Length; }
                        else if (memIdx == 1) { ctx->OvlBase = (PUCHAR)mapped; ctx->OvlLen = d->u.Memory.Length; }
                        else { MmUnmapIoSpace(mapped, d->u.Memory.Length); }
                        memIdx++;
                    }
                }
            }
        }
    }
    DispLog("StartDevice devInfo=0x%08X Dsi0=%p Ovl=%p", devInfoSt, ctx->Dsi0Base, ctx->OvlBase);

    RtlZeroMemory(&ctx->DispInfo, sizeof(ctx->DispInfo));
    ctx->DispInfo.Width = PANEL_WIDTH;
    ctx->DispInfo.Height = PANEL_HEIGHT;
    ctx->DispInfo.Pitch = PANEL_PITCH_BYTES;
    ctx->DispInfo.ColorFormat = D3DDDIFMT_A8R8G8B8;
    ctx->DispInfo.PhysicAddress.QuadPart = FALLBACK_FB_PHYS;
    ctx->DispInfo.TargetId = 0;
    ctx->DispInfo.AcpiId = 0;

    if (ctx->DxgkInterface.DxgkCbAcquirePostDisplayOwnership) {
        DXGK_DISPLAY_INFORMATION postInfo;
        RtlZeroMemory(&postInfo, sizeof(postInfo));
        NTSTATUS postSt = ctx->DxgkInterface.DxgkCbAcquirePostDisplayOwnership(ctx->DxgkHandle, &postInfo);
        DispLog("StartDevice postOwn=0x%08X %ux%u P=%u PA=0x%llX", postSt, postInfo.Width, postInfo.Height, postInfo.Pitch, postInfo.PhysicAddress.QuadPart);
        if (NT_SUCCESS(postSt) &&
            postInfo.Width > 0 && postInfo.Height > 0 && postInfo.PhysicAddress.QuadPart != 0) {
            ctx->DispInfo = postInfo;
            if (ctx->DispInfo.Pitch < PANEL_WIDTH * 4UL) {
                ctx->DispInfo.Pitch = PANEL_PITCH_BYTES;
            }
        }
    }

    ctx->FbSize = (SIZE_T)ctx->DispInfo.Pitch * (SIZE_T)ctx->DispInfo.Height;
    const char *fbMode = "WC";
    ctx->FbVa = (PUCHAR)MmMapIoSpaceEx(ctx->DispInfo.PhysicAddress, ctx->FbSize, PAGE_READWRITE | PAGE_WRITECOMBINE);
    if (!ctx->FbVa) {
        fbMode = "NC";
        ctx->FbVa = (PUCHAR)MmMapIoSpaceEx(ctx->DispInfo.PhysicAddress, ctx->FbSize, PAGE_READWRITE | PAGE_NOCACHE);
    }
    if (!ctx->FbVa) {
        fbMode = "WB";
        ctx->FbVa = (PUCHAR)MmMapIoSpaceEx(ctx->DispInfo.PhysicAddress, ctx->FbSize, PAGE_READWRITE);
    }
    if (!ctx->FbVa) {
        DispLog("StartDevice FbVa=NULL sz=0x%llX", (ULONGLONG)ctx->FbSize);
        return STATUS_NO_MEMORY;
    }
    DispLog("StartDevice FbVa=%p mode=%s", ctx->FbVa, fbMode);

    EnsureOvlAlphaBlend(ctx);

    InterlockedExchange(&ctx->VsyncEnabled, 0);
    ctx->VsyncTimer = ExAllocateTimer(DispVsyncTimerCb, ctx, EX_TIMER_HIGH_RESOLUTION);

    *NumberOfVideoPresentSources = 1;
    *NumberOfChildren = 1;
    DispLog("StartDevice OK timer=%p", ctx->VsyncTimer);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiStopDevice(_In_ PVOID MiniportDeviceContext) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)MiniportDeviceContext;
    DispLog("StopDevice ctx=%p", ctx);
    InterlockedExchange(&ctx->VsyncEnabled, 0);
    if (ctx->VsyncTimer) {
        ExDeleteTimer(ctx->VsyncTimer, TRUE, TRUE, NULL);
        ctx->VsyncTimer = NULL;
    }
    if (ctx->FbVa)     { MmUnmapIoSpace(ctx->FbVa, ctx->FbSize);      ctx->FbVa = NULL; }
    if (ctx->Dsi0Base) { MmUnmapIoSpace(ctx->Dsi0Base, ctx->Dsi0Len); ctx->Dsi0Base = NULL; }
    if (ctx->OvlBase)  { MmUnmapIoSpace(ctx->OvlBase, ctx->OvlLen);   ctx->OvlBase = NULL; }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiStopAndReleasePostDisplay(
    _In_ PVOID MiniportDeviceContext,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _Out_ PDXGK_DISPLAY_INFORMATION PostDisplayInfo
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)MiniportDeviceContext;
    UNREFERENCED_PARAMETER(TargetId);
    DispLog("StopAndReleasePostDisplay TargetId=%u", TargetId);
    if (PostDisplayInfo) {
        *PostDisplayInfo = ctx->DispInfo;
    }
    return DispDdiStopDevice(MiniportDeviceContext);
}

static NTSTATUS APIENTRY DispDdiDispatchIoRequest(
    _In_ PVOID MiniportDeviceContext,
    _In_ ULONG VidPnSourceId,
    _In_ PVIDEO_REQUEST_PACKET VideoRequestPacket
) {
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(VidPnSourceId);
    UNREFERENCED_PARAMETER(VideoRequestPacket);
    return STATUS_NOT_IMPLEMENTED;
}

static BOOLEAN APIENTRY DispDdiInterruptRoutine(_In_ PVOID MiniportDeviceContext, _In_ ULONG MessageNumber) {
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(MessageNumber);
    return FALSE;
}

static VOID APIENTRY DispDdiDpcRoutine(_In_ PVOID MiniportDeviceContext) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)MiniportDeviceContext;
    if (ctx && ctx->DxgkHandle && ctx->DxgkInterface.DxgkCbNotifyDpc) {
        ctx->DxgkInterface.DxgkCbNotifyDpc(ctx->DxgkHandle);
    }
}

static NTSTATUS APIENTRY DispDdiQueryChildRelations(
    _In_ PVOID MiniportDeviceContext,
    _Out_writes_bytes_(ChildRelationsSize) PDXGK_CHILD_DESCRIPTOR ChildRelations,
    _In_ ULONG ChildRelationsSize
) {
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    if (ChildRelationsSize < 2 * sizeof(DXGK_CHILD_DESCRIPTOR)) {
        DispLog("QueryChildRelations too small sz=%u need=%u", ChildRelationsSize, (ULONG)(2 * sizeof(DXGK_CHILD_DESCRIPTOR)));
        return STATUS_BUFFER_TOO_SMALL;
    }
    RtlZeroMemory(ChildRelations, ChildRelationsSize);
    ChildRelations[0].ChildDeviceType = TypeVideoOutput;
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.InterfaceTechnology = D3DKMDT_VOT_INTERNAL;
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.MonitorOrientationAwareness = D3DKMDT_MOA_NONE;
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.SupportsSdtvModes = FALSE;
    ChildRelations[0].ChildCapabilities.HpdAwareness = HpdAwarenessAlwaysConnected;
    ChildRelations[0].AcpiUid = 0;
    ChildRelations[0].ChildUid = 0;
    DispLog("QueryChildRelations OK sz=%u", ChildRelationsSize);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiQueryChildStatus(
    _In_ PVOID MiniportDeviceContext,
    _Inout_ PDXGK_CHILD_STATUS ChildStatus,
    _In_ BOOLEAN NonDestructiveOnly
) {
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(NonDestructiveOnly);
    if (ChildStatus->ChildUid != 0) return STATUS_INVALID_PARAMETER;
    if (ChildStatus->Type == StatusConnection) {
        ChildStatus->HotPlug.Connected = TRUE;
        return STATUS_SUCCESS;
    }
    if (ChildStatus->Type == StatusRotation) {
        ChildStatus->Rotation.Angle = 0;
        return STATUS_SUCCESS;
    }
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY DispDdiQueryDeviceDescriptor(
    _In_ PVOID MiniportDeviceContext,
    _In_ ULONG ChildUid,
    _Inout_ PDXGK_DEVICE_DESCRIPTOR DeviceDescriptor
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)MiniportDeviceContext;
    if (ChildUid != 0 || !DeviceDescriptor || !DeviceDescriptor->DescriptorBuffer ||
        DeviceDescriptor->DescriptorOffset > 0 || DeviceDescriptor->DescriptorLength == 0) {
        return STATUS_MONITOR_NO_MORE_DESCRIPTOR_DATA;
    }

    ULONG w = ctx->DispInfo.Width;
    ULONG h = ctx->DispInfo.Height;
    const ULONG hb = 16;
    const ULONG vb = 16;
    ULONG px120 = ((w + hb) * (h + vb) * 120UL + 5000UL) / 10000UL;
    ULONG px60  = ((w + hb) * (h + vb) * 60UL  + 5000UL) / 10000UL;

    UCHAR edid[128] = {
        0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00,
        0x36, 0x8B, 0x99, 0x68, 0x01, 0x00, 0x00, 0x00,
        0x01, 0x24, 0x01, 0x04, 0xA5, 0x07, 0x0F, 0x78,
        0x02, 0xEE, 0x91, 0xA3, 0x54, 0x4C, 0x99, 0x26,
        0x0F, 0x50, 0x54, 0x00, 0x00, 0x00, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
        // DTD #1: Preferred 1220x2712 @ 120 Hz
        (UCHAR)(px120 & 0xFF), (UCHAR)((px120 >> 8) & 0xFF),
        (UCHAR)(w & 0xFF), (UCHAR)(hb & 0xFF), (UCHAR)((((w >> 8) & 0x0F) << 4) | ((hb >> 8) & 0x0F)),
        (UCHAR)(h & 0xFF), (UCHAR)(vb & 0xFF), (UCHAR)((((h >> 8) & 0x0F) << 4) | ((vb >> 8) & 0x0F)),
        0x04, 0x04, 0x44, 0x00, 0x45, 0x9A, 0x00, 0x00, 0x00, 0x1E,
        // DTD #2: 1220x2712 @ 60 Hz
        (UCHAR)(px60 & 0xFF), (UCHAR)((px60 >> 8) & 0xFF),
        (UCHAR)(w & 0xFF), (UCHAR)(hb & 0xFF), (UCHAR)((((w >> 8) & 0x0F) << 4) | ((hb >> 8) & 0x0F)),
        (UCHAR)(h & 0xFF), (UCHAR)(vb & 0xFF), (UCHAR)((((h >> 8) & 0x0F) << 4) | ((vb >> 8) & 0x0F)),
        0x04, 0x04, 0x44, 0x00, 0x45, 0x9A, 0x00, 0x00, 0x00, 0x1E,
        // Descriptor #3: Monitor Name "MT6899 AMOLED"
        0x00, 0x00, 0x00, 0xFC, 0x00,
        'M', 'T', '6', '8', '9', '9', ' ', 'A', 'M', 'O', 'L', 'E', 'D',
        // Descriptor #4: Range Limits (48..120 Hz V, 30..255 kHz H, max pclk 420 MHz)
        0x00, 0x00, 0x00, 0xFD, 0x00,
        48, 120, 30, 255, 42, 0x00, 0x0A, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20,
        // Extension blocks & checksum
        0x00, 0x00
    };

    ULONG sum = 0;
    for (ULONG i = 0; i < 127; i++) {
        sum += edid[i];
    }
    edid[127] = (UCHAR)((256U - (sum & 0xFFU)) & 0xFFU);

    ULONG copyLen = (DeviceDescriptor->DescriptorLength < sizeof(edid)) ? DeviceDescriptor->DescriptorLength : sizeof(edid);
    RtlCopyMemory(DeviceDescriptor->DescriptorBuffer, edid, copyLen);
    DeviceDescriptor->DescriptorLength = copyLen;
    DispLog("QueryDeviceDescriptor EDID len=%u", copyLen);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiSetPowerState(
    _In_ PVOID MiniportDeviceContext,
    _In_ ULONG HardwareUid,
    _In_ DEVICE_POWER_STATE DevicePowerState,
    _In_ POWER_ACTION ActionType
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)MiniportDeviceContext;
    UNREFERENCED_PARAMETER(HardwareUid);
    UNREFERENCED_PARAMETER(ActionType);

    if (DevicePowerState == PowerDeviceD0) {
        EnsureOvlAlphaBlend(ctx);
        SetHardwareOledBrightness(ctx, ctx->BrightnessPct ? ctx->BrightnessPct : 50);
    } else if (DevicePowerState >= PowerDeviceD3) {
        WriteOledBr14(ctx, 0);
        ZeroFb(ctx);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiNotifyAcpiEvent(
    _In_ PVOID MiniportDeviceContext,
    _In_ DXGK_EVENT_TYPE EventType,
    _In_ ULONG Event,
    _In_ PVOID Argument,
    _Out_ PULONG AcpiFlags
) {
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(EventType);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Argument);
    if (AcpiFlags) *AcpiFlags = 0;
    return STATUS_SUCCESS;
}

static VOID APIENTRY DispDdiResetDevice(_In_ PVOID MiniportDeviceContext) {
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
}

static VOID APIENTRY DispDdiUnload(VOID) {
}

// --- Brightness Interface v2 ---
static VOID BrightRef(_In_ PVOID Context) { UNREFERENCED_PARAMETER(Context); }
static VOID BrightDeref(_In_ PVOID Context) { UNREFERENCED_PARAMETER(Context); }

static NTSTATUS BrightGetPossible(
    _In_ PVOID Context,
    _In_ ULONG BufferSize,
    _Out_ PUCHAR LevelCount,
    _Out_writes_bytes_(BufferSize) PUCHAR BrightnessLevels
) {
    UNREFERENCED_PARAMETER(Context);
    if (BufferSize < 101) {
        *LevelCount = 101;
        return STATUS_BUFFER_TOO_SMALL;
    }
    for (UCHAR i = 0; i <= 100; i++) {
        BrightnessLevels[i] = i;
    }
    *LevelCount = 101;
    return STATUS_SUCCESS;
}

static NTSTATUS BrightSet(_In_ PVOID Context, _In_ UCHAR Brightness) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)Context;
    DispLog("BrightSet %u", Brightness);
    SetHardwareOledBrightness(ctx, Brightness);
    return STATUS_SUCCESS;
}

static NTSTATUS BrightGet(_In_ PVOID Context, _Out_ PUCHAR Brightness) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)Context;
    *Brightness = ctx->BrightnessPct;
    return STATUS_SUCCESS;
}

static NTSTATUS BrightGetCaps(_In_ PVOID Context, _Out_ DXGK_BRIGHTNESS_CAPS *Caps) {
    UNREFERENCED_PARAMETER(Context);
    RtlZeroMemory(Caps, sizeof(*Caps));
    Caps->SmoothBrightness = 1;
    Caps->AdaptiveBrightness = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS BrightSetState(_In_ PVOID Context, _In_ DXGK_BRIGHTNESS_STATE *State) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)Context;
    ctx->BrightnessEnabled = (State->SmoothBrightness != 0);
    return STATUS_SUCCESS;
}

static NTSTATUS BrightSetOpt(_In_ PVOID Context, _In_ DXGK_BACKLIGHT_OPTIMIZATION_LEVEL Level) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)Context;
    ctx->OptLevel = Level;
    return STATUS_SUCCESS;
}

static NTSTATUS BrightGetReduction(_In_ PVOID Context, _Out_ DXGK_BACKLIGHT_INFO *Info) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)Context;
    RtlZeroMemory(Info, sizeof(*Info));
    Info->BacklightUsersetting = ctx->BrightnessPct;
    Info->BacklightEffective = ctx->BrightnessPct;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiQueryInterface(
    _In_ PVOID MiniportDeviceContext,
    _In_ PQUERY_INTERFACE QueryInterface
) {
    if (IsEqualGUID(QueryInterface->InterfaceType, &GUID_DEVINTERFACE_BRIGHTNESS_2) &&
        QueryInterface->Size >= sizeof(DXGK_BRIGHTNESS_INTERFACE_2) &&
        QueryInterface->Version >= DXGK_BRIGHTNESS_INTERFACE_VERSION_2) {
        PDXGK_BRIGHTNESS_INTERFACE_2 iface = (PDXGK_BRIGHTNESS_INTERFACE_2)QueryInterface->Interface;
        iface->Size = sizeof(DXGK_BRIGHTNESS_INTERFACE_2);
        iface->Version = DXGK_BRIGHTNESS_INTERFACE_VERSION_2;
        iface->Context = MiniportDeviceContext;
        iface->InterfaceReference = BrightRef;
        iface->InterfaceDereference = BrightDeref;
        iface->GetPossibleBrightness = BrightGetPossible;
        iface->SetBrightness = BrightSet;
        iface->GetBrightness = BrightGet;
        iface->GetBrightnessCaps = BrightGetCaps;
        iface->SetBrightnessState = BrightSetState;
        iface->SetBacklightOptimization = BrightSetOpt;
        iface->GetBacklightReduction = BrightGetReduction;
        return STATUS_SUCCESS;
    }
    if (IsEqualGUID(QueryInterface->InterfaceType, &GUID_DEVINTERFACE_BRIGHTNESS) &&
        QueryInterface->Size >= sizeof(DXGK_BRIGHTNESS_INTERFACE) &&
        QueryInterface->Version >= DXGK_BRIGHTNESS_INTERFACE_VERSION_1) {
        PDXGK_BRIGHTNESS_INTERFACE iface = (PDXGK_BRIGHTNESS_INTERFACE)QueryInterface->Interface;
        iface->Size = sizeof(DXGK_BRIGHTNESS_INTERFACE);
        iface->Version = DXGK_BRIGHTNESS_INTERFACE_VERSION_1;
        iface->Context = MiniportDeviceContext;
        iface->InterfaceReference = BrightRef;
        iface->InterfaceDereference = BrightDeref;
        iface->GetPossibleBrightness = BrightGetPossible;
        iface->SetBrightness = BrightSet;
        iface->GetBrightness = BrightGet;
        return STATUS_SUCCESS;
    }
    return STATUS_NOT_SUPPORTED;
}

static VOID APIENTRY DispDdiControlEtwLogging(
    _In_ BOOLEAN Enable,
    _In_ ULONG Flags,
    _In_ UCHAR Level
) {
    UNREFERENCED_PARAMETER(Enable);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Level);
}

static NTSTATUS APIENTRY DispDdiQueryAdapterInfo(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_QUERYADAPTERINFO *pQueryAdapterInfo
) {
    UNREFERENCED_PARAMETER(hAdapter);
    if (pQueryAdapterInfo->Type == DXGKQAITYPE_DRIVERCAPS) {
        DXGK_DRIVERCAPS *caps = (DXGK_DRIVERCAPS *)pQueryAdapterInfo->pOutputData;
        SIZE_T minCapsSize = FIELD_OFFSET(DXGK_DRIVERCAPS, SupportSurpriseRemovalInHibernation) + sizeof(BOOLEAN);
        if (pQueryAdapterInfo->OutputDataSize < minCapsSize) {
            DispLog("QueryAdapterInfo DRIVERCAPS too small sz=%u min=%u", pQueryAdapterInfo->OutputDataSize, (ULONG)minCapsSize);
            return STATUS_BUFFER_TOO_SMALL;
        }
        RtlZeroMemory(caps, pQueryAdapterInfo->OutputDataSize);
        caps->HighestAcceptableAddress.QuadPart = 0xFFFFFFFFFFFFFFFFULL;
        caps->MaxPointerWidth = 0;
        caps->MaxPointerHeight = 0;
        caps->PointerCaps.Value = 0;
        caps->WDDMVersion = DXGKDDI_WDDMv1_2;
        caps->SupportNonVGA = TRUE;
        caps->SupportSmoothRotation = TRUE;
        DispLog("QueryAdapterInfo DRIVERCAPS OK sz=%u", pQueryAdapterInfo->OutputDataSize);
        return STATUS_SUCCESS;
    }
    DispLog("QueryAdapterInfo Type=%u sz=%u -> NOT_SUPPORTED", pQueryAdapterInfo->Type, pQueryAdapterInfo->OutputDataSize);
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY DispDdiSetPalette(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_SETPALETTE *pSetPalette
) {
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pSetPalette);
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS APIENTRY DispDdiSetPointerPosition(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_SETPOINTERPOSITION *pSetPointerPosition
) {
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pSetPointerPosition);
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS APIENTRY DispDdiSetPointerShape(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_SETPOINTERSHAPE *pSetPointerShape
) {
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pSetPointerShape);
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS APIENTRY DispDdiEscape(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_ESCAPE *pEscape
) {
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pEscape);
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY DispDdiCollectDbgInfo(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_COLLECTDBGINFO *pCollectDbgInfo
) {
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pCollectDbgInfo);
    return STATUS_SUCCESS;
}

static VOID FillSourceMode(
    _In_ PDISP_DEVICE_CONTEXT Ctx,
    _Out_ D3DKMDT_VIDPN_SOURCE_MODE *Mode,
    _In_ BOOLEAN Landscape
) {
    ULONG w = Landscape ? Ctx->DispInfo.Height : Ctx->DispInfo.Width;
    ULONG h = Landscape ? Ctx->DispInfo.Width : Ctx->DispInfo.Height;
    RtlZeroMemory(&Mode->Format, sizeof(Mode->Format));
    Mode->Type = D3DKMDT_RMT_GRAPHICS;
    Mode->Format.Graphics.PrimSurfSize.cx = w;
    Mode->Format.Graphics.PrimSurfSize.cy = h;
    Mode->Format.Graphics.VisibleRegionSize.cx = w;
    Mode->Format.Graphics.VisibleRegionSize.cy = h;
    Mode->Format.Graphics.Stride = w * 4;
    Mode->Format.Graphics.PixelFormat = D3DDDIFMT_A8R8G8B8;
    Mode->Format.Graphics.ColorBasis = D3DKMDT_CB_SRGB;
    Mode->Format.Graphics.PixelValueAccessMode = D3DKMDT_PVAM_DIRECT;
}

static VOID FillTargetMode(
    _In_ PDISP_DEVICE_CONTEXT Ctx,
    _Out_ D3DKMDT_VIDPN_TARGET_MODE *Mode,
    _In_ ULONG RefreshHz,
    _In_ BOOLEAN Preferred
) {
    RtlZeroMemory(&Mode->VideoSignalInfo, sizeof(Mode->VideoSignalInfo));
    Mode->VideoSignalInfo.VideoStandard = D3DKMDT_VSS_OTHER;
    if (RefreshHz == 0) {
        Mode->VideoSignalInfo.TotalSize.cx = Ctx->DispInfo.Width;
        Mode->VideoSignalInfo.TotalSize.cy = Ctx->DispInfo.Height;
        Mode->VideoSignalInfo.ActiveSize.cx = Ctx->DispInfo.Width;
        Mode->VideoSignalInfo.ActiveSize.cy = Ctx->DispInfo.Height;
        Mode->VideoSignalInfo.VSyncFreq.Numerator = D3DKMDT_FREQUENCY_NOTSPECIFIED;
        Mode->VideoSignalInfo.VSyncFreq.Denominator = D3DKMDT_FREQUENCY_NOTSPECIFIED;
        Mode->VideoSignalInfo.HSyncFreq.Numerator = D3DKMDT_FREQUENCY_NOTSPECIFIED;
        Mode->VideoSignalInfo.HSyncFreq.Denominator = D3DKMDT_FREQUENCY_NOTSPECIFIED;
        Mode->VideoSignalInfo.PixelRate = D3DKMDT_FREQUENCY_NOTSPECIFIED;
    } else {
        ULONG totW = Ctx->DispInfo.Width + 16UL;
        ULONG totH = Ctx->DispInfo.Height + 16UL;
        Mode->VideoSignalInfo.TotalSize.cx = totW;
        Mode->VideoSignalInfo.TotalSize.cy = totH;
        Mode->VideoSignalInfo.ActiveSize.cx = Ctx->DispInfo.Width;
        Mode->VideoSignalInfo.ActiveSize.cy = Ctx->DispInfo.Height;
        Mode->VideoSignalInfo.VSyncFreq.Numerator = RefreshHz;
        Mode->VideoSignalInfo.VSyncFreq.Denominator = 1;
        Mode->VideoSignalInfo.HSyncFreq.Numerator = RefreshHz * totH;
        Mode->VideoSignalInfo.HSyncFreq.Denominator = 1;
        Mode->VideoSignalInfo.PixelRate = (SIZE_T)totW * totH * RefreshHz;
    }
    Mode->VideoSignalInfo.ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
    Mode->WireFormatAndPreference.Value = 0;
    Mode->Preference = Preferred ? D3DKMDT_MP_PREFERRED : D3DKMDT_MP_NOTPREFERRED;
}

static NTSTATUS APIENTRY DispDdiIsSupportedVidPn(
    _In_ CONST HANDLE hAdapter,
    _Inout_ DXGKARG_ISSUPPORTEDVIDPN *pIsSupportedVidPn
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)hAdapter;
    const DXGK_VIDPN_INTERFACE *vidPnIf = NULL;
    pIsSupportedVidPn->IsVidPnSupported = FALSE;

    if (pIsSupportedVidPn->hDesiredVidPn == 0) {
        pIsSupportedVidPn->IsVidPnSupported = TRUE;
        return STATUS_SUCCESS;
    }
    NTSTATUS st = ctx->DxgkInterface.DxgkCbQueryVidPnInterface(
        pIsSupportedVidPn->hDesiredVidPn,
        DXGK_VIDPN_INTERFACE_VERSION_V1,
        &vidPnIf
    );
    if (!NT_SUCCESS(st) || !vidPnIf) return st;

    D3DKMDT_HVIDPNTOPOLOGY hTopo = 0;
    const DXGK_VIDPNTOPOLOGY_INTERFACE *topoIf = NULL;
    st = vidPnIf->pfnGetTopology(pIsSupportedVidPn->hDesiredVidPn, &hTopo, &topoIf);
    if (!NT_SUCCESS(st)) return st;

    SIZE_T numPaths = 0;
    st = topoIf->pfnGetNumPaths(hTopo, &numPaths);
    if (NT_SUCCESS(st) && numPaths <= 1) {
        pIsSupportedVidPn->IsVidPnSupported = TRUE;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiRecommendFunctionalVidPn(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_RECOMMENDFUNCTIONALVIDPN *CONST pRec
) {
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pRec);
    return STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN;
}

static NTSTATUS APIENTRY DispDdiEnumVidPnCofuncModality(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_ENUMVIDPNCOFUNCMODALITY *CONST pEnum
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)hAdapter;
    DispLog("EnumVidPnCofuncModality pivot=%u", pEnum->EnumPivotType);
    const DXGK_VIDPN_INTERFACE *vidPnIf = NULL;
    NTSTATUS st = ctx->DxgkInterface.DxgkCbQueryVidPnInterface(
        pEnum->hConstrainingVidPn,
        DXGK_VIDPN_INTERFACE_VERSION_V1,
        &vidPnIf
    );
    if (!NT_SUCCESS(st) || !vidPnIf) return st;

    D3DKMDT_HVIDPNTOPOLOGY hTopo = 0;
    const DXGK_VIDPNTOPOLOGY_INTERFACE *topoIf = NULL;
    st = vidPnIf->pfnGetTopology(pEnum->hConstrainingVidPn, &hTopo, &topoIf);
    if (!NT_SUCCESS(st)) return st;

    const D3DKMDT_VIDPN_PRESENT_PATH *path = NULL;
    st = topoIf->pfnAcquireFirstPathInfo(hTopo, &path);
    while (NT_SUCCESS(st) && path) {
        {
            D3DKMDT_HVIDPNSOURCEMODESET hSrcSet = 0;
            const DXGK_VIDPNSOURCEMODESET_INTERFACE *srcIf = NULL;
            BOOLEAN needNewSrc = (pEnum->EnumPivotType != D3DKMDT_EPT_VIDPNSOURCE);
            if (NT_SUCCESS(vidPnIf->pfnAcquireSourceModeSet(pEnum->hConstrainingVidPn, path->VidPnSourceId, &hSrcSet, &srcIf))) {
                const D3DKMDT_VIDPN_SOURCE_MODE *pinned = NULL;
                NTSTATUS pinSt = srcIf->pfnAcquirePinnedModeInfo(hSrcSet, &pinned);
                if (NT_SUCCESS(pinSt) && pinned) {
                    needNewSrc = FALSE;
                    srcIf->pfnReleaseModeInfo(hSrcSet, pinned);
                }
                vidPnIf->pfnReleaseSourceModeSet(pEnum->hConstrainingVidPn, hSrcSet);
            }
            if (needNewSrc) {
                D3DKMDT_HVIDPNSOURCEMODESET hNewSet = 0;
                const DXGK_VIDPNSOURCEMODESET_INTERFACE *newIf = NULL;
                if (NT_SUCCESS(vidPnIf->pfnCreateNewSourceModeSet(pEnum->hConstrainingVidPn, path->VidPnSourceId, &hNewSet, &newIf))) {
                    for (ULONG m = 0; m < 2; m++) {
                        D3DKMDT_VIDPN_SOURCE_MODE *newMode = NULL;
                        if (NT_SUCCESS(newIf->pfnCreateNewModeInfo(hNewSet, &newMode))) {
                            FillSourceMode(ctx, newMode, (m == 1));
                            NTSTATUS addSt = newIf->pfnAddMode(hNewSet, newMode);
                            if (!NT_SUCCESS(addSt)) {
                                DispLog("AddSrcMode failed 0x%08X", addSt);
                                newIf->pfnReleaseModeInfo(hNewSet, newMode);
                            }
                        }
                    }
                    NTSTATUS assignSt = vidPnIf->pfnAssignSourceModeSet(pEnum->hConstrainingVidPn, path->VidPnSourceId, hNewSet);
                    if (!NT_SUCCESS(assignSt)) {
                        DispLog("AssignSrcSet failed 0x%08X", assignSt);
                        vidPnIf->pfnReleaseSourceModeSet(pEnum->hConstrainingVidPn, hNewSet);
                    }
                }
            }
        }

        if (pEnum->EnumPivotType != D3DKMDT_EPT_VIDPNTARGET) {
            D3DKMDT_HVIDPNTARGETMODESET hTgtSet = 0;
            const DXGK_VIDPNTARGETMODESET_INTERFACE *tgtIf = NULL;
            BOOLEAN needNewTgt = TRUE;
            if (NT_SUCCESS(vidPnIf->pfnAcquireTargetModeSet(pEnum->hConstrainingVidPn, path->VidPnTargetId, &hTgtSet, &tgtIf))) {
                const D3DKMDT_VIDPN_TARGET_MODE *pinned = NULL;
                NTSTATUS pinSt = tgtIf->pfnAcquirePinnedModeInfo(hTgtSet, &pinned);
                if (NT_SUCCESS(pinSt) && pinned) {
                    needNewTgt = FALSE;
                    tgtIf->pfnReleaseModeInfo(hTgtSet, pinned);
                }
                vidPnIf->pfnReleaseTargetModeSet(pEnum->hConstrainingVidPn, hTgtSet);
            }
            if (needNewTgt) {
                D3DKMDT_HVIDPNTARGETMODESET hNewSet = 0;
                const DXGK_VIDPNTARGETMODESET_INTERFACE *newIf = NULL;
                if (NT_SUCCESS(vidPnIf->pfnCreateNewTargetModeSet(pEnum->hConstrainingVidPn, path->VidPnTargetId, &hNewSet, &newIf))) {
                    static const ULONG kRates[2] = { 120UL, 60UL };
                    ULONG added = 0;
                    for (ULONG m = 0; m < 2; m++) {
                        D3DKMDT_VIDPN_TARGET_MODE *newMode = NULL;
                        if (NT_SUCCESS(newIf->pfnCreateNewModeInfo(hNewSet, &newMode))) {
                            FillTargetMode(ctx, newMode, kRates[m], (m == 0));
                            NTSTATUS addSt = newIf->pfnAddMode(hNewSet, newMode);
                            if (NT_SUCCESS(addSt)) {
                                added++;
                            } else {
                                DispLog("AddTgtMode(%u) failed 0x%08X", kRates[m], addSt);
                                newIf->pfnReleaseModeInfo(hNewSet, newMode);
                            }
                        }
                    }
                    if (added == 0) {
                        D3DKMDT_VIDPN_TARGET_MODE *fbMode = NULL;
                        if (NT_SUCCESS(newIf->pfnCreateNewModeInfo(hNewSet, &fbMode))) {
                            FillTargetMode(ctx, fbMode, 0, TRUE);
                            if (!NT_SUCCESS(newIf->pfnAddMode(hNewSet, fbMode))) {
                                newIf->pfnReleaseModeInfo(hNewSet, fbMode);
                            }
                        }
                    }
                    NTSTATUS assignSt = vidPnIf->pfnAssignTargetModeSet(pEnum->hConstrainingVidPn, path->VidPnTargetId, hNewSet);
                    if (!NT_SUCCESS(assignSt)) {
                        DispLog("AssignTgtSet failed 0x%08X", assignSt);
                        vidPnIf->pfnReleaseTargetModeSet(pEnum->hConstrainingVidPn, hNewSet);
                    }
                }
            }
        }

        D3DKMDT_VIDPN_PRESENT_PATH modPath = *path;
        BOOLEAN modified = FALSE;
        if (pEnum->EnumPivotType != D3DKMDT_EPT_SCALING &&
            path->ContentTransformation.Scaling == D3DKMDT_VPPS_UNPINNED) {
            RtlZeroMemory(&modPath.ContentTransformation.ScalingSupport, sizeof(modPath.ContentTransformation.ScalingSupport));
            modPath.ContentTransformation.ScalingSupport.Identity = 1;
            modified = TRUE;
        }
        if (pEnum->EnumPivotType != D3DKMDT_EPT_ROTATION &&
            path->ContentTransformation.Rotation == D3DKMDT_VPPR_UNPINNED) {
            RtlZeroMemory(&modPath.ContentTransformation.RotationSupport, sizeof(modPath.ContentTransformation.RotationSupport));
            modPath.ContentTransformation.RotationSupport.Identity = 1;
            modPath.ContentTransformation.RotationSupport.Rotate90 = 1;
            modPath.ContentTransformation.RotationSupport.Rotate180 = 1;
            modPath.ContentTransformation.RotationSupport.Rotate270 = 1;
            modified = TRUE;
        }
        if (modified) {
            NTSTATUS updSt = topoIf->pfnUpdatePathSupportInfo(hTopo, &modPath);
            if (!NT_SUCCESS(updSt)) {
                DispLog("UpdatePathSupportInfo failed 0x%08X", updSt);
            }
        }

        const D3DKMDT_VIDPN_PRESENT_PATH *nextPath = NULL;
        NTSTATUS nextSt = topoIf->pfnAcquireNextPathInfo(hTopo, path, &nextPath);
        topoIf->pfnReleasePathInfo(hTopo, path);
        path = nextPath;
        st = nextSt;
    }

    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiRecommendMonitorModes(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_RECOMMENDMONITORMODES *CONST pRecModes
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)hAdapter;
    static const ULONG kRates[2] = { 120UL, 60UL };
    NTSTATUS lastSt = STATUS_SUCCESS;

    for (ULONG m = 0; m < 2; m++) {
        D3DKMDT_MONITOR_SOURCE_MODE *mode = NULL;
        NTSTATUS st = pRecModes->pMonitorSourceModeSetInterface->pfnCreateNewModeInfo(
            pRecModes->hMonitorSourceModeSet,
            &mode
        );
        if (!NT_SUCCESS(st)) {
            if (m == 0) return st;
            break;
        }

        D3DKMDT_VIDPN_TARGET_MODE tMode;
        RtlZeroMemory(&tMode, sizeof(tMode));
        FillTargetMode(ctx, &tMode, kRates[m], (m == 0));
        mode->VideoSignalInfo = tMode.VideoSignalInfo;
        mode->ColorBasis = D3DKMDT_CB_SRGB;
        mode->ColorCoeffDynamicRanges.FirstChannel = 8;
        mode->ColorCoeffDynamicRanges.SecondChannel = 8;
        mode->ColorCoeffDynamicRanges.ThirdChannel = 8;
        mode->ColorCoeffDynamicRanges.FourthChannel = 8;
        mode->Origin = D3DKMDT_MCO_DRIVER;
        mode->Preference = (m == 0) ? D3DKMDT_MP_PREFERRED : D3DKMDT_MP_NOTPREFERRED;

        st = pRecModes->pMonitorSourceModeSetInterface->pfnAddMode(pRecModes->hMonitorSourceModeSet, mode);
        if (!NT_SUCCESS(st)) {
            pRecModes->pMonitorSourceModeSetInterface->pfnReleaseModeInfo(pRecModes->hMonitorSourceModeSet, mode);
        }
        if (m == 0) lastSt = st;
    }
    DispLog("RecommendMonitorModes st=0x%08X", lastSt);
    return lastSt;
}

static NTSTATUS APIENTRY DispDdiSetVidPnSourceVisibility(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_SETVIDPNSOURCEVISIBILITY *pVis
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)hAdapter;
    DispLog("SetVis %u", pVis->Visible);
    ctx->SourceVisible = pVis->Visible;
    if (!pVis->Visible) {
        ZeroFb(ctx);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiCommitVidPn(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_COMMITVIDPN *CONST pCommitVidPn
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)hAdapter;
    const DXGK_VIDPN_INTERFACE *vidPnIf = NULL;
    if (!NT_SUCCESS(ctx->DxgkInterface.DxgkCbQueryVidPnInterface(
            pCommitVidPn->hFunctionalVidPn,
            DXGK_VIDPN_INTERFACE_VERSION_V1,
            &vidPnIf))) {
        return STATUS_SUCCESS;
    }

    D3DKMDT_HVIDPNTOPOLOGY hTopo = 0;
    const DXGK_VIDPNTOPOLOGY_INTERFACE *topoIf = NULL;
    if (NT_SUCCESS(vidPnIf->pfnGetTopology(pCommitVidPn->hFunctionalVidPn, &hTopo, &topoIf))) {
        const D3DKMDT_VIDPN_PRESENT_PATH *path = NULL;
        if (NT_SUCCESS(topoIf->pfnAcquireFirstPathInfo(hTopo, &path)) && path) {
            ctx->Rotation = path->ContentTransformation.Rotation;

            D3DKMDT_HVIDPNTARGETMODESET hTgtSet = 0;
            const DXGK_VIDPNTARGETMODESET_INTERFACE *tgtIf = NULL;
            if (NT_SUCCESS(vidPnIf->pfnAcquireTargetModeSet(pCommitVidPn->hFunctionalVidPn, path->VidPnTargetId, &hTgtSet, &tgtIf))) {
                const D3DKMDT_VIDPN_TARGET_MODE *pinned = NULL;
                if (NT_SUCCESS(tgtIf->pfnAcquirePinnedModeInfo(hTgtSet, &pinned)) && pinned) {
                    if (pinned->VideoSignalInfo.VSyncFreq.Denominator != 0) {
                        ULONG hz = pinned->VideoSignalInfo.VSyncFreq.Numerator / pinned->VideoSignalInfo.VSyncFreq.Denominator;
                        if (hz == 60 || hz == 120) {
                            ctx->RefreshRateHz = hz;
                        }
                    }
                    tgtIf->pfnReleaseModeInfo(hTgtSet, pinned);
                }
                vidPnIf->pfnReleaseTargetModeSet(pCommitVidPn->hFunctionalVidPn, hTgtSet);
            }

            topoIf->pfnReleasePathInfo(hTopo, path);
        }
    }
    if (InterlockedCompareExchange(&ctx->VsyncEnabled, 0, 0) != 0) {
        ArmVsyncTimer(ctx);
    }
    DispLog("CommitVidPn rot=%u hz=%u", ctx->Rotation, ctx->RefreshRateHz);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiUpdateActiveVidPnPresentPath(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_UPDATEACTIVEVIDPNPRESENTPATH *CONST pUpdate
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)hAdapter;
    ctx->Rotation = pUpdate->VidPnPresentPathInfo.ContentTransformation.Rotation;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiControlInterrupt(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGK_INTERRUPT_TYPE InterruptType,
    _In_ BOOLEAN EnableInterrupt
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)hAdapter;
    if (InterruptType == DXGK_INTERRUPT_CRTC_VSYNC ||
        InterruptType == DXGK_INTERRUPT_DISPLAYONLY_VSYNC) {
        InterlockedExchange(&ctx->VsyncEnabled, EnableInterrupt ? 1 : 0);
        if (EnableInterrupt) {
            ArmVsyncTimer(ctx);
        } else if (ctx->VsyncTimer) {
            ExCancelTimer(ctx->VsyncTimer, NULL);
        }
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiGetScanLine(
    _In_ CONST HANDLE hAdapter,
    _Inout_ DXGKARG_GETSCANLINE *pGetScanLine
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)hAdapter;
    ULONG hz = (ctx->RefreshRateHz == 60UL) ? 60UL : 120UL;
    LARGE_INTEGER freq;
    LARGE_INTEGER cnt = KeQueryPerformanceCounter(&freq);
    if (freq.QuadPart > 0) {
        ULONGLONG us = ((ULONGLONG)cnt.QuadPart * 1000000ULL) / (ULONGLONG)freq.QuadPart;
        ULONGLONG periodUs = 1000000ULL / (ULONGLONG)hz;
        ULONGLONG phaseUs = us % periodUs;
        ULONG totalLines = ctx->DispInfo.Height;
        ULONG activeLines = (totalLines * 96UL) / 100UL;
        ULONG line = (ULONG)((phaseUs * (ULONGLONG)totalLines) / periodUs);
        if (line >= activeLines) {
            pGetScanLine->InVerticalBlank = TRUE;
            pGetScanLine->ScanLine = 0;
        } else {
            pGetScanLine->InVerticalBlank = FALSE;
            pGetScanLine->ScanLine = line;
        }
    } else {
        pGetScanLine->InVerticalBlank = FALSE;
        pGetScanLine->ScanLine = 0;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiQueryVidPnHWCapability(
    _In_ CONST HANDLE hAdapter,
    _Inout_ DXGKARG_QUERYVIDPNHWCAPABILITY *pCaps
) {
    UNREFERENCED_PARAMETER(hAdapter);
    pCaps->VidPnHWCaps.DriverRotation = 1;
    pCaps->VidPnHWCaps.DriverScaling = 0;
    pCaps->VidPnHWCaps.DriverCloning = 0;
    pCaps->VidPnHWCaps.DriverColorConvert = 1;
    pCaps->VidPnHWCaps.DriverLinkedAdapaterOutput = 0;
    pCaps->VidPnHWCaps.DriverRemoteDisplay = 0;
    return STATUS_SUCCESS;
}

static VOID BlitRowIdentity64(
    _Out_writes_(CountPx) PULONG Dst,
    _In_reads_(CountPx) CONST ULONG *Src,
    _In_ LONG CountPx
) {
    const ULONGLONG alphaMask = 0xFF000000FF000000ULL;

    while (CountPx > 0 && (((ULONG_PTR)Dst) & 15UL) != 0) {
        *Dst++ = *Src++ | 0xFF000000UL;
        CountPx--;
    }
    while (CountPx >= 16) {
        ULONGLONG t0, t1, t2, t3, t4, t5, t6, t7;
        __asm__ __volatile__(
            "prfm pldl1strm, [%9, #256]\n"
            "ldp %0, %1, [%9, #0]\n"
            "ldp %2, %3, [%9, #16]\n"
            "ldp %4, %5, [%9, #32]\n"
            "ldp %6, %7, [%9, #48]\n"
            "orr %0, %0, %10\n"
            "orr %1, %1, %10\n"
            "orr %2, %2, %10\n"
            "orr %3, %3, %10\n"
            "orr %4, %4, %10\n"
            "orr %5, %5, %10\n"
            "orr %6, %6, %10\n"
            "orr %7, %7, %10\n"
            "stnp %0, %1, [%8, #0]\n"
            "stnp %2, %3, [%8, #16]\n"
            "stnp %4, %5, [%8, #32]\n"
            "stnp %6, %7, [%8, #48]\n"
            : "=&r"(t0), "=&r"(t1), "=&r"(t2), "=&r"(t3),
              "=&r"(t4), "=&r"(t5), "=&r"(t6), "=&r"(t7)
            : "r"(Dst), "r"(Src), "r"(alphaMask)
            : "memory"
        );
        Dst += 16;
        Src += 16;
        CountPx -= 16;
    }
    while (CountPx >= 4) {
        ULONGLONG t0, t1;
        __asm__ __volatile__(
            "ldp %0, %1, [%3, #0]\n"
            "orr %0, %0, %4\n"
            "orr %1, %1, %4\n"
            "stnp %0, %1, [%2, #0]\n"
            : "=&r"(t0), "=&r"(t1)
            : "r"(Dst), "r"(Src), "r"(alphaMask)
            : "memory"
        );
        Dst += 4;
        Src += 4;
        CountPx -= 4;
    }
    while (CountPx > 0) {
        *Dst++ = *Src++ | 0xFF000000UL;
        CountPx--;
    }
}

static VOID BlitRowRev180(
    _Out_writes_(CountPx) PULONG Dst,
    _In_ CONST ULONG *SrcLast,
    _In_ LONG CountPx
) {
    const ULONGLONG alphaMask = 0xFF000000FF000000ULL;

    while (CountPx > 0 && (((ULONG_PTR)Dst) & 15UL) != 0) {
        *Dst++ = *SrcLast-- | 0xFF000000UL;
        CountPx--;
    }
    while (CountPx >= 4) {
        ULONGLONG p0 = ((ULONGLONG)SrcLast[0]) | ((ULONGLONG)SrcLast[-1] << 32) | alphaMask;
        ULONGLONG p1 = ((ULONGLONG)SrcLast[-2]) | ((ULONGLONG)SrcLast[-3] << 32) | alphaMask;
        __asm__ __volatile__(
            "stnp %0, %1, [%2, #0]\n"
            :
            : "r"(p0), "r"(p1), "r"(Dst)
            : "memory"
        );
        Dst += 4;
        SrcLast -= 4;
        CountPx -= 4;
    }
    while (CountPx > 0) {
        *Dst++ = *SrcLast-- | 0xFF000000UL;
        CountPx--;
    }
}

static VOID BlitRowTile8(
    _Out_writes_(CountPx) PULONG Dst,
    _In_reads_(CountPx) CONST ULONG *TileRow,
    _In_ LONG CountPx
) {
    while (CountPx > 0 && (((ULONG_PTR)Dst) & 15UL) != 0) {
        *Dst++ = *TileRow++;
        CountPx--;
    }
    while (CountPx >= 4) {
        ULONGLONG t0 = ((ULONGLONG)TileRow[0]) | ((ULONGLONG)TileRow[1] << 32);
        ULONGLONG t1 = ((ULONGLONG)TileRow[2]) | ((ULONGLONG)TileRow[3] << 32);
        __asm__ __volatile__(
            "stnp %0, %1, [%2, #0]\n"
            :
            : "r"(t0), "r"(t1), "r"(Dst)
            : "memory"
        );
        Dst += 4;
        TileRow += 4;
        CountPx -= 4;
    }
    while (CountPx > 0) {
        *Dst++ = *TileRow++;
        CountPx--;
    }
}

static VOID BlitRect(
    _In_ PDISP_DEVICE_CONTEXT Ctx,
    _In_ CONST DXGKARG_PRESENT_DISPLAYONLY *pPresent,
    _In_ D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Rotation,
    _In_ CONST RECT *r
) {
    if (!Ctx->FbVa || !pPresent->pSource) return;

    LONG W = (LONG)Ctx->DispInfo.Width;
    LONG H = (LONG)Ctx->DispInfo.Height;
    LONG dstStridePx = (LONG)(Ctx->DispInfo.Pitch / 4UL);
    LONG srcStridePx = pPresent->Pitch / 4L;
    CONST PULONG src = (CONST PULONG)pPresent->pSource;
    PULONG dst = (PULONG)Ctx->FbVa;

    switch (Rotation) {
    case D3DKMDT_VPPR_ROTATE90: {
        LONG x0 = (r->left > 0) ? r->left : 0;
        LONG x1 = (r->right < H) ? r->right : H;
        LONG y0 = (r->top > 0) ? r->top : 0;
        LONG y1 = (r->bottom < W) ? r->bottom : W;
        if (x0 >= x1 || y0 >= y1) return;
        for (LONG by = y0; by < y1; by += 8) {
            LONG ty1 = (by + 8 < y1) ? (by + 8) : y1;
            LONG twy = ty1 - by;
            LONG dxBase = (W - 1) - (ty1 - 1);
            for (LONG bx = x0; bx < x1; bx += 8) {
                LONG tx1 = (bx + 8 < x1) ? (bx + 8) : x1;
                LONG twx = tx1 - bx;
                ULONG tile[8][8];
                for (LONG c = 0; c < twy; c++) {
                    CONST ULONG *sRow = src + ((ty1 - 1) - c) * srcStridePx + bx;
                    for (LONG t = 0; t < twx; t++) {
                        tile[t][c] = sRow[t] | 0xFF000000UL;
                    }
                }
                for (LONG t = 0; t < twx; t++) {
                    BlitRowTile8(dst + (bx + t) * dstStridePx + dxBase, tile[t], twy);
                }
            }
        }
        break;
    }
    case D3DKMDT_VPPR_ROTATE180: {
        LONG x0 = (r->left > 0) ? r->left : 0;
        LONG x1 = (r->right < W) ? r->right : W;
        LONG y0 = (r->top > 0) ? r->top : 0;
        LONG y1 = (r->bottom < H) ? r->bottom : H;
        if (x0 >= x1 || y0 >= y1) return;
        for (LONG sy = y0; sy < y1; sy++) {
            CONST ULONG *sRow = src + sy * srcStridePx;
            PULONG dRow = dst + ((H - 1) - sy) * dstStridePx;
            BlitRowRev180(dRow + ((W - 1) - (x1 - 1)), sRow + (x1 - 1), x1 - x0);
        }
        break;
    }
    case D3DKMDT_VPPR_ROTATE270: {
        LONG x0 = (r->left > 0) ? r->left : 0;
        LONG x1 = (r->right < H) ? r->right : H;
        LONG y0 = (r->top > 0) ? r->top : 0;
        LONG y1 = (r->bottom < W) ? r->bottom : W;
        if (x0 >= x1 || y0 >= y1) return;
        for (LONG bx = x0; bx < x1; bx += 8) {
            LONG tx1 = (bx + 8 < x1) ? (bx + 8) : x1;
            LONG twx = tx1 - bx;
            LONG dyBase = (H - 1) - (tx1 - 1);
            for (LONG by = y0; by < y1; by += 8) {
                LONG ty1 = (by + 8 < y1) ? (by + 8) : y1;
                LONG twy = ty1 - by;
                ULONG tile[8][8];
                for (LONG sy = by; sy < ty1; sy++) {
                    CONST ULONG *sRow = src + sy * srcStridePx;
                    LONG c = sy - by;
                    for (LONG t = 0; t < twx; t++) {
                        tile[t][c] = sRow[(tx1 - 1) - t] | 0xFF000000UL;
                    }
                }
                for (LONG t = 0; t < twx; t++) {
                    BlitRowTile8(dst + (dyBase + t) * dstStridePx + by, tile[t], twy);
                }
            }
        }
        break;
    }
    default: {
        LONG x0 = (r->left > 0) ? r->left : 0;
        LONG x1 = (r->right < W) ? r->right : W;
        LONG y0 = (r->top > 0) ? r->top : 0;
        LONG y1 = (r->bottom < H) ? r->bottom : H;
        if (x0 >= x1 || y0 >= y1) return;
        for (LONG y = y0; y < y1; y++) {
            BlitRowIdentity64(dst + y * dstStridePx + x0, src + y * srcStridePx + x0, x1 - x0);
        }
        break;
    }
    }
}

static NTSTATUS APIENTRY DispDdiPresentDisplayOnly(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_PRESENT_DISPLAYONLY *pPresent
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)hAdapter;
    if (!ctx->LoggedPresent) {
        ctx->LoggedPresent = TRUE;
        DispLog("Present1 moves=%u dirty=%u pitch=%d", pPresent->NumMoves, pPresent->NumDirtyRects, pPresent->Pitch);
    }
    if (!ctx->FbVa || !ctx->SourceVisible) return STATUS_SUCCESS;

    D3DKMDT_VIDPN_PRESENT_PATH_ROTATION rot =
        pPresent->Flags.Rotate ? ctx->Rotation : D3DKMDT_VPPR_IDENTITY;
    if ((rot == D3DKMDT_VPPR_ROTATE90 || rot == D3DKMDT_VPPR_ROTATE270) &&
        pPresent->Pitch < (LONG)(ctx->DispInfo.Height * 4UL)) {
        rot = D3DKMDT_VPPR_IDENTITY;
    }

    if (pPresent->NumMoves > 0 && pPresent->pMoves) {
        for (ULONG i = 0; i < pPresent->NumMoves; i++) {
            BlitRect(ctx, pPresent, rot, &pPresent->pMoves[i].DestRect);
        }
    }
    if (pPresent->NumDirtyRects > 0 && pPresent->pDirtyRect) {
        for (ULONG i = 0; i < pPresent->NumDirtyRects; i++) {
            BlitRect(ctx, pPresent, rot, &pPresent->pDirtyRect[i]);
        }
    }
    __asm__ __volatile__("dsb ishst" ::: "memory");
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DispDdiSystemDisplayEnable(
    _In_ PVOID MiniportDeviceContext,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _In_ PDXGKARG_SYSTEM_DISPLAY_ENABLE_FLAGS Flags,
    _Out_ PUINT Width,
    _Out_ PUINT Height,
    _Out_ D3DDDIFORMAT *ColorFormat
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)MiniportDeviceContext;
    UNREFERENCED_PARAMETER(TargetId);
    UNREFERENCED_PARAMETER(Flags);
    ctx->Rotation = D3DKMDT_VPPR_IDENTITY;
    ctx->SourceVisible = TRUE;
    *Width = ctx->DispInfo.Width;
    *Height = ctx->DispInfo.Height;
    *ColorFormat = D3DDDIFMT_A8R8G8B8;
    return STATUS_SUCCESS;
}

static VOID APIENTRY DispDdiSystemDisplayWrite(
    _In_ PVOID MiniportDeviceContext,
    _In_reads_bytes_(SourceHeight * SourceStride) PVOID Source,
    _In_ UINT SourceWidth,
    _In_ UINT SourceHeight,
    _In_ UINT SourceStride,
    _In_ UINT PositionX,
    _In_ UINT PositionY
) {
    PDISP_DEVICE_CONTEXT ctx = (PDISP_DEVICE_CONTEXT)MiniportDeviceContext;
    if (!ctx->FbVa || !Source) return;

    UINT W = ctx->DispInfo.Width;
    UINT H = ctx->DispInfo.Height;
    UINT dstPitchPx = ctx->DispInfo.Pitch / 4U;
    UINT srcPitchPx = SourceStride / 4U;
    PULONG src = (PULONG)Source;
    PULONG dst = (PULONG)ctx->FbVa;

    for (UINT y = 0; y < SourceHeight && (PositionY + y) < H; y++) {
        for (UINT x = 0; x < SourceWidth && (PositionX + x) < W; x++) {
            *(volatile ULONG *)&dst[(PositionY + y) * dstPitchPx + (PositionX + x)] = src[y * srcPitchPx + x] | 0xFF000000UL;
        }
    }
}

static NTSTATUS APIENTRY DispDdiGetChildContainerId(
    _In_ PVOID MiniportDeviceContext,
    _In_ ULONG ChildUid,
    _Inout_ PDXGK_CHILD_CONTAINER_ID ContainerId
) {
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(ChildUid);
    UNREFERENCED_PARAMETER(ContainerId);
    return STATUS_NOT_IMPLEMENTED;
}

static NTSTATUS APIENTRY DispDdiNotifySurpriseRemoval(
    _In_ PVOID MiniportDeviceContext,
    _In_ DXGK_SURPRISE_REMOVAL_TYPE RemovalType
) {
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(RemovalType);
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath
) {
    KMDDOD_INITIALIZATION_DATA init;
    RtlZeroMemory(&init, sizeof(init));

    init.Version = DXGKDDI_INTERFACE_VERSION_WIN8;
    init.DxgkDdiAddDevice = DispDdiAddDevice;
    init.DxgkDdiStartDevice = DispDdiStartDevice;
    init.DxgkDdiStopDevice = DispDdiStopDevice;
    init.DxgkDdiRemoveDevice = DispDdiRemoveDevice;
    init.DxgkDdiDispatchIoRequest = DispDdiDispatchIoRequest;
    init.DxgkDdiInterruptRoutine = DispDdiInterruptRoutine;
    init.DxgkDdiDpcRoutine = DispDdiDpcRoutine;
    init.DxgkDdiQueryChildRelations = DispDdiQueryChildRelations;
    init.DxgkDdiQueryChildStatus = DispDdiQueryChildStatus;
    init.DxgkDdiQueryDeviceDescriptor = DispDdiQueryDeviceDescriptor;
    init.DxgkDdiSetPowerState = DispDdiSetPowerState;
    init.DxgkDdiNotifyAcpiEvent = DispDdiNotifyAcpiEvent;
    init.DxgkDdiResetDevice = DispDdiResetDevice;
    init.DxgkDdiUnload = DispDdiUnload;
    init.DxgkDdiQueryInterface = DispDdiQueryInterface;
    init.DxgkDdiControlEtwLogging = DispDdiControlEtwLogging;
    init.DxgkDdiQueryAdapterInfo = DispDdiQueryAdapterInfo;
    init.DxgkDdiSetPalette = DispDdiSetPalette;
    init.DxgkDdiSetPointerPosition = DispDdiSetPointerPosition;
    init.DxgkDdiSetPointerShape = DispDdiSetPointerShape;
    init.DxgkDdiEscape = DispDdiEscape;
    init.DxgkDdiCollectDbgInfo = DispDdiCollectDbgInfo;
    init.DxgkDdiIsSupportedVidPn = DispDdiIsSupportedVidPn;
    init.DxgkDdiRecommendFunctionalVidPn = DispDdiRecommendFunctionalVidPn;
    init.DxgkDdiEnumVidPnCofuncModality = DispDdiEnumVidPnCofuncModality;
    init.DxgkDdiSetVidPnSourceVisibility = DispDdiSetVidPnSourceVisibility;
    init.DxgkDdiCommitVidPn = DispDdiCommitVidPn;
    init.DxgkDdiUpdateActiveVidPnPresentPath = DispDdiUpdateActiveVidPnPresentPath;
    init.DxgkDdiRecommendMonitorModes = DispDdiRecommendMonitorModes;
    init.DxgkDdiGetScanLine = DispDdiGetScanLine;
    init.DxgkDdiControlInterrupt = DispDdiControlInterrupt;
    init.DxgkDdiQueryVidPnHWCapability = DispDdiQueryVidPnHWCapability;
    init.DxgkDdiPresentDisplayOnly = DispDdiPresentDisplayOnly;
    init.DxgkDdiStopDeviceAndReleasePostDisplayOwnership = DispDdiStopAndReleasePostDisplay;
    init.DxgkDdiSystemDisplayEnable = DispDdiSystemDisplayEnable;
    init.DxgkDdiSystemDisplayWrite = DispDdiSystemDisplayWrite;
    init.DxgkDdiGetChildContainerId = DispDdiGetChildContainerId;
    init.DxgkDdiNotifySurpriseRemoval = DispDdiNotifySurpriseRemoval;

    NTSTATUS st = DxgkInitializeDisplayOnlyDriver(DriverObject, RegistryPath, &init);
    DispLog("DriverEntry st=0x%08X", st);
    return st;
}
