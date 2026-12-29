#ifndef _MT6899_ULTRACHARGE_H_
#define _MT6899_ULTRACHARGE_H_

#include <ntddk.h>
#include "mt6899_hw.h"
#include "mt6899_batt_log.h"
#include "mt6899_bq28z610.h"
#include "mt6899_mt6375.h"
#include "mt6899_sc8581.h"
#include "mt6899_xiaomi_pd.h"

//
// MT6899 rodin UltraCharge (90W / 67W / 45W / 33W / 27W / 18W / 15W) Engine
// CRITICAL HARDWARE SAFETY:
//   GPIO 77 (mt6375_control_gpio) controls the external OVP load switch isolating
//   MT6375 (max VBUS_OV = 14.5V) from high-voltage USB-PD PPS (up to 20V).
//   - Set GPIO 77 = HIGH BEFORE requesting >10V PPS or enabling SC8581!
//   - NEVER clear GPIO 77 = LOW until SC8581 CHG_EN=0 AND VBUS < 6500 mV (or detached)!
//
#define UC_MT6375_CTRL_GPIO         77UL

#define UC_COOLDOWN_MS              15000ULL
#define UC_PPS_KEEPALIVE_MS         2500ULL
#define UC_LOG_INTERVAL_MS          2000ULL

typedef enum _UC_STATE {
    UC_IDLE = 0,
    UC_ATTACHED = 1,
    UC_BUCK_CHARGE = 2,
    UC_CP_ENTRY = 3,
    UC_CP_TUNE = 4,
    UC_CP_EXIT = 5,
    UC_OTG_HOST = 6
} UC_STATE;

typedef struct _ULTRACHARGE_CTX {
    volatile UCHAR *I2c10Base;
    volatile UCHAR *I2c5Base;
    volatile UCHAR *GpioBase;
    volatile UCHAR *U2PhyBase;
    volatile UCHAR *IppcPageBase;
    volatile UCHAR *XhciBase;
    PBATT_LOGGER    Log;

    BOOLEAN         Sc8581Present;
    UCHAR           Sc8581ChipId;
    BOOLEAN         Mt6375Isolated;
    BOOLEAN         PhyLoggedOnce;

    MT6375_PD_STATE Pd;
    UC_STATE        State;
    UCHAR           SelectedMode;       // SC8581_MODE_4_1 / SC8581_MODE_2_1
    UCHAR           SelectedCapIdx;     // index into Pd.Caps[]
    ULONG           ReqMv;
    ULONG           ReqMa;
    ULONG           EntryRetries;
    ULONG           CvHighCount;
    ULONG           TaperCount;
    ULONGLONG       CpRetryAfterMs;
    ULONGLONG       LastLogMs;
    BOOLEAN         ExitReturnToAttached;
    BOOLEAN         ForceMode21;

    volatile LONG   OtgForceMode;       // 0=Auto DRP, 1=Force ON, 2=Force OFF (Sink-only)
    ULONG           OtgDetachMissCount;
    ULONG           OtgFaultCount;
} ULTRACHARGE_CTX, *PULTRACHARGE_CTX;

static __inline const CHAR *UcStateName(_In_ UC_STATE St) {
    switch (St) {
    case UC_IDLE:        return "IDLE";
    case UC_ATTACHED:    return "ATTACHED";
    case UC_BUCK_CHARGE: return "BUCK";
    case UC_CP_ENTRY:    return "CP_ENTRY";
    case UC_CP_TUNE:     return "CP_TUNE";
    case UC_CP_EXIT:     return "CP_EXIT";
    case UC_OTG_HOST:    return "OTG_HOST";
    default:             return "UNK";
    }
}

static __inline VOID MtkLogXhciSnapshot(
    _In_opt_ volatile UCHAR *XhciBase,
    _In_z_ const CHAR *Tag,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!XhciBase) {
        BattLogWrite(Log, "XHCI[%s]: unmapped", Tag);
        return;
    }
    ULONG cap0 = MtkRegRead32(XhciBase, 0x00UL);
    ULONG capLen = cap0 & 0xFFUL;
    if (capLen < 0x10UL || capLen > 0x100UL) {
        BattLogWrite(Log, "XHCI[%s]: cap0=0x%08X (invalid capLen)", Tag, cap0);
        return;
    }
    ULONG usbCmd = MtkRegRead32(XhciBase, capLen + 0x00UL);
    ULONG usbSts = MtkRegRead32(XhciBase, capLen + 0x04UL);
    ULONG portSc1 = MtkRegRead32(XhciBase, capLen + 0x400UL);
    ULONG portSc2 = MtkRegRead32(XhciBase, capLen + 0x410UL);
    BattLogWrite(Log, "XHCI[%s]: cap0=0x%08X USBCMD=0x%08X USBSTS=0x%08X P1=0x%08X P2=0x%08X",
        Tag, cap0, usbCmd, usbSts, portSc1, portSc2);
}

static __inline VOID MtkUsbEnsureHostPhy(
    _In_opt_ volatile UCHAR *U2PhyBase,
    _In_opt_ volatile UCHAR *IppcPageBase,
    _Inout_opt_ PBOOLEAN LoggedOnce,
    _In_opt_ PBATT_LOGGER Log
) {
    BOOLEAN firstLog = (LoggedOnce && !(*LoggedOnce));
    if (IppcPageBase) {
        volatile UCHAR *ippc = IppcPageBase + MT6899_SSUSB_IPPC_OFF;
        ULONG pw0 = MtkRegRead32(ippc, 0x00UL);
        ULONG pw1 = MtkRegRead32(ippc, 0x04UL);
        ULONG sts = MtkRegRead32(ippc, 0x10UL);
        ULONG u2p = MtkRegRead32(ippc, 0x50UL);
        // Never touch IPPC+0x00 (SW_RST) live! Only clear IP_HOST_PDN and select Host on U2 port 0.
        ULONG newPw1 = pw1;
        ULONG newU2p = u2p;
        BOOLEAN changed = FALSE;
        if (pw1 != 0xFFFFFFFFUL && (pw1 & 1UL) != 0UL) {
            newPw1 = pw1 & ~1UL;
            MtkRegWrite32(ippc, 0x04UL, newPw1);
            changed = TRUE;
        }
        if (u2p != 0xFFFFFFFFUL && (u2p & 7UL) != 4UL) {
            newU2p = (u2p & ~7UL) | 4UL;
            MtkRegWrite32(ippc, 0x50UL, newU2p);
            changed = TRUE;
        }
        if (firstLog || changed) {
            BattLogWrite(Log, "SSUSB IPPC: pw0=0x%08X sts=0x%08X pw1=0x%08X->0x%08X u2p=0x%08X->0x%08X",
                pw0, sts, pw1, newPw1, u2p, newU2p);
        }
    } else if (firstLog) {
        BattLogWrite(Log, "SSUSB IPPC: unmapped");
    }

    if (U2PhyBase) {
        ULONG r300 = MtkRegRead32(U2PhyBase, 0x300UL);
        ULONG r304 = MtkRegRead32(U2PhyBase, 0x304UL);
        ULONG r314 = MtkRegRead32(U2PhyBase, 0x314UL);
        ULONG r318 = MtkRegRead32(U2PhyBase, 0x318UL);
        ULONG r320 = MtkRegRead32(U2PhyBase, 0x320UL);
        ULONG r368 = MtkRegRead32(U2PhyBase, 0x368UL);
        ULONG r36c = MtkRegRead32(U2PhyBase, 0x36CUL);
        if (r318 != 0xFFFFFFFFUL) {
            // Exact match to UsbPlatformDxe.c::Mt6899Usb2PhyHostInit() + phy-mtk-xsphy.ko::mtk_phy_power_on:
            // CRITICAL: BIT25 (0x02000000) in 0x318 is power-off (must be 0!); BIT20 (0x00100000) is OTG_VBUSCMP_EN;
            // BIT23 (0x00800000) is BC11_SW_EN (must be 0!); restore host defaults for r304/r314/r318[31:30,3:0].
            ULONG n300 = r300 | (1UL << 5);
            ULONG n304 = (r304 & ~((0x7UL << 12) | (0x7UL << 8))) | (4UL << 12) | (4UL << 8);
            ULONG n314 = (r314 & ~(0x7UL << 12)) | (1UL << 12);
            ULONG n318 = (r318 & ~(0xC2800000UL | 0x0000000FUL)) | 0x00100002UL;
            ULONG n320 = r320 & ~0x00000300UL;
            ULONG n368 = r368 & ~((1UL << 26) | (1UL << 18) | 0xC0UL);
            ULONG n36c = (r36c & ~((1UL << 16) | (1UL << 1))) | (1UL << 9) | (1UL << 5) | (1UL << 2);
            BOOLEAN changed = FALSE;
            if (r300 != 0xFFFFFFFFUL && n300 != r300) { MtkRegWrite32(U2PhyBase, 0x300UL, n300); changed = TRUE; }
            if (r304 != 0xFFFFFFFFUL && n304 != r304) { MtkRegWrite32(U2PhyBase, 0x304UL, n304); changed = TRUE; }
            if (r314 != 0xFFFFFFFFUL && n314 != r314) { MtkRegWrite32(U2PhyBase, 0x314UL, n314); changed = TRUE; }
            if (n318 != r318) { MtkRegWrite32(U2PhyBase, 0x318UL, n318); changed = TRUE; }
            if (r320 != 0xFFFFFFFFUL && n320 != r320) { MtkRegWrite32(U2PhyBase, 0x320UL, n320); changed = TRUE; }
            if (r368 != 0xFFFFFFFFUL && n368 != r368) { MtkRegWrite32(U2PhyBase, 0x368UL, n368); changed = TRUE; }
            if (r36c != 0xFFFFFFFFUL && n36c != r36c) { MtkRegWrite32(U2PhyBase, 0x36CUL, n36c); changed = TRUE; }
            if (firstLog || changed) {
                BattLogWrite(Log,
                    "U2PHY: r300=%08X->%08X r304=%08X->%08X r314=%08X->%08X r318=%08X->%08X r320=%08X->%08X r368=%08X->%08X r36c=%08X->%08X",
                    r300, n300, r304, n304, r314, n314, r318, n318, r320, n320, r368, n368, r36c, n36c);
            }
        } else if (firstLog) {
            BattLogWrite(Log, "U2PHY: clock-gated/unreadable (0xFFFFFFFF), skipping writes");
        }
    } else if (firstLog) {
        BattLogWrite(Log, "U2PHY: unmapped");
    }

    if (LoggedOnce) {
        *LoggedOnce = TRUE;
    }
}

