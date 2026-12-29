#include <ntddk.h>
#include <stdarg.h>
#include <ntstrsafe.h>
#include <wdf.h>
#include <vhf.h>

#define MT6899_BTNS_TAG 'ntBM'

#define KP_STA_OFF      0x00
#define KP_MEM1_OFF     0x04
#define KP_MEM2_OFF     0x08

#define SPMI_PMIF_FALLBACK_PHYS 0x1CC04000ULL
#define SPMI_PMIF_FALLBACK_LEN  0x1000UL

#define PMIF_ACC_OFF     0x0800
#define PMIF_RDATA_OFF   0x0814
#define PMIF_VLD_CLR_OFF 0x0824
#define PMIF_STA_OFF     0x0828

#define HID_KEY_PRINTSCREEN 0x46U
#define HID_KEY_ESCAPE      0x29U

#define CHORD_WINDOW_TICKS  9U   // 9 * 20ms = 180ms
#define TAP_HOLD_TICKS      3U   // 3 * 20ms = 60ms
#define KEY_HOLD_TICKS      3U   // 3 * 20ms = 60ms

// HID Report Descriptor:
// Report ID 1: Consumer Control (Vol Up 0xE9, Vol Down 0xEA)
// Report ID 2: Generic Desktop System Control (System Power Down 0x81)
// Report ID 3: Generic Desktop Keyboard (Print Screen 0x46, Escape 0x29)
static const UCHAR g_BtnsHidReportDesc[] = {
    // Collection 1: Consumer Devices -> Consumer Control
    0x05, 0x0C,       // Usage Page (Consumer)
    0x09, 0x01,       // Usage (Consumer Control)
    0xA1, 0x01,       // Collection (Application)
    0x85, 0x01,       //   Report ID (1)
    0x15, 0x00,       //   Logical Minimum (0)
    0x25, 0x01,       //   Logical Maximum (1)
    0x75, 0x01,       //   Report Size (1)
    0x95, 0x02,       //   Report Count (2)
    0x09, 0xE9,       //   Usage (Volume Increment)
    0x09, 0xEA,       //   Usage (Volume Decrement)
    0x81, 0x02,       //   Input (Data,Var,Abs)
    0x75, 0x06,       //   Report Size (6)
    0x95, 0x01,       //   Report Count (1)
    0x81, 0x03,       //   Input (Const,Var,Abs)
    0xC0,             // End Collection

    // Collection 2: Generic Desktop -> System Control (Power Button)
    0x05, 0x01,       // Usage Page (Generic Desktop)
    0x09, 0x80,       // Usage (System Control)
    0xA1, 0x01,       // Collection (Application)
    0x85, 0x02,       //   Report ID (2)
    0x15, 0x00,       //   Logical Minimum (0)
    0x25, 0x01,       //   Logical Maximum (1)
    0x75, 0x01,       //   Report Size (1)
    0x95, 0x01,       //   Report Count (1)
    0x09, 0x81,       //   Usage (System Power Down)
    0x81, 0x02,       //   Input (Data,Var,Abs)
    0x75, 0x07,       //   Report Size (7)
    0x95, 0x01,       //   Report Count (1)
    0x81, 0x03,       //   Input (Const,Var,Abs)
    0xC0,             // End Collection

    // Collection 3: Generic Desktop -> Keyboard (Print Screen 0x46, Escape 0x29)
    0x05, 0x01,       // Usage Page (Generic Desktop)
    0x09, 0x06,       // Usage (Keyboard)
    0xA1, 0x01,       // Collection (Application)
    0x85, 0x03,       //   Report ID (3)
    0x05, 0x07,       //   Usage Page (Keyboard/Keypad)
    0x19, 0xE0,       //   Usage Minimum (Left Control)
    0x29, 0xE7,       //   Usage Maximum (Right GUI)
    0x15, 0x00,       //   Logical Minimum (0)
    0x25, 0x01,       //   Logical Maximum (1)
    0x75, 0x01,       //   Report Size (1)
    0x95, 0x08,       //   Report Count (8)
    0x81, 0x02,       //   Input (Data,Var,Abs) - Modifier byte
    0x95, 0x01,       //   Report Count (1)
    0x75, 0x08,       //   Report Size (8)
    0x81, 0x01,       //   Input (Const,Arr,Abs) - Reserved byte
    0x95, 0x06,       //   Report Count (6)
    0x75, 0x08,       //   Report Size (8)
    0x15, 0x00,       //   Logical Minimum (0)
    0x25, 0x65,       //   Logical Maximum (101)
    0x05, 0x07,       //   Usage Page (Keyboard/Keypad)
    0x19, 0x00,       //   Usage Minimum (0)
    0x29, 0x65,       //   Usage Maximum (101)
    0x81, 0x00,       //   Input (Data,Arr,Abs) - 6 Keycodes
    0xC0              // End Collection
};