static __inline VOID UcSetMt6375IsolateGpio(
    _Inout_ PULTRACHARGE_CTX Uc,
    _In_ BOOLEAN IsolateHigh
) {
    if (!Uc->GpioBase) return;
    MtkGpioSetMode(Uc->GpioBase, UC_MT6375_CTRL_GPIO, 0UL);
    MtkGpioSetDir(Uc->GpioBase, UC_MT6375_CTRL_GPIO, TRUE);
    MtkGpioSetOut(Uc->GpioBase, UC_MT6375_CTRL_GPIO, IsolateHigh);
    if (Uc->Mt6375Isolated != IsolateHigh) {
        BattLogWrite(Uc->Log, "UC: GPIO77 (MT6375 isolate) %u -> %u",
            Uc->Mt6375Isolated ? 1 : 0, IsolateHigh ? 1 : 0);
        Uc->Mt6375Isolated = IsolateHigh;
    }
}

static __inline VOID UcLogGpioPin(_In_ PULTRACHARGE_CTX Uc, _In_ ULONG Pin) {
    if (!Uc->GpioBase || Pin >= 240UL) return;
    ULONG modeOff = 0x0300UL + (Pin / 8UL) * 0x10UL;
    ULONG modeShift = (Pin % 8UL) * 4UL;
    ULONG mode = (MtkRegRead32(Uc->GpioBase, modeOff) >> modeShift) & 0xFUL;
    ULONG bit = 1UL << (Pin % 32UL);
    ULONG idx = (Pin / 32UL) * 0x10UL;
    ULONG dir = (MtkRegRead32(Uc->GpioBase, 0x0000UL + idx) & bit) ? 1UL : 0UL;
    ULONG dout = (MtkRegRead32(Uc->GpioBase, 0x0100UL + idx) & bit) ? 1UL : 0UL;
    ULONG din = (MtkRegRead32(Uc->GpioBase, 0x0200UL + idx) & bit) ? 1UL : 0UL;
    BattLogWrite(Uc->Log, "UC: GPIO%lu mode=%lu dir=%lu dout=%lu din=%lu", Pin, mode, dir, dout, din);
}

static __inline VOID UcTransition(_Inout_ PULTRACHARGE_CTX Uc, _In_ UC_STATE Next) {
    if (Uc->State != Next) {
        BattLogWrite(Uc->Log, "UC: state %s -> %s", UcStateName(Uc->State), UcStateName(Next));
        Uc->State = Next;
    }
}

static __inline ULONG UcRoundDown(_In_ ULONG Val, _In_ ULONG Step) {
    return (Val / Step) * Step;
}

static __inline ULONG UcClamp(_In_ ULONG Val, _In_ ULONG MinVal, _In_ ULONG MaxVal) {
    if (Val < MinVal) return MinVal;
    if (Val > MaxVal) return MaxVal;
    return Val;
}

// JEITA + thermal target FCC (mA) from live BQ28Z610 TempDeciC (0.1 degC)
static __inline ULONG UcComputeTargetFccMa(_In_ LONG TempDeciC, _Out_ PULONG OutCvMv) {
    *OutCvMv = 4480UL;
    if (TempDeciC < 0L || TempDeciC >= 550L) {
        *OutCvMv = 4100UL;
        return 0UL; // HARD STOP ALL CHARGING (PowerPath-only)
    }
    if (TempDeciC < 100L) {
        return 1500UL;
    }
    if (TempDeciC < 150L) {
        return 3500UL;
    }
    if (TempDeciC >= 520L) {
        *OutCvMv = 4100UL; // Factory jeita_fv_cfg_gl (0x1004 = 4100mV)
        return 1500UL;
    }
    if (TempDeciC >= 480L) {
        *OutCvMv = 4100UL; // Factory jeita_fv_cfg_gl (0x1004 = 4100mV)
        return 2500UL;
    }
    if (TempDeciC < 410L) {
        return 15600UL; // Full 90W / 67W / 45W UltraCharge
    }
    if (TempDeciC < 430L) {
        return 12000UL; // ~55-67W
    }
    if (TempDeciC < 450L) {
        return 9000UL;  // ~40-45W
    }
    if (TempDeciC < 465L) {
        return 6000UL;  // ~27-30W
    }
    return 4500UL;      // 46.5..48.0C: ~20W 2:1 CP
}

// Enforce JEITA CV cutoff without pulling VSYS below VBAT (prevents -9W battery drain on MT6375 when VBAT > 4100mV at >=48C)
static __inline VOID UcResolveBuckPowerPath(
    _In_opt_ const BATT_TELEMETRY *Batt,
    _In_ ULONG TargetFccMa,
    _In_ ULONG JeitaCvMv,
    _Out_ PBOOLEAN OutChgEn,
    _Out_ PULONG OutRegCvMv
) {
    BOOLEAN allowChg = (TargetFccMa > 0UL) && (!Batt || !Batt->ValidHardware || Batt->RsocPct < 100UL);
    ULONG regCv = JeitaCvMv;
    if (Batt && Batt->ValidHardware && Batt->VoltageMv >= JeitaCvMv) {
        // Battery is already at/above JEITA CV: disable charging (CHG_EN=0) but keep BUCK CV > VBAT
        // so MT6375 PowerPath powers Windows from VBUS at ibat ~= 0mA instead of draining the battery!
        allowChg = FALSE;
        regCv = UcClamp(Batt->VoltageMv + 150UL, JeitaCvMv, 4480UL);
    } else if (!allowChg && Batt && Batt->ValidHardware && Batt->VoltageMv > 3000UL) {
        regCv = UcClamp(Batt->VoltageMv + 150UL, JeitaCvMv, 4480UL);
    }
    *OutChgEn = allowChg;
    *OutRegCvMv = regCv;
}

static __inline BOOLEAN UcSelectBestCap(
    _In_ PULTRACHARGE_CTX Uc,
    _In_ const BATT_TELEMETRY *Batt,
    _In_ ULONG TargetFccMa,
    _Out_ PBOOLEAN OutUseCp,
    _Out_ PUCHAR OutMode,
    _Out_ PUCHAR OutCapIdx
) {
    *OutUseCp = FALSE;
    *OutMode = SC8581_MODE_2_1;
    *OutCapIdx = 0;

    if (!Uc->Pd.CapsValid || Uc->Pd.CapCount == 0) {
        return FALSE;
    }

    BOOLEAN allowCp =
        Uc->Sc8581Present &&
        Uc->GpioBase != NULL &&
        (BattTickMs() >= Uc->CpRetryAfterMs) &&
        (Batt->TempDeciC >= 150L && Batt->TempDeciC < 475L) &&
        (Batt->VoltageMv > 3000UL && Batt->VoltageMv < 4420UL) &&
        (Batt->RsocPct < 92UL) &&
        (TargetFccMa >= 3500UL);

    if (allowCp) {
        // 1. Prefer 4:1 (20V PPS -> 90W / 80W / 65W / 45W) if thermal budget allows
        if (!Uc->ForceMode21 && TargetFccMa >= 6000UL) {
            BOOLEAN found41 = FALSE;
            UCHAR bestIdx = 0;
            ULONG bestPower = 0;
            for (UCHAR i = 0; i < Uc->Pd.CapCount; i++) {
                const PD_CAP_ENTRY *c = &Uc->Pd.Caps[i];
                if (c->IsPps && c->MaxMv >= 18000UL && c->MinMv <= 16000UL && c->MaxMa >= 1500UL) {
                    if (c->MaxPowerMw > bestPower) {
                        bestPower = c->MaxPowerMw;
                        bestIdx = i;
                        found41 = TRUE;
                    }
                }
            }
            if (found41) {
                *OutUseCp = TRUE;
                *OutMode = SC8581_MODE_4_1;
                *OutCapIdx = bestIdx;
                return TRUE;
            }
        }

        // 2. Else prefer 2:1 (9-11V PPS -> 67W / 55W / 45W / 33W)
        BOOLEAN found21 = FALSE;
        UCHAR bestIdx = 0;
        ULONG bestMa = 0;
        for (UCHAR i = 0; i < Uc->Pd.CapCount; i++) {
            const PD_CAP_ENTRY *c = &Uc->Pd.Caps[i];
            if (c->IsPps && c->MaxMv >= 9000UL && c->MinMv <= 7500UL && c->MaxMa >= 1500UL) {
                if (c->MaxMa > bestMa) {
                    bestMa = c->MaxMa;
                    bestIdx = i;
                    found21 = TRUE;
                }
            }
        }
        if (found21) {
            *OutUseCp = TRUE;
            *OutMode = SC8581_MODE_2_1;
            *OutCapIdx = bestIdx;
            return TRUE;
        }
    }

    // 3. Fallback: best Fixed PDO <= 9000 mV (9V/3A 27W, 9V/2A 18W, 5V/3A 15W) for MT6375 Buck
    BOOLEAN foundFix = FALSE;
    UCHAR bestIdx = 0;
    ULONG bestPower = 0;
    for (UCHAR i = 0; i < Uc->Pd.CapCount; i++) {
        const PD_CAP_ENTRY *c = &Uc->Pd.Caps[i];
        if (!c->IsPps && c->MaxMv >= 4800UL && c->MaxMv <= 9200UL) {
            if (c->MaxPowerMw > bestPower) {
                bestPower = c->MaxPowerMw;
                bestIdx = i;
                foundFix = TRUE;
            }
        }
    }
    if (foundFix) {
        *OutUseCp = FALSE;
        *OutCapIdx = bestIdx;
        return TRUE;
    }
    return FALSE;
}

static __inline VOID UcSyncTelemetryToBatt(
    _In_ const ULTRACHARGE_CTX *Uc,
    _Inout_ PBATT_TELEMETRY Batt,
    _In_ BOOLEAN PolCc2,
    _In_ UCHAR CcStat,
    _In_ UCHAR RoleCtrl,
    _In_ UCHAR Pwr9f,
    _In_ UCHAR Stat0,
    _In_ UCHAR IcStat,
    _In_ ULONG TargetFccMa
) {
    Batt->PolarityCc2 = PolCc2;
    Batt->PdContractActive = Uc->Pd.PdContractActive;
    Batt->ActiveIsPps = Uc->Pd.ActiveIsPps;
    Batt->XiaomiAuthVerified = Uc->Pd.XiaomiAuthVerified;
    Batt->Sc8581Present = Uc->Sc8581Present;
    Batt->UcState = (UCHAR)Uc->State;
    Batt->ActiveObjPos = Uc->Pd.ActiveObjPos;
    UCHAR cnt = (Uc->Pd.CapCount <= PD_MAX_CAPS) ? Uc->Pd.CapCount : PD_MAX_CAPS;
    Batt->CapCount = cnt;
    Batt->CcStatus = CcStat;
    Batt->RoleCtrl = RoleCtrl;
    Batt->PowerStatus9F = Pwr9f;
    Batt->ChgStat0 = Stat0;
    Batt->IcStat = IcStat;
    Batt->AdapterId = Uc->Pd.AdapterId;
    Batt->ActiveReqMv = Uc->Pd.ActiveReqMv;
    Batt->ActiveReqMa = Uc->Pd.ActiveReqMa;
    Batt->TargetFccMa = TargetFccMa;
    for (UCHAR i = 0; i < 7U; i++) {
        Batt->RawPdos[i] = (i < cnt) ? Uc->Pd.Caps[i].RawPdo : 0UL;
    }
}

static __inline VOID UcDoSafeExit(
    _Inout_ PULTRACHARGE_CTX Uc,
    _In_opt_ const BATT_TELEMETRY *Batt,
    _In_ BOOLEAN ReenableBuck
) {
    if (Uc->State == UC_OTG_HOST) {
        if (Uc->I2c5Base) {
            Mt6375DisableOtg(Uc->I2c5Base, Uc->Log);
            (VOID)Mt6375SetBoostParam(Uc->I2c5Base, FALSE, Uc->Log);
            for (ULONG i = 0; i < 8; i++) {
                if (PdReadVbusMv(Uc->I2c5Base) < 1000UL) break;
                MtkDelayMs(20);
            }
            if (ReenableBuck && InterlockedCompareExchange(&Uc->OtgForceMode, 0, 0) != 2L) {
                PdStartDrpToggle(Uc->I2c5Base, Uc->Log);
            }
        }
        Uc->OtgDetachMissCount = 0;
        Uc->OtgFaultCount = 0;
        return;
    }

    // 1. Disable SC8581 Charge Pump immediately and restore safe 22V-OVP idle config
    if (Uc->Sc8581Present && Uc->I2c10Base) {
        Sc8581EnableCharge(Uc->I2c10Base, FALSE, Uc->Log);
        MtkDelayMs(100);
        Sc8581ConfigureMode(Uc->I2c10Base, SC8581_MODE_4_1, 4500UL, Uc->Log);
    }

    // 2. Drop adapter back to safe 5V Fixed PD if still attached
    // Use SC8581 VBUS_ADC when GPIO 77 isolates MT6375 so we never skip dropping back to 5V!
    ULONG cpVbusMv = 0;
    if (Uc->Mt6375Isolated && Uc->Sc8581Present && Uc->I2c10Base) {
        SC8581_TELEMETRY cpPre;
        if (Sc8581ReadTelemetry(Uc->I2c10Base, &cpPre)) {
            cpVbusMv = cpPre.VbusMv;
        }
    }
    BOOLEAN attached = PdIsAttachedEx(Uc->I2c5Base, Uc->Mt6375Isolated, cpVbusMv, NULL, NULL, NULL, NULL);
    if (attached && Uc->Pd.CapsValid) {
        const PD_CAP_ENTRY *c0 = &Uc->Pd.Caps[0];
        ULONG opMa = (c0->MaxMa > 0 && c0->MaxMa <= 3000UL) ? c0->MaxMa : 3000UL;
        PdRequestFixed(Uc->I2c5Base, &Uc->Pd, 1, opMa, opMa, Uc->Log);
    }

    // 3. Poll VBUS until < 6500 mV (or detached) up to 800 ms BEFORE clearing GPIO 77!
    ULONG vbusMv = 0;
    BOOLEAN safeToRelease = !attached;
    for (ULONG iter = 0; iter < 16; iter++) {
        SC8581_TELEMETRY cp;
        ULONG loopCpVbus = 0;
        BOOLEAN haveCp = FALSE;
        if (Uc->Sc8581Present && Uc->I2c10Base && Sc8581ReadTelemetry(Uc->I2c10Base, &cp) && cp.VbusMv > 0) {
            loopCpVbus = cp.VbusMv;
            haveCp = TRUE;
        }
        attached = PdIsAttachedEx(Uc->I2c5Base, Uc->Mt6375Isolated, loopCpVbus, NULL, NULL, NULL, NULL);
        if (!attached) {
            safeToRelease = TRUE;
            break;
        }
        vbusMv = haveCp ? loopCpVbus : PdReadVbusMv(Uc->I2c5Base);
        if (vbusMv > 0 && vbusMv < 6500UL) {
            safeToRelease = TRUE;
            break;
        }
        MtkDelayMs(50);
    }

    // 4. ONLY release GPIO 77 when safe (< 6500 mV or detached) — never expose MT6375 to 20V!
    if (safeToRelease || vbusMv < 11500UL) {
        if (!safeToRelease) {
            BattLogWrite(Uc->Log, "UC: WARNING VBUS=%lumV still >=6.5V on exit, releasing GPIO77 (<11.5V)", vbusMv);
        }
        UcSetMt6375IsolateGpio(Uc, FALSE);
        // 5. Re-enable MT6375 Buck Charger
        if (ReenableBuck && Uc->I2c5Base) {
            LONG tempDeciC = Batt ? Batt->TempDeciC : 300L;
            ULONG cvMv = 4480UL;
            ULONG fccMa = UcComputeTargetFccMa(tempDeciC, &cvMv);
            BOOLEAN chgEn = FALSE;
            ULONG regCvMv = cvMv;
            UcResolveBuckPowerPath(Batt, fccMa, cvMv, &chgEn, &regCvMv);
            ULONG ichgMa = (fccMa >= 2500UL) ? 2500UL : ((fccMa >= 300UL) ? fccMa : 300UL);
            Mt6375SetBuckMode(Uc->I2c5Base, TRUE, chgEn, 2000UL, ichgMa, regCvMv, 4500UL);
        }
    } else {
        BattLogWrite(Uc->Log, "UC: SAFETY HOLD GPIO77=1 because VBUS=%lumV (>=11.5V)!", vbusMv);
    }

    Uc->CvHighCount = 0;
    Uc->TaperCount = 0;
}