typedef struct _BTNS_DEVICE_CONTEXT {
    WDFDEVICE   WdfDevice;
    VHFHANDLE   VhfHandle;

    PUCHAR      KpdBase;
    ULONG       KpdLen;
    PUCHAR      SpmiBase;
    ULONG       SpmiLen;

    ULONG       BaseMem1;
    ULONG       BaseMem2;
    BOOLEAN     SpmiKeysValid;

    ULONG       KeyLogCnt;
    ULONG       ComboLogCnt;

    KEVENT      StopEvent;
    PKTHREAD    PollThread;
} BTNS_DEVICE_CONTEXT, *PBTNS_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(BTNS_DEVICE_CONTEXT, GetBtnsContext);

static VOID BtnsLog(_In_z_ const char *Fmt, ...) {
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
    RtlInitUnicodeString(&path, L"\\SystemRoot\\mt6899btns.log");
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

static ULONG SpmiRead8(_In_ PUCHAR SpmiBase, _In_ UCHAR Slave, _In_ USHORT Reg) {
    if (!SpmiBase) return 0xFFFFFFFF;
    volatile ULONG *sta = (volatile ULONG *)(SpmiBase + PMIF_STA_OFF);
    volatile ULONG *acc = (volatile ULONG *)(SpmiBase + PMIF_ACC_OFF);
    volatile ULONG *rdata = (volatile ULONG *)(SpmiBase + PMIF_RDATA_OFF);
    volatile ULONG *vldClr = (volatile ULONG *)(SpmiBase + PMIF_VLD_CLR_OFF);

    if ((READ_REGISTER_ULONG(sta) & 0x0EU) == 0x0CU) {
        WRITE_REGISTER_ULONG(vldClr, 1);
    }
    for (int i = 0; i < 3000; i++) {
        if ((READ_REGISTER_ULONG(sta) & 0x0EU) == 0) break;
    }
    WRITE_REGISTER_ULONG(acc, 0xC0000000UL | ((ULONG)Slave << 24) | (ULONG)Reg);
    for (int i = 0; i < 6000; i++) {
        if ((READ_REGISTER_ULONG(sta) & 0x0EU) == 0x0CU) {
            ULONG val = READ_REGISTER_ULONG(rdata) & 0xFFUL;
            WRITE_REGISTER_ULONG(vldClr, 1);
            for (int j = 0; j < 1000; j++) {
                if ((READ_REGISTER_ULONG(sta) & 0x0EU) == 0) break;
            }
            return val;
        }
    }
    WRITE_REGISTER_ULONG(vldClr, 1);
    return 0xFFFFFFFF;
}

static VOID BtnsSubmitReport(_In_ VHFHANDLE Vhf, _In_ UCHAR ReportId, _In_ UCHAR Bits) {
    UCHAR buf[2] = { ReportId, Bits };
    HID_XFER_PACKET pkt;
    pkt.reportBuffer = buf;
    pkt.reportBufferLen = sizeof(buf);
    pkt.reportId = ReportId;
    (VOID)VhfReadReportSubmit(Vhf, &pkt);
}

static VOID BtnsSubmitKeyReport(_In_ VHFHANDLE Vhf, _In_ UCHAR KeyCode) {
    UCHAR buf[9] = { 3, 0, 0, KeyCode, 0, 0, 0, 0, 0 };
    HID_XFER_PACKET pkt;
    pkt.reportBuffer = buf;
    pkt.reportBufferLen = sizeof(buf);
    pkt.reportId = 3;
    (VOID)VhfReadReportSubmit(Vhf, &pkt);
}

static VOID BtnsPollWorker(_In_ PVOID StartContext) {
    PBTNS_DEVICE_CONTEXT ctx = (PBTNS_DEVICE_CONTEXT)StartContext;
    LARGE_INTEGER interval;
    interval.QuadPart = -200000LL; // 20ms

    UCHAR prevVol = 0;
    UCHAR prevPwr = 0;
    UCHAR prevKey = 0;
    UCHAR prevRaw = 0;
    ULONG ticks = 0;

    BOOLEAN comboLatched = FALSE;
    BOOLEAN pwrSent = FALSE;
    BOOLEAN vdnSent = FALSE;
    BOOLEAN vupSent = FALSE;
    ULONG pwrHoldTicks = 0;
    ULONG vdnHoldTicks = 0;
    ULONG vupHoldTicks = 0;
    ULONG pwrPulseTicks = 0;
    ULONG vdnPulseTicks = 0;
    ULONG vupPulseTicks = 0;
    UCHAR activeComboKey = 0;
    ULONG keyPulseTicks = 0;

    while (TRUE) {
        NTSTATUS waitSt = KeWaitForSingleObject(&ctx->StopEvent, Executive, KernelMode, FALSE, &interval);
        if (waitSt == STATUS_SUCCESS) {
            break;
        }

        BOOLEAN volUp = FALSE;
        BOOLEAN volDown = FALSE;
        BOOLEAN power = FALSE;
        ULONG pm1E = 0xFFFFFFFFUL;

        if (ctx->KpdBase) {
            ULONG m1 = READ_REGISTER_ULONG((volatile ULONG *)(ctx->KpdBase + KP_MEM1_OFF));
            ULONG m2 = READ_REGISTER_ULONG((volatile ULONG *)(ctx->KpdBase + KP_MEM2_OFF));
            ULONG d1 = m1 ^ ctx->BaseMem1;
            ULONG d2 = m2 ^ ctx->BaseMem2;
            if ((d1 & (1UL << 17)) != 0 || (d2 & (1UL << 1)) != 0) volUp = TRUE;
            if ((d1 & (1UL << 0)) != 0) volDown = TRUE;
            if ((d1 & (1UL << 8)) != 0) power = TRUE;
        }

        if (ctx->SpmiBase && ctx->SpmiKeysValid) {
            pm1E = SpmiRead8(ctx->SpmiBase, 4, 0x001E);
            if (pm1E <= 0xFFUL) {
                if ((pm1E & 0x02U) == 0) power = TRUE;
                if ((pm1E & 0x08U) == 0) volDown = TRUE;
                if ((pm1E & 0x10U) == 0) volUp = TRUE;
            }
        }

        // Ignore startup hold during first ~1 second
        if (ticks < 50) {
            ticks++;
            power = FALSE;
        }

        UCHAR curRaw = (UCHAR)((volUp ? 0x04U : 0U) | (volDown ? 0x02U : 0U) | (power ? 0x01U : 0U));
        if (curRaw != prevRaw) {
            prevRaw = curRaw;
            if (ctx->KeyLogCnt < 20UL) {
                ctx->KeyLogCnt++;
                BtnsLog("KeyState vup=%u vdn=%u pwr=%u pm1E=%02X",
                    volUp ? 1U : 0U, volDown ? 1U : 0U, power ? 1U : 0U, pm1E & 0xFFUL);
            }
        }

        BOOLEAN emitVup = FALSE;
        BOOLEAN emitVdn = FALSE;
        BOOLEAN emitPwr = FALSE;
        UCHAR curKey = 0;

        if (comboLatched) {
            if (!power && !volDown && !volUp) {
                comboLatched = FALSE;
            }
        } else if (power && volDown) {
            comboLatched = TRUE;
            pwrHoldTicks = 0;
            vdnHoldTicks = 0;
            vupHoldTicks = 0;
            pwrSent = FALSE;
            vdnSent = FALSE;
            vupSent = FALSE;
            pwrPulseTicks = 0;
            vdnPulseTicks = 0;
            vupPulseTicks = 0;
            activeComboKey = HID_KEY_PRINTSCREEN;
            keyPulseTicks = KEY_HOLD_TICKS;
            if (ctx->ComboLogCnt < 40UL) {
                ctx->ComboLogCnt++;
                BtnsLog("Combo: VolDown+Power -> PrintScreen");
            }
        } else if (power && volUp) {
            comboLatched = TRUE;
            pwrHoldTicks = 0;
            vdnHoldTicks = 0;
            vupHoldTicks = 0;
            pwrSent = FALSE;
            vdnSent = FALSE;
            vupSent = FALSE;
            pwrPulseTicks = 0;
            vdnPulseTicks = 0;
            vupPulseTicks = 0;
            activeComboKey = HID_KEY_ESCAPE;
            keyPulseTicks = KEY_HOLD_TICKS;
            if (ctx->ComboLogCnt < 40UL) {
                ctx->ComboLogCnt++;
                BtnsLog("Combo: VolUp+Power -> Escape");
            }
        } else {
            // Defer Power press up to CHORD_WINDOW_TICKS (180ms)
            if (power) {
                pwrHoldTicks++;
                if (pwrHoldTicks >= CHORD_WINDOW_TICKS) {
                    pwrSent = TRUE;
                }
                emitPwr = pwrSent;
            } else {
                if (!pwrSent && pwrHoldTicks > 0) {
                    pwrPulseTicks = TAP_HOLD_TICKS;
                }
                pwrHoldTicks = 0;
                pwrSent = FALSE;
            }

            // Defer VolDown press up to CHORD_WINDOW_TICKS (180ms)
            if (volDown) {
                vdnHoldTicks++;
                if (vdnHoldTicks >= CHORD_WINDOW_TICKS) {
                    vdnSent = TRUE;
                }
                emitVdn = vdnSent;
            } else {
                if (!vdnSent && vdnHoldTicks > 0) {
                    vdnPulseTicks = TAP_HOLD_TICKS;
                }
                vdnHoldTicks = 0;
                vdnSent = FALSE;
            }

            // Defer VolUp press up to CHORD_WINDOW_TICKS (180ms)
            if (volUp) {
                vupHoldTicks++;
                if (vupHoldTicks >= CHORD_WINDOW_TICKS) {
                    vupSent = TRUE;
                }
                emitVup = vupSent;
            } else {
                if (!vupSent && vupHoldTicks > 0) {
                    vupPulseTicks = TAP_HOLD_TICKS;
                }
                vupHoldTicks = 0;
                vupSent = FALSE;
            }
        }

        if (pwrPulseTicks > 0) {
            emitPwr = TRUE;
            pwrPulseTicks--;
        }
        if (vdnPulseTicks > 0) {
            emitVdn = TRUE;
            vdnPulseTicks--;
        }
        if (vupPulseTicks > 0) {
            emitVup = TRUE;
            vupPulseTicks--;
        }
        if (keyPulseTicks > 0) {
            curKey = activeComboKey;
            keyPulseTicks--;
        }

        UCHAR curVol = (UCHAR)((emitVup ? 0x01 : 0x00) | (emitVdn ? 0x02 : 0x00));
        UCHAR curPwr = (UCHAR)(emitPwr ? 0x01 : 0x00);

        if (ctx->VhfHandle) {
            if (curVol != prevVol) {
                prevVol = curVol;
                BtnsSubmitReport(ctx->VhfHandle, 1, curVol);
            }
            if (curPwr != prevPwr) {
                prevPwr = curPwr;
                BtnsSubmitReport(ctx->VhfHandle, 2, curPwr);
            }
            if (curKey != prevKey) {
                prevKey = curKey;
                BtnsSubmitKeyReport(ctx->VhfHandle, curKey);
            }
        }
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS BtnsEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    PBTNS_DEVICE_CONTEXT ctx = GetBtnsContext(Device);
    UNREFERENCED_PARAMETER(ResourcesRaw);

    ULONG memIdx = 0;
    ULONG count = WdfCmResourceListGetCount(ResourcesTranslated);
    for (ULONG i = 0; i < count; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeMemory) {
            PVOID mapped = MmMapIoSpaceEx(desc->u.Memory.Start, desc->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
            BtnsLog("Res memIdx=%u pa=0x%llX len=0x%X va=%p",
                memIdx, (ULONGLONG)desc->u.Memory.Start.QuadPart, desc->u.Memory.Length, mapped);
            if (mapped) {
                if (memIdx == 0) {
                    ctx->KpdBase = (PUCHAR)mapped;
                    ctx->KpdLen = desc->u.Memory.Length;
                } else if (memIdx == 1) {
                    ctx->SpmiBase = (PUCHAR)mapped;
                    ctx->SpmiLen = desc->u.Memory.Length;
                } else {
                    MmUnmapIoSpace(mapped, desc->u.Memory.Length);
                }
                memIdx++;
            }
        }
    }

    if (!ctx->SpmiBase) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = (LONGLONG)SPMI_PMIF_FALLBACK_PHYS;
        ctx->SpmiBase = (PUCHAR)MmMapIoSpaceEx(pa, SPMI_PMIF_FALLBACK_LEN, PAGE_READWRITE | PAGE_NOCACHE);
        if (ctx->SpmiBase) {
            ctx->SpmiLen = SPMI_PMIF_FALLBACK_LEN;
        }
        BtnsLog("SpmiFallback pa=0x%llX len=0x%X va=%p",
            SPMI_PMIF_FALLBACK_PHYS, SPMI_PMIF_FALLBACK_LEN, ctx->SpmiBase);
    }

    if (ctx->KpdBase) {
        ctx->BaseMem1 = READ_REGISTER_ULONG((volatile ULONG *)(ctx->KpdBase + KP_MEM1_OFF));
        ctx->BaseMem2 = READ_REGISTER_ULONG((volatile ULONG *)(ctx->KpdBase + KP_MEM2_OFF));
    }

    ULONG initPm1E = 0xFFFFFFFFUL;
    if (ctx->SpmiBase) {
        initPm1E = SpmiRead8(ctx->SpmiBase, 4, 0x001E);
        ctx->SpmiKeysValid = (initPm1E != 0xFFFFFFFFUL && (initPm1E & 0x1AU) != 0UL);
    }

    VHF_CONFIG vhfConfig;
    VHF_CONFIG_INIT(
        &vhfConfig,
        WdfDeviceWdmGetDeviceObject(Device),
        (USHORT)sizeof(g_BtnsHidReportDesc),
        (PUCHAR)g_BtnsHidReportDesc
    );
    vhfConfig.VhfClientContext = ctx;
    vhfConfig.VendorID = 0x18D1;
    vhfConfig.ProductID = 0x6899;
    vhfConfig.VersionNumber = 0x0120;

    NTSTATUS status = VhfCreate(&vhfConfig, &ctx->VhfHandle);
    if (!NT_SUCCESS(status)) {
        BtnsLog("PrepareHardware VhfCreate failed st=%08X", status);
        return status;
    }
    status = VhfStart(ctx->VhfHandle);
    BtnsLog("PrepareHardware kpd=%p spmi=%p baseM1=%08X baseM2=%08X initPm1E=%08X spmiValid=%u vhfSt=%08X",
        ctx->KpdBase, ctx->SpmiBase, ctx->BaseMem1, ctx->BaseMem2, initPm1E,
        ctx->SpmiKeysValid ? 1U : 0U, status);
    if (!NT_SUCCESS(status)) {
        VhfDelete(ctx->VhfHandle, TRUE);
        ctx->VhfHandle = NULL;
        return status;
    }

    HANDLE hThread = NULL;
    status = PsCreateSystemThread(&hThread, THREAD_ALL_ACCESS, NULL, NULL, NULL, BtnsPollWorker, ctx);
    if (NT_SUCCESS(status)) {
        ObReferenceObjectByHandle(hThread, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, (PVOID *)&ctx->PollThread, NULL);
        ZwClose(hThread);
    } else {
        BtnsLog("PsCreateSystemThread failed st=%08X", status);
    }

    return STATUS_SUCCESS;
}

static NTSTATUS BtnsEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    PBTNS_DEVICE_CONTEXT ctx = GetBtnsContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);

    KeSetEvent(&ctx->StopEvent, IO_NO_INCREMENT, FALSE);
    if (ctx->PollThread) {
        KeWaitForSingleObject(ctx->PollThread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(ctx->PollThread);
        ctx->PollThread = NULL;
    }

    if (ctx->VhfHandle) {
        VhfDelete(ctx->VhfHandle, TRUE);
        ctx->VhfHandle = NULL;
    }

    if (ctx->KpdBase) {
        MmUnmapIoSpace(ctx->KpdBase, ctx->KpdLen);
        ctx->KpdBase = NULL;
    }
    if (ctx->SpmiBase) {
        MmUnmapIoSpace(ctx->SpmiBase, ctx->SpmiLen);
        ctx->SpmiBase = NULL;
    }

    return STATUS_SUCCESS;
}

static NTSTATUS BtnsEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit
) {
    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDevicePrepareHardware = BtnsEvtPrepareHardware;
    pnpCallbacks.EvtDeviceReleaseHardware = BtnsEvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, BTNS_DEVICE_CONTEXT);

    WDFDEVICE device;
    NTSTATUS status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    PBTNS_DEVICE_CONTEXT ctx = GetBtnsContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;
    KeInitializeEvent(&ctx->StopEvent, NotificationEvent, FALSE);

    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath
) {
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, BtnsEvtDeviceAdd);
    NTSTATUS st = WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
    BtnsLog("DriverEntry v1.2.0.0 st=%08X", st);
    return st;
}