static __inline VOID UcInit(
    _Inout_ PULTRACHARGE_CTX Uc,
    _In_opt_ volatile UCHAR *I2c10Base,
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_opt_ volatile UCHAR *GpioBase,
    _In_opt_ volatile UCHAR *U2PhyBase,
    _In_opt_ volatile UCHAR *IppcPageBase,
    _In_opt_ volatile UCHAR *XhciBase,
    _In_opt_ PBATT_LOGGER Log
) {
    RtlZeroMemory(Uc, sizeof(*Uc));
    Uc->I2c10Base = I2c10Base;
    Uc->I2c5Base = I2c5Base;
    Uc->GpioBase = GpioBase;
    Uc->U2PhyBase = U2PhyBase;
    Uc->IppcPageBase = IppcPageBase;
    Uc->XhciBase = XhciBase;
    Uc->Log = Log;
    Uc->State = UC_IDLE;

    // Ensure SSUSB IPPC & U2PHY are in clean powered-on Host mode (BIT25=0, BIT20=1, BIT23=0)
    MtkUsbEnsureHostPhy(U2PhyBase, IppcPageBase, &Uc->PhyLoggedOnce, Log);
    MtkLogXhciSnapshot(XhciBase, "INIT_PRE", Log);

    // Ensure GPIO 77 starts low unless VBUS is unexpectedly high
    ULONG bootVbusMv = 0;
    BOOLEAN bootOtgWasOn = FALSE;
    BOOLEAN pwrRdy = FALSE;
    if (I2c5Base) {
        UCHAR r20 = 0;
        BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_CHG_TOP1, &r20);
        bootOtgWasOn = ((r20 & MT6375_TOP1_OTG_EN) != 0U);
        pwrRdy = Mt6375ReadPwrRdy(I2c5Base);
        bootVbusMv = PdReadVbusMv(I2c5Base);
        if (bootVbusMv < 11500UL) {
            UcSetMt6375IsolateGpio(Uc, FALSE);
        } else {
            Uc->Mt6375Isolated = TRUE;
            BattLogWrite(Log, "UC: boot VBUS=%lumV high, keeping GPIO77=1 until exit", bootVbusMv);
        }
        Mt6375KickWdt(I2c5Base);
    }

    if (I2c10Base) {
        Uc->Sc8581Present = Sc8581Probe(I2c10Base, &Uc->Sc8581ChipId);
        BattLogWrite(Log, "SC8581: probe present=%u chipId=0x%02X",
            Uc->Sc8581Present ? 1 : 0, Uc->Sc8581ChipId);
    }
    if (Uc->Sc8581Present) {
        if (bootVbusMv < 11500UL) {
            Sc8581InitDevice(I2c10Base, Log);
        } else {
            BattLogWrite(Log, "SC8581: boot VBUS=%lumV high, skipping REG_RST", bootVbusMv);
        }
        Sc8581ConfigureMode(I2c10Base, SC8581_MODE_4_1, 4500UL, Log);
    }

    if (I2c5Base) {
        // Preserve active OTG session seamlessly across driver reload if Rd is already attached
        if (bootOtgWasOn && !pwrRdy) {
            UCHAR preCc = 0;
            BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_CC_STATUS, &preCc);
            UCHAR cc1 = preCc & 0x03U;
            UCHAR cc2 = (preCc >> 2) & 0x03U;
            if ((preCc & 0x10U) == 0U && (cc1 == 2U || cc2 == 2U)) {
                BOOLEAN polCc2 = (cc2 == 2U);
                BattLogWrite(Log, "UC: keeping active OTG session seamlessly (preCc=0x%02X pol=%s vbus=%lumV)",
                    preCc, polCc2 ? "CC2" : "CC1", bootVbusMv);
                BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT_MASK, 0x0000U);
                PdClearAllNonRxAlerts(I2c5Base);
                PdLockSourceRole(I2c5Base, polCc2);
                BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MSG_HEADER_INFO, 0x02U);
                BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_RECEIVE_DETECT, 0x21U);
                Uc->Pd.Initialized = TRUE;
                Uc->Pd.PolarityCc2 = polCc2;
                (VOID)Mt6375EnableOtg(I2c5Base, Log);
                MtkUsbEnsureHostPhy(U2PhyBase, IppcPageBase, &Uc->PhyLoggedOnce, Log);
                Uc->State = UC_OTG_HOST;
                MtkDelayMs(150);
                MtkLogXhciSnapshot(XhciBase, "INIT_POST", Log);
                return;
            }
        }

        PdInit(I2c5Base, &Uc->Pd, Log);
        if (!pwrRdy) {
            // Wait one DRP toggle cycle (tDRP = 50..100ms) so already-attached OTG devices stay powered seamlessly
            MtkDelayMs(90);
            TYPEC_ROLE_DETECT role = TYPEC_ROLE_NONE;
            BOOLEAN polCc2 = FALSE;
            UCHAR ccStat = 0, roleCtrl = 0, pwr9f = 0;
            PdProbeTypecRole(I2c5Base, Uc->Mt6375Isolated, 0UL, bootOtgWasOn, &role, &polCc2, &ccStat, &roleCtrl, &pwr9f);
            pwrRdy = Mt6375ReadPwrRdy(I2c5Base);
            if (!pwrRdy && role == TYPEC_ROLE_SOURCE_OTG) {
                BattLogWrite(Log, "UC: boot OTG Sink detected on %s (cc=0x%02X prevOtg=%u) -> enabling OTG 5.25V/2.4A",
                    polCc2 ? "CC2" : "CC1", ccStat, bootOtgWasOn ? 1 : 0);
                if (Uc->Sc8581Present && Uc->I2c10Base) {
                    Sc8581EnableCharge(Uc->I2c10Base, FALSE, Log);
                }
                UcSetMt6375IsolateGpio(Uc, FALSE);
                PdLockSourceRole(I2c5Base, polCc2);
                Mt6375EnableOtg(I2c5Base, Log);
                MtkUsbEnsureHostPhy(U2PhyBase, IppcPageBase, &Uc->PhyLoggedOnce, Log);
                Uc->State = UC_OTG_HOST;
                MtkDelayMs(150);
                MtkLogXhciSnapshot(XhciBase, "INIT_POST", Log);
            } else {
                Mt6375DisableOtg(I2c5Base, Log);
                if (bootOtgWasOn) {
                    for (ULONG i = 0; i < 8; i++) {
                        if (PdReadVbusMv(I2c5Base) < 1000UL) break;
                        MtkDelayMs(20);
                    }
                }
                if (!pwrRdy) {
                    PdStartDrpToggle(I2c5Base, Log);
                }
            }
        } else {
            Mt6375DisableOtg(I2c5Base, Log);
        }
    }
}

static __inline VOID UcForceSafeExit(
    _Inout_ PULTRACHARGE_CTX Uc,
    _In_opt_ const BATT_TELEMETRY *Batt
) {
    BattLogWrite(Uc->Log, "UC: ForceSafeExit from state=%s", UcStateName(Uc->State));
    UcDoSafeExit(Uc, Batt, TRUE);
    UcTransition(Uc, UC_IDLE);
}

static __inline VOID UcStep(
    _Inout_ PULTRACHARGE_CTX Uc,
    _Inout_ PBATT_TELEMETRY Batt
) {
    if (!Uc->I2c5Base) {
        Batt->PdAttached = FALSE;
        Batt->Mt6375PwrRdy = FALSE;
        return;
    }

    Mt6375KickWdt(Uc->I2c5Base);

    // When GPIO 77 isolates MT6375 during CP_ENTRY/CP_TUNE, check SC8581 VBUS_ADC
    // so we never falsely treat an active Charge Pump session as "cable detached".
    ULONG isoCpVbusMv = 0;
    if (Uc->Mt6375Isolated && Uc->Sc8581Present && Uc->I2c10Base) {
        SC8581_TELEMETRY cpIso;
        if (Sc8581ReadTelemetry(Uc->I2c10Base, &cpIso)) {
            isoCpVbusMv = cpIso.VbusMv;
        }
    }

    LONG otgForce = InterlockedCompareExchange(&Uc->OtgForceMode, 0, 0);
    TYPEC_ROLE_DETECT role = TYPEC_ROLE_NONE;
    BOOLEAN polCc2 = FALSE;
    UCHAR ccStat = 0, roleCtrl = 0, pwr9f = 0, stat0 = 0, icStat = 0;
    PdProbeTypecRole(
        Uc->I2c5Base,
        Uc->Mt6375Isolated,
        isoCpVbusMv,
        (Uc->State == UC_OTG_HOST),
        &role,
        &polCc2,
        &ccStat,
        &roleCtrl,
        &pwr9f
    );
    (VOID)Mt6375ReadStat0(Uc->I2c5Base, &stat0);
    (VOID)Mt6375ReadIcStat(Uc->I2c5Base, &icStat);
    BOOLEAN pwrRdy = (stat0 & MT6375_STAT0_PWR_RDY) != 0;

    // Dedicated OTG Host state (5V / 1.8A boost active, Sink/Charger paths bypassed)
    if (Uc->State == UC_OTG_HOST) {
        Batt->OtgActive = TRUE;
        Batt->PdAttached = FALSE;
        Batt->Mt6375PwrRdy = FALSE;
        Batt->CpEnabled = FALSE;

        ULONG otgVbusMv = PdReadVbusMv(Uc->I2c5Base);
        if (otgVbusMv == 0UL) {
            ULONG vinRaw = 0;
            if (Mt6375AdcRead(Uc->I2c5Base, MT6375_ADC_CH_CHG_VIN, &vinRaw)) {
                otgVbusMv = (vinRaw * 6250UL) / 1000UL;
            }
        }
        Batt->VbusMv = otgVbusMv;
        ULONG ibusRaw = 0;
        if (Mt6375AdcRead(Uc->I2c5Base, MT6375_ADC_CH_IBUS, &ibusRaw)) {
            Batt->IbusMa = (ibusRaw * 2500UL) / 1000UL;
        } else {
            Batt->IbusMa = 0;
        }

        UCHAR r20 = 0;
        BattI2cRead8(Uc->I2c5Base, MT6375_CHG_ADDR, MT6375_REG_CHG_TOP1, &r20);
        BOOLEAN shouldExit = FALSE;

        if (otgForce == 2L) {
            shouldExit = TRUE;
        } else if (otgForce == 0L) {
            UCHAR cc1 = ccStat & 0x03U;
            UCHAR cc2 = (ccStat >> 2) & 0x03U;
            if (cc1 != 2U && cc2 != 2U) {
                Uc->OtgDetachMissCount++;
                if (Uc->OtgDetachMissCount >= 4UL) {
                    shouldExit = TRUE;
                }
            } else {
                Uc->OtgDetachMissCount = 0;
            }
        } else {
            Uc->OtgDetachMissCount = 0;
        }

        if (!shouldExit && ((icStat & 0x0FU) != 0x0FU || (r20 & MT6375_TOP1_OTG_EN) == 0U)) {
            UCHAR r30 = 0, r31 = 0, r32 = 0, re0 = 0, re1 = 0, re2 = 0;
            BattI2cRead8(Uc->I2c5Base, MT6375_CHG_ADDR, MT6375_REG_OTG_LBP, &r30);
            BattI2cRead8(Uc->I2c5Base, MT6375_CHG_ADDR, MT6375_REG_OTG_CV, &r31);
            BattI2cRead8(Uc->I2c5Base, MT6375_CHG_ADDR, MT6375_REG_OTG_CC, &r32);
            BattI2cRead8(Uc->I2c5Base, MT6375_CHG_ADDR, 0xE0U, &re0);
            BattI2cRead8(Uc->I2c5Base, MT6375_CHG_ADDR, 0xE1U, &re1);
            BattI2cRead8(Uc->I2c5Base, MT6375_CHG_ADDR, 0xE2U, &re2);
            if (Uc->OtgFaultCount == 0UL) {
                Uc->OtgFaultCount++;
                BattLogWrite(Uc->Log,
                    "UC: OTG boost dropped (r20=0x%02X ic=0x%02X r30=%02X r31=%02X r32=%02X st=%02X,%02X,%02X vbus=%lumV), retrying once",
                    r20, icStat, r30, r31, r32, re0, re1, re2, otgVbusMv);
                (VOID)Mt6375EnableOtg(Uc->I2c5Base, Uc->Log);
            } else {
                BattLogWrite(Uc->Log,
                    "UC: OTG boost fault persisted (r20=0x%02X ic=0x%02X r30=%02X r31=%02X r32=%02X st=%02X,%02X,%02X), exiting",
                    r20, icStat, r30, r31, r32, re0, re1, re2);
                shouldExit = TRUE;
            }
        }

        if (shouldExit) {
            BattLogWrite(Uc->Log, "UC: exiting OTG_HOST (cc=0x%02X ic=0x%02X vbus=%lumV force=%ld)",
                ccStat, icStat, otgVbusMv, otgForce);
            Mt6375DisableOtg(Uc->I2c5Base, Uc->Log);
            (VOID)Mt6375SetBoostParam(Uc->I2c5Base, FALSE, Uc->Log);
            for (ULONG i = 0; i < 10; i++) {
                if (PdReadVbusMv(Uc->I2c5Base) < 1000UL) break;
                MtkDelayMs(20);
            }
            if (otgForce != 2L) {
                PdStartDrpToggle(Uc->I2c5Base, Uc->Log);
            } else {
                PdLockSinkRole(Uc->I2c5Base, FALSE);
            }
            Batt->OtgActive = FALSE;
            Batt->VbusMv = 0;
            Batt->IbusMa = 0;
            Uc->OtgDetachMissCount = 0;
            Uc->OtgFaultCount = 0;
            UcTransition(Uc, UC_IDLE);
        }

        UcSyncTelemetryToBatt(Uc, Batt, polCc2, ccStat, roleCtrl, pwr9f, stat0, icStat, 0UL);
        return;
    }

    BOOLEAN attached = (role == TYPEC_ROLE_SINK);
    // Keep attached flag true if high-voltage CP is running (MT6375 PWR_RDY is isolated during CP)
    BOOLEAN cablePresent = attached || pwrRdy;
    Batt->OtgActive = FALSE;
    Batt->PdAttached = attached;
    Batt->Mt6375PwrRdy = pwrRdy;

    // Handle sudden cable unplug from any active charger state
    if (!cablePresent && Uc->State != UC_IDLE) {
        BattLogWrite(Uc->Log, "UC: cable detached in state=%s", UcStateName(Uc->State));
        UcDoSafeExit(Uc, Batt, FALSE);
        Uc->Pd.CapsValid = FALSE;
        Uc->Pd.CapCount = 0;
        Uc->Pd.PdContractActive = FALSE;
        Uc->Pd.ActiveIsPps = FALSE;
        Uc->Pd.DataRoleDfp = FALSE;
        Uc->Pd.HubDrSwapAttempted = FALSE;
        Uc->Pd.XiaomiAuthAttempted = FALSE;
        Uc->Pd.XiaomiAuthVerified = FALSE;
        Uc->Pd.AdapterId = 0;
        Uc->EntryRetries = 0;
        Uc->ForceMode21 = FALSE;
        Batt->CpEnabled = FALSE;
        Batt->VbusMv = 0;
        Batt->IbusMa = 0;
        UcTransition(Uc, UC_IDLE);
        if (otgForce == 0L) {
            PdStartDrpToggle(Uc->I2c5Base, Uc->Log);
        } else if (otgForce == 2L) {
            PdLockSinkRole(Uc->I2c5Base, FALSE);
        }
        UcSyncTelemetryToBatt(Uc, Batt, polCc2, ccStat, roleCtrl, pwr9f, stat0, icStat, 0UL);
        return;
    }

    ULONG cvMv = 4480UL;
    ULONG targetFccMa = Batt->ValidHardware ? UcComputeTargetFccMa(Batt->TempDeciC, &cvMv) : 2000UL;

    switch (Uc->State) {
    case UC_IDLE: {
        Batt->OtgActive = FALSE;
        Batt->CpEnabled = FALSE;
        Batt->VbusMv = 0;
        Batt->IbusMa = 0;

        if (otgForce == 1L && !pwrRdy && !Uc->Mt6375Isolated) {
            BattLogWrite(Uc->Log, "UC: Force OTG ON requested -> enabling 5.25V/2.4A OTG boost");
            if (Uc->Sc8581Present && Uc->I2c10Base) {
                Sc8581EnableCharge(Uc->I2c10Base, FALSE, Uc->Log);
            }
            UcSetMt6375IsolateGpio(Uc, FALSE);
            PdLockSourceRole(Uc->I2c5Base, FALSE);
            (VOID)Mt6375EnableOtg(Uc->I2c5Base, Uc->Log);
            MtkUsbEnsureHostPhy(Uc->U2PhyBase, Uc->IppcPageBase, &Uc->PhyLoggedOnce, Uc->Log);
            Batt->OtgActive = TRUE;
            Batt->VbusMv = PdReadVbusMv(Uc->I2c5Base);
            Uc->OtgDetachMissCount = 0;
            Uc->OtgFaultCount = 0;
            UcTransition(Uc, UC_OTG_HOST);
        } else if (otgForce == 0L && role == TYPEC_ROLE_SOURCE_OTG && !pwrRdy && !Uc->Mt6375Isolated) {
            // 40 ms debounce before turning on 5V OTG boost
            MtkDelayMs(40);
            TYPEC_ROLE_DETECT role2 = TYPEC_ROLE_NONE;
            BOOLEAN pol2 = FALSE;
            UCHAR cc2 = 0, rc2 = 0, p9f2 = 0;
            PdProbeTypecRole(Uc->I2c5Base, Uc->Mt6375Isolated, 0UL, FALSE, &role2, &pol2, &cc2, &rc2, &p9f2);
            if (role2 == TYPEC_ROLE_SOURCE_OTG && !Mt6375ReadPwrRdy(Uc->I2c5Base)) {
                polCc2 = pol2; ccStat = cc2; roleCtrl = rc2; pwr9f = p9f2;
                BattLogWrite(Uc->Log, "UC: OTG Sink (Rd) detected on %s (cc=0x%02X) -> enabling 5.25V/2.4A OTG boost",
                    polCc2 ? "CC2" : "CC1", ccStat);
                if (Uc->Sc8581Present && Uc->I2c10Base) {
                    Sc8581EnableCharge(Uc->I2c10Base, FALSE, Uc->Log);
                }
                UcSetMt6375IsolateGpio(Uc, FALSE);
                PdLockSourceRole(Uc->I2c5Base, polCc2);
                (VOID)Mt6375EnableOtg(Uc->I2c5Base, Uc->Log);
                MtkUsbEnsureHostPhy(Uc->U2PhyBase, Uc->IppcPageBase, &Uc->PhyLoggedOnce, Uc->Log);
                MtkLogXhciSnapshot(Uc->XhciBase, "OTG_ON", Uc->Log);
                Batt->OtgActive = TRUE;
                Batt->VbusMv = PdReadVbusMv(Uc->I2c5Base);
                Uc->OtgDetachMissCount = 0;
                Uc->OtgFaultCount = 0;
                UcTransition(Uc, UC_OTG_HOST);
            }
        } else if (role == TYPEC_ROLE_SINK || pwrRdy) {
            Mt6375DisableOtg(Uc->I2c5Base, Uc->Log);
            PdLockSinkRole(Uc->I2c5Base, polCc2);
            Uc->Pd.HubDrSwapAttempted = FALSE;
            UcTransition(Uc, UC_ATTACHED);
        } else if (otgForce == 0L && (roleCtrl & 0x40U) == 0U) {
            PdStartDrpToggle(Uc->I2c5Base, Uc->Log);
        } else if (otgForce == 2L && (roleCtrl & 0x40U) != 0U) {
            PdLockSinkRole(Uc->I2c5Base, FALSE);
        }
        break;
    }

    case UC_ATTACHED: {
        if (attached && !Uc->Pd.CapsValid) {
            PdDiscoverSourceCaps(Uc->I2c5Base, &Uc->Pd, Uc->Log);
        }

        // Safely configure MT6375 (VBUS_OV=14.5V, safe 5V MIVR) BEFORE any >5V PD request or Xiaomi auth
        ULONG ichgMa = (targetFccMa >= 3150UL) ? 3150UL : ((targetFccMa >= 300UL) ? targetFccMa : 300UL);
        BOOLEAN chgEn = FALSE;
        ULONG regCvMv = cvMv;
        UcResolveBuckPowerPath(Batt, targetFccMa, cvMv, &chgEn, &regCvMv);
        ULONG safeAicrMa = PdReadRp3A(Uc->I2c5Base) ? 2500UL : 2000UL;
        Mt6375SetBuckMode(Uc->I2c5Base, TRUE, chgEn, safeAicrMa, ichgMa, regCvMv, 4500UL);

        // If brick only advertised Fixed PDOs (e.g. Xiaomi 90W hiding pdo5/6/7 PPS), establish 5V contract & run UVDM auth
        if (attached && Uc->Pd.CapsValid && !PdHasPpsCap(&Uc->Pd) && !Uc->Pd.XiaomiAuthAttempted) {
            const PD_CAP_ENTRY *c0 = &Uc->Pd.Caps[0];
            ULONG opMa0 = (c0->MaxMa > 0UL && c0->MaxMa <= 3000UL) ? c0->MaxMa : 3000UL;
            PdRequestFixed(Uc->I2c5Base, &Uc->Pd, c0->ObjPos, opMa0, opMa0, Uc->Log);
            PdRunXiaomiAuth(Uc->I2c5Base, &Uc->Pd, Uc->Log);
        }

        BOOLEAN useCp = FALSE;
        UCHAR mode = SC8581_MODE_2_1;
        UCHAR capIdx = 0;
        if (UcSelectBestCap(Uc, Batt, targetFccMa, &useCp, &mode, &capIdx)) {
            Uc->SelectedCapIdx = capIdx;
            if (useCp) {
                if (!Uc->Pd.PdContractActive && Uc->Pd.CapCount > 0U) {
                    const PD_CAP_ENTRY *c0 = &Uc->Pd.Caps[0];
                    ULONG opMa0 = (c0->MaxMa > 0UL && c0->MaxMa <= 3000UL) ? c0->MaxMa : 3000UL;
                    PdRequestFixed(Uc->I2c5Base, &Uc->Pd, c0->ObjPos, opMa0, opMa0, Uc->Log);
                }
                Uc->SelectedMode = mode;
                UcTransition(Uc, UC_CP_ENTRY);
                break;
            }
            const PD_CAP_ENTRY *c = &Uc->Pd.Caps[capIdx];
            ULONG opMa = (c->MaxMa > 3000UL) ? 3000UL : c->MaxMa;
            if (PdRequestFixed(Uc->I2c5Base, &Uc->Pd, c->ObjPos, opMa, opMa, Uc->Log)) {
                BattLogWrite(Uc->Log, "UC: Fixed PD selected CAP[%u] %lumV/%lumA", c->ObjPos, c->MaxMv, opMa);
                MtkDelayMs(50);
            }
        }

        // Start MT6375 Buck charging safely (verify actual VBUS before raising MIVR to 8V!)
        ULONG aicrMa = safeAicrMa;
        if (Uc->Pd.PdContractActive && !Uc->Pd.ActiveIsPps && Uc->Pd.ActiveReqMa > 0) {
            aicrMa = (Uc->Pd.ActiveReqMa > 3000UL) ? 3000UL : Uc->Pd.ActiveReqMa;
        }
        ULONG actualVbusMv = PdReadVbusMv(Uc->I2c5Base);
        ULONG mivrMv = (actualVbusMv >= 7800UL) ? 8000UL : 4500UL;
        Mt6375SetBuckMode(Uc->I2c5Base, TRUE, chgEn, aicrMa, ichgMa, regCvMv, mivrMv);
        Mt6375LogRegs(Uc->I2c5Base, Uc->I2c10Base, Uc->Log);
        UcTransition(Uc, UC_BUCK_CHARGE);
        break;
    }

    case UC_BUCK_CHARGE: {
        // Read MT6375 / PD VBUS telemetry (fallback to MT6375 ADC ch1 CHG_VIN if TCPC reads 0)
        Batt->CpEnabled = FALSE;
        ULONG tcpcVbusMv = PdReadVbusMv(Uc->I2c5Base);
        ULONG vbusMv = tcpcVbusMv;
        ULONG chgVinMv = 0;
        ULONG vinRaw = 0;
        if (Mt6375AdcRead(Uc->I2c5Base, MT6375_ADC_CH_CHG_VIN, &vinRaw)) {
            chgVinMv = (vinRaw * 6250UL) / 1000UL;
        }
        if (vbusMv == 0UL) {
            vbusMv = chgVinMv;
        }
        Batt->VbusMv = vbusMv;
        ULONG ibusRaw = 0;
        if (Mt6375AdcRead(Uc->I2c5Base, MT6375_ADC_CH_IBUS, &ibusRaw)) {
            Batt->IbusMa = (ibusRaw * 2500UL) / 1000UL;
        }

        // Keep SC8581 OVPGATE=1 (CHG_EN=0) and GPIO77=0 safely in Buck mode
        if (Uc->Sc8581Present && Uc->I2c10Base) {
            UCHAR sc0b = 0;
            if (BattI2cRead8(Uc->I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL1, &sc0b) &&
                sc0b != SC8581_CTRL1_OVPGATE_EN) {
                Sc8581EnableCharge(Uc->I2c10Base, FALSE, Uc->Log);
            }
        }
        if (vbusMv < 11500UL && Uc->Mt6375Isolated) {
            UcSetMt6375IsolateGpio(Uc, FALSE);
        }

        // Enforce JEITA thermal limit on MT6375 buck continuously
        // (and keep HZ=0, OTG_EN=0, BUCK_EN=1, CHG_EN=1 if attached even while PWR_RDY is recovering post-HardReset)
        UCHAR icStat = 0;
        if (Mt6375ReadIcStat(Uc->I2c5Base, &icStat) && (icStat & 0x0FU) == 0x0FU) {
            BattLogWrite(Uc->Log, "MT6375: detected ic_stat=0x%02X (OTG/fault), clearing OTG/HZ", icStat);
            Mt6375DisableOtg(Uc->I2c5Base, Uc->Log);
            Mt6375LogRegs(Uc->I2c5Base, Uc->I2c10Base, Uc->Log);
        }

        ULONG aicrMa = (Uc->Pd.PdContractActive && !Uc->Pd.ActiveIsPps && Uc->Pd.ActiveReqMa > 0)
            ? ((Uc->Pd.ActiveReqMa > 3000UL) ? 3000UL : Uc->Pd.ActiveReqMa)
            : (PdReadRp3A(Uc->I2c5Base) ? 2500UL : 2000UL);
        ULONG ichgMa = (targetFccMa >= 3150UL) ? 3150UL : ((targetFccMa >= 300UL) ? targetFccMa : 300UL);
        BOOLEAN chgEn = FALSE;
        ULONG regCvMv = cvMv;
        UcResolveBuckPowerPath(Batt, targetFccMa, cvMv, &chgEn, &regCvMv);
        ULONG mivrMv = (vbusMv >= 7800UL && Uc->Pd.ActiveReqMv >= 8500UL) ? 8000UL : 4500UL;
        if (attached || pwrRdy) {
            Mt6375SetBuckMode(Uc->I2c5Base, TRUE, chgEn, aicrMa, ichgMa, regCvMv, mivrMv);
        }

        // Passively catch any late unsolicited Source_Capabilities (e.g. brick replugged later)
        if (attached && !Uc->Pd.CapsValid) {
            PdPeekUnsolicitedRx(Uc->I2c5Base, &Uc->Pd, Uc->Log);
        }

        // USB-C PD passthrough hub support: request DR_Swap -> DFP once on non-Xiaomi PD supplies
        // (wall chargers harmlessly reject; hubs switch data role so USB mouse/keyboard/flash work while charging)
        if (attached && Uc->Pd.PdContractActive && !Uc->Pd.XiaomiAuthVerified &&
            !Uc->Pd.DataRoleDfp && !Uc->Pd.HubDrSwapAttempted) {
            Uc->Pd.HubDrSwapAttempted = TRUE;
            (VOID)PdRequestDrSwapToDfp(Uc->I2c5Base, &Uc->Pd, Uc->Log);
        }

        // If conditions permit UltraCharge CP (or 9V Fixed PD not yet requested), upgrade!
        if (attached && Uc->Pd.CapsValid) {
            BOOLEAN useCp = FALSE;
            UCHAR mode = SC8581_MODE_2_1;
            UCHAR capIdx = 0;
            if (UcSelectBestCap(Uc, Batt, targetFccMa, &useCp, &mode, &capIdx)) {
                if (useCp) {
                    Uc->SelectedMode = mode;
                    Uc->SelectedCapIdx = capIdx;
                    Uc->EntryRetries = 0;
                    UcTransition(Uc, UC_CP_ENTRY);
                    break;
                }
                const PD_CAP_ENTRY *c = &Uc->Pd.Caps[capIdx];
                if ((!Uc->Pd.PdContractActive || Uc->Pd.ActiveReqMv < 8500UL) && c->MaxMv > 5500UL) {
                    ULONG opMa = (c->MaxMa > 3000UL) ? 3000UL : c->MaxMa;
                    if (PdRequestFixed(Uc->I2c5Base, &Uc->Pd, c->ObjPos, opMa, opMa, Uc->Log)) {
                        BattLogWrite(Uc->Log, "UC: Fixed PD upgraded CAP[%u] %lumV/%lumA", c->ObjPos, c->MaxMv, opMa);
                    }
                }
            }
        }

        ULONGLONG now = BattTickMs();
        if ((now - Uc->LastLogMs) >= UC_LOG_INTERVAL_MS) {
            Uc->LastLogMs = now;
            LONG pwrMw = (Batt->CurrentMa * (LONG)Batt->VoltageMv) / 1000L;
            LONG absPwr = (pwrMw < 0) ? -pwrMw : pwrMw;
            if (!pwrRdy) {
                BattLogWrite(Uc->Log, "[UC] state=BUCK pwr=0 tcpc_vbus=%lu chg_vin=%lu ibus=%lu vbat=%lu ibat=%+ld tbat=%ld.%ld soc=%lu%% bat_pwr=%s%ld.%ldW fcc=%lu",
                    tcpcVbusMv, chgVinMv, Batt->IbusMa, Batt->VoltageMv, Batt->CurrentMa,
                    Batt->TempDeciC / 10L, (Batt->TempDeciC < 0 ? -Batt->TempDeciC : Batt->TempDeciC) % 10L,
                    Batt->RsocPct, (pwrMw < 0 ? "-" : "+"), absPwr / 1000L, (absPwr % 1000L) / 100L, targetFccMa);
            } else {
                BattLogWrite(Uc->Log, "[UC] state=BUCK vbus=%lu ibus=%lu vbat=%lu ibat=%+ld tbat=%ld.%ld soc=%lu%% pwr=%s%ld.%ldW fcc=%lu",
                    Batt->VbusMv, Batt->IbusMa, Batt->VoltageMv, Batt->CurrentMa,
                    Batt->TempDeciC / 10L, (Batt->TempDeciC < 0 ? -Batt->TempDeciC : Batt->TempDeciC) % 10L,
                    Batt->RsocPct, (pwrMw < 0 ? "-" : "+"), absPwr / 1000L, (absPwr % 1000L) / 100L, targetFccMa);
            }
        }
        break;
    }

    case UC_CP_ENTRY: {
        const PD_CAP_ENTRY *apdo = &Uc->Pd.Caps[Uc->SelectedCapIdx];
        ULONG ratio = (Uc->SelectedMode == SC8581_MODE_4_1) ? 4UL : 2UL;
        ULONG maxAllowedMv = (Uc->SelectedMode == SC8581_MODE_4_1) ? 20000UL : 11000UL;
        if (apdo->MaxMv < maxAllowedMv) maxAllowedMv = apdo->MaxMv;

        BattLogWrite(Uc->Log, "UC: CP_ENTRY try=%lu mode=%s CAP[%u] %lu-%lumV/%lumA vbat=%lu",
            Uc->EntryRetries + 1UL, (Uc->SelectedMode == SC8581_MODE_4_1) ? "4:1" : "2:1",
            apdo->ObjPos, apdo->MinMv, apdo->MaxMv, apdo->MaxMa, Batt->VoltageMv);

        // Step 1: Isolate MT6375 Buck Charger (CHG_EN=0, BUCK_EN=0)
        if (!Mt6375DisableForChargePump(Uc->I2c5Base, Uc->Log)) {
            Uc->CpRetryAfterMs = BattTickMs() + UC_COOLDOWN_MS;
            UcTransition(Uc, UC_BUCK_CHARGE);
            break;
        }
        MtkDelayMs(200);

        // Step 2: Configure SC8581 for target mode (CHG_EN stays 0)
        if (!Sc8581ConfigureMode(Uc->I2c10Base, Uc->SelectedMode, apdo->MaxMa, Uc->Log)) {
            Uc->ExitReturnToAttached = FALSE;
            Uc->CpRetryAfterMs = BattTickMs() + UC_COOLDOWN_MS;
            UcTransition(Uc, UC_CP_EXIT);
            break;
        }
        MtkDelayMs(30); // let SC8581 ADC convert fresh post-buck-off readings

        // Step 2b: Re-read fresh post-buck-off VBAT & SC8581 ADC before computing PPS window
        BATT_TELEMETRY freshBatt;
        RtlZeroMemory(&freshBatt, sizeof(freshBatt));
        (VOID)Bq28z610ReadTelemetry(Uc->I2c10Base, &freshBatt);
        SC8581_TELEMETRY preAdc;
        (VOID)Sc8581ReadTelemetry(Uc->I2c10Base, &preAdc);

        ULONG vbat = (freshBatt.ValidHardware && freshBatt.VoltageMv >= 3000UL && freshBatt.VoltageMv <= 4500UL)
                   ? freshBatt.VoltageMv
                   : ((Batt->VoltageMv >= 3000UL && Batt->VoltageMv <= 4500UL) ? Batt->VoltageMv : 3850UL);
        ULONG vref = vbat;
        if (preAdc.VoutMv >= 3000UL && preAdc.VoutMv <= 4500UL) {
            LONG vdiff = (LONG)preAdc.VoutMv - (LONG)vbat;
            if (vdiff >= -300L && vdiff <= 300L) {
                vref = preAdc.VoutMv;
            }
        }
        BattLogWrite(Uc->Log, "UC: post-buckoff bq_vbat=%lu(was %lu) sc_vout=%lu sc_vbus=%lu sc_vusb=%lu sc_vwpc=%lu",
            vbat, Batt->VoltageMv, preAdc.VoutMv, preAdc.VbusMv, preAdc.VusbMv, preAdc.VwpcMv);

        // Step 3: Assert GPIO 77 = HIGH to physically isolate MT6375 BEFORE requesting >10V PPS!
        if (!Uc->GpioBase) {
            Uc->ExitReturnToAttached = FALSE;
            UcTransition(Uc, UC_CP_EXIT);
            break;
        }
        UcSetMt6375IsolateGpio(Uc, TRUE);

        // Step 4: Match pdm_main_sm (4%..10% window above ratio*vref, target +5%)
        ULONG baseMv = ratio * vref;
        ULONG winLo = baseMv + (baseMv * 4UL) / 100UL;
        ULONG winHi = baseMv + (baseMv * 10UL) / 100UL;
        ULONG targetMv = baseMv + (baseMv * 5UL) / 100UL;
        ULONG reqMv = UcClamp(UcRoundDown(targetMv, 20UL), apdo->MinMv, maxAllowedMv);
        ULONG modeMaxMa = (Uc->SelectedMode == SC8581_MODE_4_1) ? 3900UL : 5000UL;
        ULONG reqMa = UcClamp(UcRoundDown((apdo->MaxMa < modeMaxMa) ? apdo->MaxMa : modeMaxMa, 50UL), 1500UL, apdo->MaxMa);

        // Step 5: Request PPS
        if (!PdRequestPps(Uc->I2c5Base, &Uc->Pd, apdo->ObjPos, reqMv, reqMa, Uc->Log)) {
            Uc->EntryRetries++;
            Uc->ExitReturnToAttached = (Uc->EntryRetries < 3UL);
            if (!Uc->ExitReturnToAttached) {
                Uc->ForceMode21 = FALSE;
                Uc->CpRetryAfterMs = BattTickMs() + UC_COOLDOWN_MS;
            }
            UcTransition(Uc, UC_CP_EXIT);
            break;
        }

        // Step 6: Bounded VBUS-window tuning loop (up to 6 iterations, 150ms settle each)
        SC8581_TELEMETRY cp;
        RtlZeroMemory(&cp, sizeof(cp));
        for (ULONG step = 0; step < 6UL; step++) {
            MtkDelayMs(150);
            (VOID)Sc8581ReadTelemetry(Uc->I2c10Base, &cp);
            UCHAR r0a = 0;
            (VOID)BattI2cRead8(Uc->I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CONV_STAT, &r0a);
            if (cp.VoutMv >= 3000UL && cp.VoutMv <= 4500UL) {
                LONG vdiff = (LONG)cp.VoutMv - (LONG)vbat;
                if (vdiff >= -300L && vdiff <= 300L) {
                    vref = cp.VoutMv;
                }
            }
            baseMv = ratio * vref;
            winLo = baseMv + (baseMv * 4UL) / 100UL;
            winHi = baseMv + (baseMv * 10UL) / 100UL;
            targetMv = baseMv + (baseMv * 5UL) / 100UL;

            BattLogWrite(Uc->Log,
                "UC: pre-check[%lu] vbus=%lu vout=%lu vusb=%lu vwpc=%lu ibus=%lu r0a=0x%02X win=[%lu..%lu] flg=0x%08X",
                step, cp.VbusMv, cp.VoutMv, cp.VusbMv, cp.VwpcMv, cp.IbusMa, r0a, winLo, winHi, cp.FaultFlags);

            if (cp.VbusMv > winLo && cp.VbusMv < winHi && (r0a & 0x18U) == 0) {
                break;
            }
            if (step == 5UL) {
                break;
            }

            LONG diff = (LONG)targetMv - (LONG)cp.VbusMv;
            if (diff > 400L) diff = 400L;
            if (diff < -400L) diff = -400L;
            if (diff >= -20L && diff <= 20L) {
                diff = (cp.VbusMv <= winLo || (r0a & 0x10U) != 0)
                    ? ((Uc->SelectedMode == SC8581_MODE_4_1) ? 80L : 40L)
                    : ((Uc->SelectedMode == SC8581_MODE_4_1) ? -80L : -40L);
            }
            LONG adjMv = (LONG)reqMv + diff;
            if (adjMv < (LONG)apdo->MinMv) adjMv = (LONG)apdo->MinMv;
            if (adjMv > (LONG)maxAllowedMv) adjMv = (LONG)maxAllowedMv;
            ULONG nextReqMv = UcRoundDown((ULONG)adjMv, 20UL);
            if (nextReqMv == reqMv) {
                if (diff > 0 && reqMv + 20UL <= maxAllowedMv) nextReqMv = reqMv + 20UL;
                else if (diff < 0 && reqMv >= apdo->MinMv + 20UL) nextReqMv = reqMv - 20UL;
            }
            reqMv = nextReqMv;
            BattLogWrite(Uc->Log, "UC: pre-tune[%lu] req=%lumV/%lumA (target=%lu)",
                step, reqMv, reqMa, targetMv);
            (VOID)PdRequestPps(Uc->I2c5Base, &Uc->Pd, apdo->ObjPos, reqMv, reqMa, Uc->Log);
        }

        // Step 7: Enable SC8581 Charge Pump and verify CHG_EN stays latched!
        if (!Sc8581EnableCharge(Uc->I2c10Base, TRUE, Uc->Log)) {
            UcLogGpioPin(Uc, 74UL);
            UcLogGpioPin(Uc, 76UL);
            UcLogGpioPin(Uc, 77UL);
            Uc->EntryRetries++;
            if (Uc->SelectedMode == SC8581_MODE_4_1 && !Uc->ForceMode21) {
                BattLogWrite(Uc->Log, "UC: 4:1 enable failed, switching next try to 2:1 mode");
                Uc->ForceMode21 = TRUE;
                Uc->ExitReturnToAttached = TRUE;
            } else if (Uc->EntryRetries < 3UL) {
                Uc->ExitReturnToAttached = TRUE;
            } else {
                Uc->ForceMode21 = FALSE;
                Uc->ExitReturnToAttached = FALSE;
                Uc->CpRetryAfterMs = BattTickMs() + UC_COOLDOWN_MS;
            }
            UcTransition(Uc, UC_CP_EXIT);
            break;
        }
        (VOID)Mt6375SetTerminationEnable(Uc->I2c5Base, FALSE);
        MtkDelayMs(150);
        (VOID)Sc8581ReadTelemetry(Uc->I2c10Base, &cp);
        BattLogWrite(Uc->Log, "UC: post-enable vbus=%lu vout=%lu ibus=%lu ibat=%lu on=%u flg=0x%08X",
            cp.VbusMv, cp.VoutMv, cp.IbusMa, cp.IbatMa, cp.Enabled ? 1 : 0, cp.FaultFlags);
        if (!cp.Enabled) {
            BattLogWrite(Uc->Log, "UC: SC8581 CHG_EN dropped after enable! flg=0x%08X vbus=%lu",
                cp.FaultFlags, cp.VbusMv);
            UcLogGpioPin(Uc, 74UL);
            UcLogGpioPin(Uc, 76UL);
            UcLogGpioPin(Uc, 77UL);
            Uc->EntryRetries++;
            if (Uc->SelectedMode == SC8581_MODE_4_1 && !Uc->ForceMode21) {
                BattLogWrite(Uc->Log, "UC: 4:1 dropped after enable, switching next try to 2:1 mode");
                Uc->ForceMode21 = TRUE;
                Uc->ExitReturnToAttached = TRUE;
            } else if (Uc->EntryRetries < 3UL) {
                Uc->ExitReturnToAttached = TRUE;
            } else {
                Uc->ForceMode21 = FALSE;
                Uc->ExitReturnToAttached = FALSE;
                Uc->CpRetryAfterMs = BattTickMs() + UC_COOLDOWN_MS;
            }
            UcTransition(Uc, UC_CP_EXIT);
            break;
        }

        Uc->ReqMv = reqMv;
        Uc->ReqMa = reqMa;
        Uc->CvHighCount = 0;
        Uc->TaperCount = 0;
        Uc->EntryRetries = 0;
        Uc->LastLogMs = 0;
        UcTransition(Uc, UC_CP_TUNE);
        break;
    }

    case UC_CP_TUNE: {
        SC8581_TELEMETRY cp;
        Sc8581ReadTelemetry(Uc->I2c10Base, &cp);
        Batt->VbusMv = cp.VbusMv;
        Batt->IbusMa = cp.IbusMa;
        Batt->CpTdieC = cp.TdieC;
        Batt->CpEnabled = cp.Enabled;
        Batt->CpMode = Uc->SelectedMode;

        // Immediate protection & termination checks
        if (!attached) {
            BattLogWrite(Uc->Log, "UC: TUNE exit (detached)");
            Uc->ExitReturnToAttached = FALSE;
            UcTransition(Uc, UC_CP_EXIT);
            break;
        }
        if (!cp.Enabled) {
            BattLogWrite(Uc->Log, "UC: TUNE exit (SC8581 disabled/fault flg=0x%08X)", cp.FaultFlags);
            Uc->ExitReturnToAttached = FALSE;
            Uc->CpRetryAfterMs = BattTickMs() + UC_COOLDOWN_MS;
            UcTransition(Uc, UC_CP_EXIT);
            break;
        }
        if (cp.TdieC >= 115L) {
            BattLogWrite(Uc->Log, "UC: TUNE exit (SC8581 TDIE=%ldC >= 115C)", cp.TdieC);
            Uc->ExitReturnToAttached = FALSE;
            Uc->CpRetryAfterMs = BattTickMs() + UC_COOLDOWN_MS;
            UcTransition(Uc, UC_CP_EXIT);
            break;
        }
        if (Batt->TempDeciC >= 480L || Batt->TempDeciC < 100L) {
            BattLogWrite(Uc->Log, "UC: TUNE exit (TBAT=%ld.%ldC out of CP range)",
                Batt->TempDeciC / 10L, (Batt->TempDeciC < 0 ? -Batt->TempDeciC : Batt->TempDeciC) % 10L);
            Uc->ExitReturnToAttached = FALSE;
            UcTransition(Uc, UC_CP_EXIT);
            break;
        }
        if (Batt->RsocPct >= 95UL) {
            BattLogWrite(Uc->Log, "UC: TUNE exit (SOC=%lu%% >= 95%%)", Batt->RsocPct);
            Uc->ExitReturnToAttached = FALSE;
            UcTransition(Uc, UC_CP_EXIT);
            break;
        }
        if (Batt->VoltageMv >= 4500UL) {
            Uc->CvHighCount++;
            if (Uc->CvHighCount >= 3UL) {
                BattLogWrite(Uc->Log, "UC: TUNE exit (CV high VBAT=%lumV)", Batt->VoltageMv);
                Uc->ExitReturnToAttached = FALSE;
                UcTransition(Uc, UC_CP_EXIT);
                break;
            }
        } else {
            Uc->CvHighCount = 0;
        }
        if (Batt->VoltageMv >= 4460UL && Batt->CurrentMa > 0 && Batt->CurrentMa < 1500L) {
            Uc->TaperCount++;
            if (Uc->TaperCount >= 4UL) {
                BattLogWrite(Uc->Log, "UC: TUNE exit (taper VBAT=%lumV IBAT=%ldmA)", Batt->VoltageMv, Batt->CurrentMa);
                Uc->ExitReturnToAttached = FALSE;
                UcTransition(Uc, UC_CP_EXIT);
                break;
            }
        } else {
            Uc->TaperCount = 0;
        }

        // Smooth 4:1 -> 2:1 thermal step-down if thermal FCC drops below 5500 mA
        if (Uc->SelectedMode == SC8581_MODE_4_1 && targetFccMa < 5500UL) {
            BattLogWrite(Uc->Log, "UC: stepping down 4:1 -> 2:1 (targetFcc=%lu)", targetFccMa);
            Uc->ExitReturnToAttached = TRUE;
            UcTransition(Uc, UC_CP_EXIT);
            break;
        }

        const PD_CAP_ENTRY *apdo = &Uc->Pd.Caps[Uc->SelectedCapIdx];
        ULONG maxAllowedMv = (Uc->SelectedMode == SC8581_MODE_4_1) ? 20000UL : 11000UL;
        if (apdo->MaxMv < maxAllowedMv) maxAllowedMv = apdo->MaxMv;

        ULONG modeIbusCap = (Uc->SelectedMode == SC8581_MODE_4_1)
            ? 4500UL
            : ((apdo->MaxMa >= 5500UL) ? 5800UL : 4800UL);
        ULONG targetIbusMa = (apdo->MaxMa < modeIbusCap) ? apdo->MaxMa : modeIbusCap;
        ULONG targetIbatMa = targetFccMa;

        ULONG newMv = Uc->ReqMv;
        ULONG newMa = Uc->ReqMa;
        BOOLEAN changed = FALSE;

        // Ramp requested current limit smoothly up to targetIbusMa
        if (newMa + 250UL <= targetIbusMa) {
            newMa = UcRoundDown(newMa + 250UL, 50UL);
            changed = TRUE;
        } else if (newMa != targetIbusMa) {
            newMa = UcClamp(UcRoundDown(targetIbusMa, 50UL), 1000UL, apdo->MaxMa);
            if (newMa != Uc->ReqMa) changed = TRUE;
        }

        // Closed-loop voltage tuning (strict OVP/OCP/OTP/CV priority)
        if (Batt->VoltageMv > 4460UL ||
            Batt->CurrentMa > (LONG)(targetIbatMa + 200UL) ||
            cp.IbusMa > (targetIbusMa + 100UL) ||
            cp.TdieC > 105L) {
            ULONG stepDown = (Batt->VoltageMv > 4440UL) ? 20UL : 40UL;
            if (newMv > apdo->MinMv + stepDown) {
                newMv -= stepDown;
            } else {
                newMv = apdo->MinMv;
            }
            changed = TRUE;
        } else if (Batt->VoltageMv < 4440UL &&
                   Batt->CurrentMa < (LONG)(targetIbatMa - 300UL) &&
                   cp.IbusMa < (targetIbusMa > 150UL ? targetIbusMa - 150UL : 0UL) &&
                   cp.TdieC < 100L) {
            ULONG stepUp = (Batt->CurrentMa < (LONG)(targetIbatMa - 1500UL)) ? 100UL : 40UL;
            if (newMv + stepUp <= maxAllowedMv) {
                newMv += stepUp;
            } else {
                newMv = maxAllowedMv;
            }
            changed = TRUE;
        }

        newMv = UcClamp(UcRoundDown(newMv, 20UL), apdo->MinMv, maxAllowedMv);
        newMa = UcClamp(UcRoundDown(newMa, 50UL), 1000UL, apdo->MaxMa);

        ULONGLONG now = BattTickMs();
        BOOLEAN keepAliveDue = (now - Uc->Pd.LastRequestTickMs) >= UC_PPS_KEEPALIVE_MS;
        if (changed || keepAliveDue) {
            if (PdRequestPps(Uc->I2c5Base, &Uc->Pd, apdo->ObjPos, newMv, newMa, Uc->Log)) {
                Uc->ReqMv = newMv;
                Uc->ReqMa = newMa;
            }
        }

        if ((now - Uc->LastLogMs) >= UC_LOG_INTERVAL_MS) {
            Uc->LastLogMs = now;
            ULONG inPwrMw = (cp.VbusMv * cp.IbusMa) / 1000UL;
            LONG batPwrMw = (Batt->CurrentMa * (LONG)Batt->VoltageMv) / 1000L;
            LONG absBatPwr = (batPwrMw < 0) ? -batPwrMw : batPwrMw;
            BattLogWrite(Uc->Log,
                "[UC] state=TUNE mode=%s vbus=%lu ibus=%lu req=%lu/%lu vbat=%lu ibat=%+ld tbat=%ld.%ld tdie=%ld soc=%lu%% pwr=%lu.%luW(bat:%s%ld.%ldW)",
                (Uc->SelectedMode == SC8581_MODE_4_1) ? "4:1" : "2:1",
                cp.VbusMv, cp.IbusMa, Uc->ReqMv, Uc->ReqMa,
                Batt->VoltageMv, Batt->CurrentMa,
                Batt->TempDeciC / 10L, (Batt->TempDeciC < 0 ? -Batt->TempDeciC : Batt->TempDeciC) % 10L,
                cp.TdieC, Batt->RsocPct,
                inPwrMw / 1000UL, (inPwrMw % 1000UL) / 100UL,
                (batPwrMw < 0 ? "-" : "+"), absBatPwr / 1000L, (absBatPwr % 1000L) / 100L);
        }
        break;
    }

    case UC_CP_EXIT: {
        BOOLEAN goAttach = Uc->ExitReturnToAttached && cablePresent;
        Uc->ExitReturnToAttached = FALSE;
        UcDoSafeExit(Uc, Batt, !goAttach);
        Batt->CpEnabled = FALSE;
        if (!cablePresent) {
            UcTransition(Uc, UC_IDLE);
        } else if (goAttach) {
            UcTransition(Uc, UC_ATTACHED);
        } else {
            UcTransition(Uc, UC_BUCK_CHARGE);
        }
        break;
    }

    default:
        UcTransition(Uc, UC_IDLE);
        break;
    }

    UcSyncTelemetryToBatt(Uc, Batt, polCc2, ccStat, roleCtrl, pwr9f, stat0, icStat, targetFccMa);
}

#endif // _MT6899_ULTRACHARGE_H_
