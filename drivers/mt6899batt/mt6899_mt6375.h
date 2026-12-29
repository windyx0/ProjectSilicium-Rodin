#ifndef _MT6899_MT6375_H_
#define _MT6899_MT6375_H_

#include <ntddk.h>
#include "mt6899_i2c_lock.h"
#include "mt6899_batt_log.h"

//
// MT6375 Sub-PMIC on I2C5 (0x11F01000), multi-slave MFD:
//   Bank 0 (0x0XX) -> 0x4E (TCPC / USB-PD 3.0 PHY)
//   Bank 1 (0x1XX) -> 0x34 (Primary Buck Charger + ADC)
// Verified against mt6375-charger.ko, mt6375-adc.ko, and tcpc_mt6375.ko on rodin.
//
#define MT6375_CHG_ADDR             0x34U
#define MT6375_TCPC_ADDR            0x4EU

// MT6375 Buck Charger registers (slave 0x34)
#define MT6375_REG_HIDDEN_KEY       0x07U   // 0x69=unlock, 0x00=lock
#define MT6375_REG_CHG_TOP1         0x20U   // bit0=CHG_EN, bit1=BUCK_EN, bit2=OTG_EN, bit3=HZ, bit7=PP_PG_FLAG
#define MT6375_REG_VBUS_OV          0x21U   // [1:0]: 0=5.8V, 1=6.5V, 2=11.0V, 3=14.5V; [7:6] boost param
#define MT6375_REG_IAICR            0x22U   // bit7=ILIM_EN, [6:0]=100..3225mA step 25 min_sel 2
#define MT6375_REG_VMIVR            0x23U   // [6:0]=3900..13400mV step 100 min_sel 0
#define MT6375_REG_CV               0x25U   // [6:0]=3900..4710mV step 10 min_sel 0
#define MT6375_REG_CC               0x26U   // [5:0]=300..3150mA step 50 min_sel 6
#define MT6375_REG_IEOC             0x28U   // bit1=TE, [7:4]=100..800mA step 50 min_sel 1
#define MT6375_REG_BLEED            0x29U   // bit7=F_BLEED_DIS_EN
#define MT6375_REG_WDT              0x2AU   // [1:0]=8/40/80/160s, bit2=WDT_RST, bit3=WDT_EN
#define MT6375_REG_AICC             0x2CU   // bit7=F_AICC_EN
#define MT6375_REG_OTG_LBP          0x30U   // [3:0]: 2700..3800mV step 100mV, min_sel=4 (0x04=2.7V, 0x05=2.8V)
#define MT6375_REG_OTG_CV           0x31U   // [5:0]: 4850 + (sel - 20) * 25 mV (0x1A=5.00V, 0x24=5.25V)
#define MT6375_REG_OTG_CC           0x32U   // [2:0]: 0=500,1=700,2=1100,3=1300,4=1800,5=2100,6=2400mA
#define MT6375_REG_IC_STAT          0x34U   // [3:0] charger state
#define MT6375_REG_BOOST_P1         0x35U   // [1:0]: boost=0x03, buck=0x00
#define MT6375_REG_BOOST_P2         0x40U   // [7:6]: boost=0xC0, buck=0x40
#define MT6375_REG_BC12             0x50U   // bit7=F_BC12_EN
#define MT6375_REG_ADC_CTRL         0xA6U   // [7:4] channel trigger/busy
#define MT6375_REG_ADC_CH0_DATA     0x9CU   // BE16
#define MT6375_REG_ADC_DATA_BASE    0xA8U   // ch*2 + 0xA8 (BE16)
#define MT6375_REG_STAT0            0xE0U   // bit0=ST_PWR_RDY

#define MT6375_TOP1_CHG_EN          0x01U
#define MT6375_TOP1_BUCK_EN         0x02U
#define MT6375_TOP1_OTG_EN          0x04U
#define MT6375_TOP1_HZ              0x08U
#define MT6375_TOP1_PP_PG_FLAG      0x80U

#define MT6375_VBUS_OV_14_5V        0x03U
#define MT6375_WDT_OFF_ANDROID      0x01U   // Matches Android 5-0034_otg_off.txt (012a: 01, WDT_EN=0)
#define MT6375_STAT0_PWR_RDY        0x01U

// MT6375 ADC channels (from mt6375-adc.ko)
#define MT6375_ADC_CH_CHG_VIN       1U      // scale 6250 uV/LSB
#define MT6375_ADC_CH_VBAT          4U      // scale 1250 uV/LSB
#define MT6375_ADC_CH_IBUS          5U      // scale 2500 uA/LSB
#define MT6375_ADC_CH_IBAT          6U      // scale 2500 uA/LSB
#define MT6375_ADC_CH_PD_VBUS       11U     // scale 25000 uV/LSB

// MT6375 TCPC registers (slave 0x4E, standard TCPCI + Richtek)
#define TCPC_REG_ALERT              0x10U   // LE16 W1C
#define TCPC_REG_ALERT_MASK         0x12U   // LE16
#define TCPC_REG_TCPC_CTRL          0x19U   // bit0=PLUG_ORIENTATION
#define TCPC_REG_ROLE_CTRL          0x1AU   // 0x0A=Sink Rd/Rd, 0x15=Src Rp 1.5A, 0x25=Src Rp 3.0A, 0x5A=DRP Rp 1.5A
#define TCPC_ROLE_SINK_RD           0x0AU
#define TCPC_ROLE_SRC_RP_1A5        0x15U
#define TCPC_ROLE_SRC_RP_3A0        0x25U
#define TCPC_ROLE_DRP_1A5           0x5AU
#define TCPC_REG_CC_STATUS          0x1DU   // [1:0]=CC1, [3:2]=CC2, bit4=ConnectResult, bit5=Looking4Conn
#define TCPC_REG_POWER_STATUS       0x1EU   // bit2=VBUS_PRESENT (std TCPCI)
#define TCPC_REG_FAULT_STATUS       0x1FU   // W1C fault flags (clears ALERT bit 9)
#define TCPC_REG_COMMAND            0x23U   // 0x99=LOOK4CONNECTION
#define TCPC_CMD_LOOK4CONNECTION    0x99U
#define TCPC_REG_MSG_HEADER_INFO    0x2EU   // 0x04=PD3.0, Sink, UFP
#define TCPC_REG_RECEIVE_DETECT     0x2FU   // 0x21=SOP + HardReset
#define TCPC_REG_RX_BUF             0x30U   // 32B: [0]=cnt, [1]=frameType, [2..3]=hdr, [4..31]=objs
#define TCPC_REG_TRANSMIT           0x50U   // 0x20=SOP 2 retries, 0x05=HardReset
#define TCPC_REG_TX_BUF             0x51U   // [0]=cnt, [1..2]=hdr, [3..30]=data
#define TCPC_REG_VBUS_VOLTAGE       0x70U   // LE16: (raw & 0x3FF) * 25 mV
#define TCPC_REG_PROTO_RST          0x89U   // bit1 0->1 = mt6375_protocol_reset
#define TCPC_REG_VND_IRQ_BASE       0x98U   // 7B W1C vendor IRQs (clears ALERT bit 15)
#define TCPC_REG_MT_PWR_STAT        0x9FU   // bit1=VSAFE0V, bit5=VBUS_VALID/PRESENT (mt6375_get_power_status)

#define TCPC_ALERT_CC_STATUS        0x0001U
#define TCPC_ALERT_POWER_STATUS     0x0002U
#define TCPC_ALERT_RX_STATUS        0x0004U
#define TCPC_ALERT_RX_HARD_RST      0x0008U
#define TCPC_ALERT_TX_FAILED        0x0010U
#define TCPC_ALERT_TX_DISCARDED     0x0020U
#define TCPC_ALERT_TX_SUCCESS       0x0040U
#define TCPC_ALERT_FAULT_STATUS     0x0200U
#define TCPC_ALERT_VENDOR_DEF       0x8000U
#define TCPC_ALERT_TX_ALL           (TCPC_ALERT_TX_DISCARDED | TCPC_ALERT_TX_FAILED | TCPC_ALERT_TX_SUCCESS)

#define TCPC_PWR_STAT_VBUS_PRESENT  0x04U
#define TCPC_MT_PWR_VSAFE0V         0x02U
#define TCPC_MT_PWR_VBUS_PRESENT    0x20U

// USB-PD 3.0 message types
#define PD_CTRL_ACCEPT              0x03U
#define PD_CTRL_REJECT              0x04U
#define PD_CTRL_PS_RDY              0x06U
#define PD_CTRL_GET_SOURCE_CAP      0x07U
#define PD_CTRL_DR_SWAP             0x09U
#define PD_CTRL_WAIT                0x0CU
#define PD_CTRL_SOFT_RESET          0x0DU
#define PD_CTRL_NOT_SUPPORTED       0x10U

#define PD_DATA_SOURCE_CAP          0x01U
#define PD_DATA_REQUEST             0x02U
#define PD_DATA_VENDOR_DEF          0x0FU

#define PD_MAX_CAPS                 7U

typedef enum _PD_RX_RESULT {
    PD_RX_TIMEOUT = 0,
    PD_RX_MSG = 1,
    PD_RX_HARD_RESET = 2,
    PD_RX_ERROR = 3
} PD_RX_RESULT;

typedef struct _PD_CAP_ENTRY {
    BOOLEAN IsPps;
    UCHAR   ObjPos;         // 1..7
    ULONG   MinMv;
    ULONG   MaxMv;
    ULONG   MaxMa;
    ULONG   MaxPowerMw;
    ULONG   RawPdo;
} PD_CAP_ENTRY, *PPD_CAP_ENTRY;

typedef enum _TYPEC_ROLE_DETECT {
    TYPEC_ROLE_NONE = 0,
    TYPEC_ROLE_SINK = 1,
    TYPEC_ROLE_SOURCE_OTG = 2
} TYPEC_ROLE_DETECT;

typedef struct _MT6375_PD_STATE {
    BOOLEAN      Initialized;
    BOOLEAN      Attached;
    BOOLEAN      PolarityCc2;
    BOOLEAN      CapsValid;
    BOOLEAN      PdContractActive;
    BOOLEAN      DataRoleDfp;
    BOOLEAN      HubDrSwapAttempted;
    BOOLEAN      XiaomiAuthAttempted;
    BOOLEAN      XiaomiAuthVerified;
    ULONG        AdapterId;
    UCHAR        TxMsgId;
    UCHAR        CapCount;
    UCHAR        ActiveObjPos;
    BOOLEAN      ActiveIsPps;
    ULONG        ActiveReqMv;
    ULONG        ActiveReqMa;
    ULONGLONG    LastRequestTickMs;
    PD_CAP_ENTRY Caps[PD_MAX_CAPS];
} MT6375_PD_STATE, *PMT6375_PD_STATE;

//
// MT6375 Buck Charger Helpers (slave 0x34)
//
static __inline BOOLEAN Mt6375ReadStat0(_In_opt_ volatile UCHAR *I2c5Base, _Out_ PUCHAR OutStat0) {
    *OutStat0 = 0;
    if (!I2c5Base) return FALSE;
    return BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_STAT0, OutStat0);
}

static __inline BOOLEAN Mt6375ReadPwrRdy(_In_opt_ volatile UCHAR *I2c5Base) {
    UCHAR st0 = 0;
    if (!Mt6375ReadStat0(I2c5Base, &st0)) {
        return FALSE;
    }
    return (st0 & MT6375_STAT0_PWR_RDY) != 0;
}

static __inline BOOLEAN Mt6375ReadIcStat(_In_opt_ volatile UCHAR *I2c5Base, _Out_ PUCHAR OutStat) {
    *OutStat = 0;
    if (!I2c5Base) return FALSE;
    return BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_IC_STAT, OutStat);
}

static __inline BOOLEAN Mt6375KickWdt(_In_opt_ volatile UCHAR *I2c5Base);

static __inline BOOLEAN Mt6375SetBoostParam(
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_ BOOLEAN EnableBoost,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base) return FALSE;
    BOOLEAN ok = TRUE;
    ok &= BattI2cWrite8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_HIDDEN_KEY, 0x69U);
    ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_VBUS_OV, 0xC0U, EnableBoost ? 0x00U : 0x40U);
    ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_BOOST_P1, 0x03U, EnableBoost ? 0x03U : 0x00U);
    ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_BOOST_P2, 0xC0U, EnableBoost ? 0xC0U : 0x40U);
    ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_BLEED, 0x80U, EnableBoost ? 0x00U : 0x80U);
    ok &= BattI2cWrite8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_HIDDEN_KEY, 0x00U);
    if (!ok) {
        BattLogWrite(Log, "MT6375: SetBoostParam(%u) failed", EnableBoost ? 1 : 0);
    }
    return ok;
}

static __inline ULONG PdReadVbusMv(_In_opt_ volatile UCHAR *I2c5Base);

static __inline BOOLEAN Mt6375EnableOtg(
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base) return FALSE;
    // Clear BC1.2/DPDM clamps & AICC so D+/D- stay cleanly routed to xHCI host (matches UsbPlatformDxe.c)
    BattI2cWrite8(I2c5Base, MT6375_CHG_ADDR, 0x53U, 0x00U);
    BattI2cWrite8(I2c5Base, MT6375_CHG_ADDR, 0x54U, 0x00U);
    BattI2cWrite8(I2c5Base, MT6375_CHG_ADDR, 0x56U, 0x00U);
    BattI2cWrite8(I2c5Base, MT6375_CHG_ADDR, 0x57U, 0x00U);
    BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, 0x3BU, 0x40U, 0x00U);
    BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_BC12, 0x80U, 0x00U);
    BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_AICC, 0x80U, 0x00U);
    Mt6375KickWdt(I2c5Base);

    (VOID)Mt6375SetBoostParam(I2c5Base, TRUE, Log);
    // Keep VBUS_OV at 14.5V (leaves [7:6] untouched as cleared by SetBoostParam)
    BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_VBUS_OV, 0x03U, MT6375_VBUS_OV_14_5V);
    // 0x30[3:0]=4 (LBP 2.7V), 0x31[5:0]=0x24 (5.25V), 0x32[2:0]=6 (2400 mA per mt6375_chg_otg_cc)
    BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_OTG_LBP, 0x0FU, 0x04U);
    BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_OTG_CV,  0x3FU, 0x24U);
    BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_OTG_CC,  0x07U, 0x06U);
    BattI2cUpdateBits8(
        I2c5Base,
        MT6375_CHG_ADDR,
        MT6375_REG_CHG_TOP1,
        (UCHAR)(MT6375_TOP1_PP_PG_FLAG | MT6375_TOP1_HZ | MT6375_TOP1_OTG_EN | MT6375_TOP1_BUCK_EN | MT6375_TOP1_CHG_EN),
        (UCHAR)(MT6375_TOP1_PP_PG_FLAG | MT6375_TOP1_OTG_EN | MT6375_TOP1_BUCK_EN | MT6375_TOP1_CHG_EN)
    );

    MtkDelayMs(40);
    UCHAR r20 = 0, r21 = 0, r29 = 0, r30 = 0, r31 = 0, r32 = 0, r33 = 0;
    UCHAR ic = 0, r35 = 0, r40 = 0, re0 = 0, re1 = 0, re2 = 0, re3 = 0, re4 = 0;
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_CHG_TOP1, &r20);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_VBUS_OV, &r21);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_BLEED, &r29);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_OTG_LBP, &r30);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_OTG_CV, &r31);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_OTG_CC, &r32);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0x33U, &r33);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_IC_STAT, &ic);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_BOOST_P1, &r35);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_BOOST_P2, &r40);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0xE0U, &re0);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0xE1U, &re1);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0xE2U, &re2);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0xE3U, &re3);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0xE4U, &re4);
    ULONG vbusMv = PdReadVbusMv(I2c5Base);
    BattLogWrite(Log,
        "MT6375: OTG 5.25V/2.4A ENABLED r20=%02X r21=%02X r29=%02X r30=%02X r31=%02X r32=%02X r33=%02X ic=%02X r35=%02X r40=%02X st=%02X,%02X,%02X,%02X,%02X vbus=%lumV",
        r20, r21, r29, r30, r31, r32, r33, ic, r35, r40, re0, re1, re2, re3, re4, vbusMv);
    return ((r20 & MT6375_TOP1_OTG_EN) != 0U);
}

static __inline BOOLEAN Mt6375DisableOtg(
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base) return FALSE;
    UCHAR r20 = 0;
    if (!BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_CHG_TOP1, &r20)) {
        return FALSE;
    }
    if ((r20 & (MT6375_TOP1_OTG_EN | MT6375_TOP1_HZ)) != 0U) {
        BOOLEAN ok = BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_CHG_TOP1,
                                        (UCHAR)(MT6375_TOP1_OTG_EN | MT6375_TOP1_HZ), 0x00U);
        if ((r20 & MT6375_TOP1_OTG_EN) != 0U) {
            (VOID)Mt6375SetBoostParam(I2c5Base, FALSE, Log);
        }
        if (ok) {
            UCHAR after = 0;
            BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_CHG_TOP1, &after);
            BattLogWrite(Log, "MT6375: cleared OTG/HZ r20=0x%02X -> 0x%02X", r20, after);
            return TRUE;
        }
        return FALSE;
    }
    return TRUE;
}

static __inline BOOLEAN Mt6375KickWdt(_In_opt_ volatile UCHAR *I2c5Base) {
    if (!I2c5Base) return FALSE;
    // Keep WDT_EN=0 (0x01) matching Android 5-0034_otg_off.txt so WDT never resets IAICR to 100mA
    return BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_WDT, 0x0FU, MT6375_WDT_OFF_ANDROID);
}

static __inline BOOLEAN Mt6375SetBuckMode(
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_ BOOLEAN EnablePowerPath,
    _In_ BOOLEAN EnableChg,
    _In_ ULONG AicrMa,
    _In_ ULONG IchgMa,
    _In_ ULONG CvMv,
    _In_ ULONG MivrMv
) {
    if (!I2c5Base) return FALSE;

    if (AicrMa < 100UL) AicrMa = 100UL;
    if (AicrMa > 3225UL) AicrMa = 3225UL;
    UCHAR aicrSel = (UCHAR)(((AicrMa - 100UL) / 25UL) + 2UL);
    if (aicrSel > 0x7FU) aicrSel = 0x7FU;

    if (IchgMa < 300UL) IchgMa = 300UL;
    if (IchgMa > 3150UL) IchgMa = 3150UL;
    UCHAR ichgSel = (UCHAR)(((IchgMa - 300UL) / 50UL) + 6UL);
    if (ichgSel > 0x3FU) ichgSel = 0x3FU;

    if (CvMv < 3900UL) CvMv = 3900UL;
    if (CvMv > 4550UL) CvMv = 4550UL;
    UCHAR cvSel = (UCHAR)((CvMv - 3900UL) / 10UL);
    if (cvSel > 0x7FU) cvSel = 0x7FU;

    if (MivrMv < 3900UL) MivrMv = 3900UL;
    if (MivrMv > 13400UL) MivrMv = 13400UL;
    UCHAR mivrSel = (UCHAR)((MivrMv - 3900UL) / 100UL);
    if (mivrSel > 0x7FU) mivrSel = 0x7FU;

    BOOLEAN ok = TRUE;
    // Clear BC1.2 auto-detect, AICC, and bleed discharge (matches Android 5-0034_otg_off.txt)
    ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_BC12, 0x80U, 0x00U);
    ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_AICC, 0x80U, 0x00U);
    if (EnablePowerPath) {
        ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_BLEED, 0x80U, 0x00U);
    }
    ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_VBUS_OV, 0x03U, MT6375_VBUS_OV_14_5V);
    // bit7=ILIM_EN=0, [6:0]=IAICR
    ok &= BattI2cWrite8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_IAICR, aicrSel);
    ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_VMIVR, 0x7FU, mivrSel);
    ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_CV, 0x7FU, cvSel);
    ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_CC, 0x3FU, ichgSel);
    // IEOC=250mA (sel=4 -> 0x40), TE=1 (0x02)
    ok &= BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_IEOC, 0xF2U, 0x42U);
    Mt6375KickWdt(I2c5Base);

    // Always set PP_PG_FLAG (0x80), clear OTG_EN (0x04) & HZ (0x08), set BUCK_EN (0x02) & CHG_EN (0x01)
    UCHAR topVal = MT6375_TOP1_PP_PG_FLAG;
    if (EnablePowerPath) topVal |= MT6375_TOP1_BUCK_EN;
    if (EnableChg) topVal |= MT6375_TOP1_CHG_EN;
    ok &= BattI2cUpdateBits8(
        I2c5Base,
        MT6375_CHG_ADDR,
        MT6375_REG_CHG_TOP1,
        (UCHAR)(MT6375_TOP1_PP_PG_FLAG | MT6375_TOP1_HZ | MT6375_TOP1_OTG_EN | MT6375_TOP1_BUCK_EN | MT6375_TOP1_CHG_EN),
        topVal
    );
    return ok;
}

static __inline BOOLEAN Mt6375DisableForChargePump(
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base) return FALSE;
    // Match pdm_main_sm: disable CHG_EN, BUCK_EN, and OTG_EN before Charge Pump entry
    BOOLEAN ok = BattI2cUpdateBits8(
        I2c5Base,
        MT6375_CHG_ADDR,
        MT6375_REG_CHG_TOP1,
        (UCHAR)(MT6375_TOP1_CHG_EN | MT6375_TOP1_BUCK_EN | MT6375_TOP1_OTG_EN),
        0x00U
    );
    UCHAR rb = 0xFFU;
    if (ok && BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_CHG_TOP1, &rb)) {
        if ((rb & (MT6375_TOP1_CHG_EN | MT6375_TOP1_BUCK_EN | MT6375_TOP1_OTG_EN)) == 0) {
            return TRUE;
        }
    }
    BattLogWrite(Log, "MT6375: DisableForChargePump failed ok=%u top1=0x%02X", ok ? 1 : 0, rb);
    return FALSE;
}

static __inline BOOLEAN Mt6375SetTerminationEnable(
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_ BOOLEAN Enable
) {
    if (!I2c5Base) return FALSE;
    return BattI2cUpdateBits8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_IEOC, 0x02U, Enable ? 0x02U : 0x00U);
}

static __inline BOOLEAN Mt6375AdcRead(
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_ UCHAR Channel,
    _Out_ PULONG OutRaw
) {
    *OutRaw = 0;
    if (!I2c5Base || Channel > 15U) return FALSE;

    if (!BattI2cWrite8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_ADC_CTRL, (UCHAR)(Channel << 4))) {
        return FALSE;
    }
    MtkDelayMs(5);

    BOOLEAN ready = FALSE;
    for (ULONG i = 0; i < 20; i++) {
        UCHAR ctrl = 0;
        if (!BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, MT6375_REG_ADC_CTRL, &ctrl)) {
            return FALSE;
        }
        if ((ctrl & 0xF0U) == 0) {
            ready = TRUE;
            break;
        }
        MtkDelayMs(1);
    }
    if (!ready) return FALSE;

    UCHAR dataReg = (Channel == 0U) ? MT6375_REG_ADC_CH0_DATA : (UCHAR)(MT6375_REG_ADC_DATA_BASE + Channel * 2U);
    USHORT raw = 0;
    if (!BattI2cRead16BE(I2c5Base, MT6375_CHG_ADDR, dataReg, &raw)) {
        return FALSE;
    }
    *OutRaw = raw;
    return TRUE;
}

static __inline VOID Mt6375LogRegs(
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_opt_ volatile UCHAR *I2c10Base,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base) return;
    UCHAR r20 = 0, r21 = 0, r22 = 0, r23 = 0, r25 = 0, r26 = 0, r2a = 0, r34 = 0, r50 = 0, re0 = 0;
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0x20U, &r20);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0x21U, &r21);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0x22U, &r22);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0x23U, &r23);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0x25U, &r25);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0x26U, &r26);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0x2AU, &r2a);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0x34U, &r34);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0x50U, &r50);
    BattI2cRead8(I2c5Base, MT6375_CHG_ADDR, 0xE0U, &re0);

    ULONG vinRaw = 0, chgVinMv = 0;
    if (Mt6375AdcRead(I2c5Base, MT6375_ADC_CH_CHG_VIN, &vinRaw)) {
        chgVinMv = (vinRaw * 6250UL) / 1000UL;
    }

    UCHAR sc0b = 0;
    ULONG scVbusMv = 0;
    if (I2c10Base) {
        USHORT scVraw = 0;
        BattI2cRead8(I2c10Base, 0x6FU, 0x0BU, &sc0b);
        if (BattI2cRead16BE(I2c10Base, 0x6FU, 0x19U, &scVraw)) {
            scVbusMv = ((ULONG)scVraw * 625UL) / 100UL;
        }
    }

    BattLogWrite(Log,
        "MT6375 REGS: r20=%02X r21=%02X r22=%02X r23=%02X r25=%02X r26=%02X r2a=%02X r34=%02X r50=%02X re0=%02X chg_vin=%lu sc_vbus=%lu sc_0b=%02X",
        r20, r21, r22, r23, r25, r26, r2a, r34, r50, re0, chgVinMv, scVbusMv, sc0b);
}

//
// MT6375 TCPC / USB-PD 3.0 Sink Engine (slave 0x4E)
//
static __inline ULONG PdReadVbusMv(_In_opt_ volatile UCHAR *I2c5Base) {
    USHORT raw = 0;
    if (!I2c5Base) return 0;
    if (!BattI2cRead16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_VBUS_VOLTAGE, &raw)) {
        return 0;
    }
    return (ULONG)(raw & 0x03FFU) * 25UL;
}

static __inline VOID PdClearAllNonRxAlerts(_In_opt_ volatile UCHAR *I2c5Base) {
    if (!I2c5Base) return;
    // Clear Force_Discharge (0x1C[2]), FAULT_STATUS (0x1F -> ALERT bit9), VENDOR_IRQ (0x98..0x9E -> ALERT bit15)
    BattI2cUpdateBits8(I2c5Base, MT6375_TCPC_ADDR, 0x1CU, 0x04U, 0x00U);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_FAULT_STATUS, 0xFFU);
    static const UCHAR vndClr[7] = { 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU };
    BattI2cWriteBuf(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_VND_IRQ_BASE, vndClr, 7);
    // Clear all ALERT bits except RX_STATUS (0x0004)
    BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, 0xFFFBU);
}

static __inline VOID PdProtocolReset(_In_opt_ volatile UCHAR *I2c5Base) {
    if (!I2c5Base) return;
    // Match tcpc_mt6375.ko :: mt6375_protocol_reset
    UCHAR r89 = 0;
    if (BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_PROTO_RST, &r89)) {
        UCHAR cleared = (UCHAR)(r89 & (UCHAR)(~0x02U));
        BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_PROTO_RST, cleared);
        KeStallExecutionProcessor(20);
        BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_PROTO_RST, (UCHAR)(cleared | 0x02U));
    }
}

static __inline BOOLEAN PdReadRp3A(_In_opt_ volatile UCHAR *I2c5Base) {
    UCHAR cc = 0;
    if (!I2c5Base) return FALSE;
    if (!BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_CC_STATUS, &cc)) return FALSE;
    UCHAR cc1 = cc & 0x03U;
    UCHAR cc2 = (cc >> 2) & 0x03U;
    return (cc1 == 0x03U) || (cc2 == 0x03U);
}

static __inline BOOLEAN PdIsAttachedEx(
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_ BOOLEAN Mt6375Isolated,
    _In_ ULONG CpVbusMv,
    _Out_opt_ PBOOLEAN OutPolarityCc2,
    _Out_opt_ PUCHAR OutCcStatus,
    _Out_opt_ PUCHAR OutRoleCtrl,
    _Out_opt_ PUCHAR OutPowerStatus9F
) {
    if (OutPolarityCc2) *OutPolarityCc2 = FALSE;
    if (OutCcStatus) *OutCcStatus = 0;
    if (OutRoleCtrl) *OutRoleCtrl = 0;
    if (OutPowerStatus9F) *OutPowerStatus9F = 0;
    if (!I2c5Base) return FALSE;

    UCHAR cc = 0, role = 0, pwr = 0, r9f = 0;
    if (!BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_CC_STATUS, &cc)) return FALSE;
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ROLE_CTRL, &role);
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_POWER_STATUS, &pwr);
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MT_PWR_STAT, &r9f);

    if (OutCcStatus) *OutCcStatus = cc;
    if (OutRoleCtrl) *OutRoleCtrl = role;
    if (OutPowerStatus9F) *OutPowerStatus9F = r9f;

    UCHAR cc1 = cc & 0x03U;
    UCHAR cc2 = (cc >> 2) & 0x03U;
    BOOLEAN vbusOk = ((r9f & TCPC_MT_PWR_VBUS_PRESENT) != 0) ||
                     ((pwr & TCPC_PWR_STAT_VBUS_PRESENT) != 0) ||
                     (PdReadVbusMv(I2c5Base) >= 3500UL) ||
                     (Mt6375Isolated && CpVbusMv >= 3500UL);
    BOOLEAN ccOk = (cc1 != 0U) || (cc2 != 0U);

    if (OutPolarityCc2) {
        *OutPolarityCc2 = (cc2 > cc1);
    }
    return (vbusOk && ccOk);
}

static __inline BOOLEAN PdIsAttached(_In_opt_ volatile UCHAR *I2c5Base, _Out_opt_ PBOOLEAN OutPolarityCc2) {
    return PdIsAttachedEx(I2c5Base, FALSE, 0UL, OutPolarityCc2, NULL, NULL, NULL);
}

static __inline VOID PdExitLowPowerMode(_In_opt_ volatile UCHAR *I2c5Base) {
    if (!I2c5Base) return;
    // Match tcpc_mt6375.ko :: mt6375_set_low_power_mode(enable=0)
    BattI2cUpdateBits8(I2c5Base, MT6375_TCPC_ADDR, 0xCDU, 0x04U, 0x04U);
    BattI2cUpdateBits8(I2c5Base, MT6375_TCPC_ADDR, 0x91U, 0x02U, 0x02U);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0x90U, 0x03U);
}

static __inline VOID PdStartDrpToggle(
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base) return;
    PdClearAllNonRxAlerts(I2c5Base);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ROLE_CTRL, TCPC_ROLE_DRP_1A5);
    BattI2cUpdateBits8(I2c5Base, MT6375_TCPC_ADDR, 0x91U, 0x02U, 0x00U);
    KeStallExecutionProcessor(200);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_COMMAND, TCPC_CMD_LOOK4CONNECTION);
    BattLogWrite(Log, "TCPC: DRP LOOK4CONNECTION armed (role=0x%02X)", TCPC_ROLE_DRP_1A5);
}

static __inline VOID PdLockSinkRole(_In_opt_ volatile UCHAR *I2c5Base, _In_ BOOLEAN PolCc2) {
    if (!I2c5Base) return;
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ROLE_CTRL, TCPC_ROLE_SINK_RD);
    PdExitLowPowerMode(I2c5Base);
    BattI2cUpdateBits8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_TCPC_CTRL, 0x01U, PolCc2 ? 0x01U : 0x00U);
}

static __inline VOID PdLockSourceRole(_In_opt_ volatile UCHAR *I2c5Base, _In_ BOOLEAN PolCc2) {
    if (!I2c5Base) return;
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ROLE_CTRL, TCPC_ROLE_SRC_RP_3A0);
    PdExitLowPowerMode(I2c5Base);
    BattI2cUpdateBits8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_TCPC_CTRL, 0x01U, PolCc2 ? 0x01U : 0x00U);
}

static __inline VOID PdProbeTypecRole(
    _In_opt_ volatile UCHAR *I2c5Base,
    _In_ BOOLEAN Mt6375Isolated,
    _In_ ULONG CpVbusMv,
    _In_ BOOLEAN OtgCurrentlyActive,
    _Out_ TYPEC_ROLE_DETECT *OutRole,
    _Out_opt_ PBOOLEAN OutPolCc2,
    _Out_opt_ PUCHAR OutCcStatus,
    _Out_opt_ PUCHAR OutRoleCtrl,
    _Out_opt_ PUCHAR OutPowerStatus9F
) {
    *OutRole = TYPEC_ROLE_NONE;
    if (OutPolCc2) *OutPolCc2 = FALSE;
    if (OutCcStatus) *OutCcStatus = 0;
    if (OutRoleCtrl) *OutRoleCtrl = 0;
    if (OutPowerStatus9F) *OutPowerStatus9F = 0;
    if (!I2c5Base) return;

    UCHAR cc = 0, role = 0, pwr = 0, r9f = 0;
    if (!BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_CC_STATUS, &cc)) return;
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ROLE_CTRL, &role);
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_POWER_STATUS, &pwr);
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MT_PWR_STAT, &r9f);

    if (OutCcStatus) *OutCcStatus = cc;
    if (OutRoleCtrl) *OutRoleCtrl = role;
    if (OutPowerStatus9F) *OutPowerStatus9F = r9f;

    BOOLEAN looking = ((cc & 0x20U) != 0);
    BOOLEAN drpOn = ((role & 0x40U) != 0);
    UCHAR cc1 = cc & 0x03U;
    UCHAR cc2 = (cc >> 2) & 0x03U;
    BOOLEAN connRes = ((cc & 0x10U) != 0);
    BOOLEAN vbusOk = ((r9f & TCPC_MT_PWR_VBUS_PRESENT) != 0) ||
                     ((pwr & TCPC_PWR_STAT_VBUS_PRESENT) != 0) ||
                     (PdReadVbusMv(I2c5Base) >= 3500UL) ||
                     (Mt6375Isolated && CpVbusMv >= 3500UL);

    if (looking && drpOn) {
        if (!OtgCurrentlyActive && vbusOk) {
            *OutRole = TYPEC_ROLE_SINK;
        } else {
            *OutRole = TYPEC_ROLE_NONE;
        }
        return;
    }

    if (!connRes) {
        // TCPC presenting Rp (Source / Host side): valid Sink has Rd (2) on exactly one CC pin
        if ((cc1 == 2U && cc2 != 2U) || (cc2 == 2U && cc1 != 2U)) {
            if (OutPolCc2) *OutPolCc2 = (cc2 == 2U);
            *OutRole = TYPEC_ROLE_SOURCE_OTG;
            return;
        }
    } else {
        // TCPC presenting Rd (Sink / Charger side)
        if ((cc1 != 0U || cc2 != 0U) && vbusOk) {
            if (OutPolCc2) *OutPolCc2 = (cc2 > cc1);
            *OutRole = TYPEC_ROLE_SINK;
            return;
        }
    }

    if (!OtgCurrentlyActive && vbusOk) {
        *OutRole = TYPEC_ROLE_SINK;
    } else {
        *OutRole = TYPEC_ROLE_NONE;
    }
}

static __inline BOOLEAN PdInit(
    _In_opt_ volatile UCHAR *I2c5Base,
    _Inout_ PMT6375_PD_STATE Pd,
    _In_opt_ PBATT_LOGGER Log
) {
    RtlZeroMemory(Pd, sizeof(*Pd));
    if (!I2c5Base) return FALSE;

    // Verified Richtek PHY & VBUS monitor init from tcpc_mt6375.ko / 5-0034_regs.txt
    // NOTE: Do NOT set 0x19 |= 0x40 (keep 0x19 clean like Android 0019: 01)
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0xB1U, 0x0AU);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0xB2U, 0x00U);
    BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, 0xB3U, 0x0134U);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0x80U, 0x74U);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0x81U, 0x3AU);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0x82U, 0x82U);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0x86U, 0x36U);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0xACU, 0x3CU);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0x8CU, 0x11U);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0xC8U, 0xAAU);
    BattI2cUpdateBits8(I2c5Base, MT6375_TCPC_ADDR, 0xCAU, 0x10U, 0x10U);
    BattI2cUpdateBits8(I2c5Base, MT6375_TCPC_ADDR, 0xBEU, 0x40U, 0x40U);
    // Clear bits 2, 3, and 6 (discharge & VBUS_VOL_MON_DIS) so Reg 0x70..0x71 reports live VBUS
    BattI2cUpdateBits8(I2c5Base, MT6375_TCPC_ADDR, 0x1CU, 0x4CU, 0x00U);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0xBBU, 0xD8U);
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, 0x8FU, 0xB8U);

    // Wake TCPC 24MHz oscillator & PD BMC PHY from Low Power Mode
    PdExitLowPowerMode(I2c5Base);
    MtkDelayMs(5);

    BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT_MASK, 0x0000U);
    PdProtocolReset(I2c5Base);
    PdClearAllNonRxAlerts(I2c5Base);
    BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, TCPC_ALERT_RX_STATUS);

    Pd->DataRoleDfp = FALSE;
    Pd->HubDrSwapAttempted = FALSE;
    Pd->XiaomiAuthAttempted = FALSE;
    Pd->XiaomiAuthVerified = FALSE;
    Pd->AdapterId = 0;

    BOOLEAN pwrRdy = Mt6375ReadPwrRdy(I2c5Base);
    BOOLEAN polCc2 = FALSE;
    BOOLEAN attached = FALSE;
    if (pwrRdy) {
        BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ROLE_CTRL, TCPC_ROLE_SINK_RD);
        PdExitLowPowerMode(I2c5Base);
        attached = PdIsAttached(I2c5Base, &polCc2);
        BattI2cUpdateBits8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_TCPC_CTRL, 0x01U, polCc2 ? 0x01U : 0x00U);
        BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MSG_HEADER_INFO, 0x02U);
        BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_RECEIVE_DETECT, 0x21U); // SOP + HardReset
    } else {
        BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MSG_HEADER_INFO, 0x02U);
        BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_RECEIVE_DETECT, 0x21U);
        PdStartDrpToggle(I2c5Base, Log);
    }
    Pd->Attached = attached;
    Pd->PolarityCc2 = polCc2;

    UCHAR cc = 0, pwr1e = 0, r9f = 0, r1c = 0, r1f = 0, r90 = 0, r91 = 0, role = 0;
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_CC_STATUS, &cc);
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ROLE_CTRL, &role);
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_POWER_STATUS, &pwr1e);
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MT_PWR_STAT, &r9f);
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, 0x1CU, &r1c);
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_FAULT_STATUS, &r1f);
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, 0x90U, &r90);
    BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, 0x91U, &r91);

    Pd->Initialized = TRUE;
    BattLogWrite(Log,
        "TCPC: init pwrRdy=%u attached=%u pol=%s role=0x%02X cc=0x%02X pwr1e=0x%02X r9f=0x%02X r1c=0x%02X r1f=0x%02X r90=0x%02X r91=0x%02X vbus=%lumV",
        pwrRdy ? 1 : 0, attached ? 1 : 0, polCc2 ? "CC2" : "CC1", role, cc, pwr1e, r9f, r1c, r1f, r90, r91, PdReadVbusMv(I2c5Base));
    return TRUE;
}

static __inline VOID PdUpdateOrientation(_In_opt_ volatile UCHAR *I2c5Base, _Inout_ PMT6375_PD_STATE Pd) {
    if (!I2c5Base) return;
    BOOLEAN polCc2 = FALSE;
    Pd->Attached = PdIsAttached(I2c5Base, &polCc2);
    if (Pd->Attached) {
        PdExitLowPowerMode(I2c5Base);
        if (polCc2 != Pd->PolarityCc2) {
            Pd->PolarityCc2 = polCc2;
            BattI2cUpdateBits8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_TCPC_CTRL, 0x01U, polCc2 ? 0x01U : 0x00U);
        }
    }
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MSG_HEADER_INFO, (UCHAR)(Pd->DataRoleDfp ? 0x0AU : 0x02U));
    BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_RECEIVE_DETECT, 0x21U);
}

static __inline VOID PdParseSourceCaps(
    _Inout_ PMT6375_PD_STATE Pd,
    _In_ UCHAR NumObj,
    _In_reads_(NumObj) const ULONG *Objs,
    _In_opt_ PBATT_LOGGER Log
);

static __inline BOOLEAN PdReadRxBuf16x2(
    _In_ volatile UCHAR *I2c5Base,
    _Out_writes_bytes_(32) PUCHAR RxBuf
) {
    // MT6899 I2C5 hardware FIFO is 16 bytes (mt6989_compat=0x10):
    // ALWAYS read RX_BUF in TWO 16-byte chunks instead of one 32-byte transfer!
    RtlZeroMemory(RxBuf, 32);
    if (!BattI2cReadBuf(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_RX_BUF, &RxBuf[0], 16)) {
        return FALSE;
    }
    if (RxBuf[0] > 15U) {
        if (!BattI2cReadBuf(I2c5Base, MT6375_TCPC_ADDR, (UCHAR)(TCPC_REG_RX_BUF + 16U), &RxBuf[16], 16)) {
            return FALSE;
        }
    }
    return TRUE;
}

static __inline PD_RX_RESULT PdPollRx(
    _In_opt_ volatile UCHAR *I2c5Base,
    _Inout_ PMT6375_PD_STATE Pd,
    _Out_ PUCHAR OutMsgType,
    _Out_ PUCHAR OutNumObj,
    _Out_writes_(PD_MAX_CAPS) PULONG OutObjs,
    _In_ ULONG TimeoutMs,
    _In_opt_ PBATT_LOGGER Log
) {
    *OutMsgType = 0;
    *OutNumObj = 0;
    for (ULONG i = 0; i < PD_MAX_CAPS; i++) OutObjs[i] = 0;
    if (!I2c5Base) return PD_RX_ERROR;

    ULONGLONG startMs = BattTickMs();
    for (;;) {
        USHORT alert = 0;
        if (BattI2cRead16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, &alert)) {
            if (alert & TCPC_ALERT_RX_HARD_RST) {
                BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, TCPC_ALERT_RX_HARD_RST);
                PdClearAllNonRxAlerts(I2c5Base);
                Pd->TxMsgId = 0;
                Pd->PdContractActive = FALSE;
                Pd->DataRoleDfp = FALSE;
                Pd->XiaomiAuthAttempted = FALSE;
                Pd->XiaomiAuthVerified = FALSE;
                Pd->AdapterId = 0;
                BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MSG_HEADER_INFO, 0x02U);
                BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_RECEIVE_DETECT, 0x21U);
                BattLogWrite(Log, "PD: RX HardReset");
                return PD_RX_HARD_RESET;
            }
            if (alert & TCPC_ALERT_RX_STATUS) {
                UCHAR rx[32];
                // IMPORTANT: Read RX_BUF (2x16B) BEFORE clearing RX_STATUS (W1C)!
                BOOLEAN readOk = PdReadRxBuf16x2(I2c5Base, rx);
                BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, TCPC_ALERT_RX_STATUS);

                if (readOk && rx[1] == 0U && rx[0] >= 3U) { // frameType 0 = SOP
                    USHORT hdr = (USHORT)((USHORT)rx[2] | ((USHORT)rx[3] << 8));
                    UCHAR msgType = (UCHAR)(hdr & 0x1FU);
                    UCHAR numObj = (UCHAR)((hdr >> 12) & 0x07U);
                    BattLogWrite(Log, "PD RX: cnt=%u ft=%u hdr=0x%04X type=%u nobj=%u",
                        rx[0], rx[1], hdr, msgType, numObj);
                    if ((hdr & 0x8000U) == 0) { // ignore extended msgs
                        if (numObj > PD_MAX_CAPS) numObj = PD_MAX_CAPS;
                        for (UCHAR i = 0; i < numObj; i++) {
                            UCHAR b = (UCHAR)(4U + i * 4U);
                            OutObjs[i] =
                                ((ULONG)rx[b]) |
                                ((ULONG)rx[b + 1U] << 8) |
                                ((ULONG)rx[b + 2U] << 16) |
                                ((ULONG)rx[b + 3U] << 24);
                        }
                        *OutMsgType = msgType;
                        *OutNumObj = numObj;
                        return PD_RX_MSG;
                    }
                } else {
                    BattLogWrite(Log, "PD RX: readOk=%u cnt=%u ft=%u", readOk ? 1 : 0, rx[0], rx[1]);
                }
            }
            if (alert & (TCPC_ALERT_FAULT_STATUS | TCPC_ALERT_VENDOR_DEF)) {
                PdClearAllNonRxAlerts(I2c5Base);
            }
        }
        if ((BattTickMs() - startMs) >= TimeoutMs) {
            return PD_RX_TIMEOUT;
        }
        MtkDelayMs(2);
    }
}

static __inline BOOLEAN PdWriteTxBufChunked(
    _In_ volatile UCHAR *I2c5Base,
    _In_reads_bytes_(Len) const UCHAR *TxBuf,
    _In_ USHORT Len
) {
    // MT6899 I2C5 hardware FIFO is 16 bytes (1 reg byte + <= 15 data bytes).
    // MT6375 TX_BUF (0x51..0x6F) is byte-addressable RAM; transmission only starts on 0x50 write.
    USHORT off = 0;
    while (off < Len) {
        USHORT chunk = (USHORT)((Len - off > 15U) ? 15U : (Len - off));
        if (!BattI2cWriteBuf(I2c5Base, MT6375_TCPC_ADDR, (UCHAR)(TCPC_REG_TX_BUF + off), &TxBuf[off], chunk)) {
            return FALSE;
        }
        off = (USHORT)(off + chunk);
    }
    return TRUE;
}

static __inline BOOLEAN PdSendMsg(
    _In_opt_ volatile UCHAR *I2c5Base,
    _Inout_ PMT6375_PD_STATE Pd,
    _In_ UCHAR MsgType,
    _In_ UCHAR NumObj,
    _In_reads_opt_(NumObj) const ULONG *Objs,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base || NumObj > PD_MAX_CAPS) return FALSE;

    // Drain any pending RX message first so it never triggers TX_DISCARDED
    USHORT preAlert = 0;
    if (BattI2cRead16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, &preAlert) &&
        (preAlert & TCPC_ALERT_RX_STATUS)) {
        UCHAR rx[32];
        BOOLEAN readOk = PdReadRxBuf16x2(I2c5Base, rx);
        BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, TCPC_ALERT_RX_STATUS);
        if (readOk && rx[1] == 0U && rx[0] >= 3U) {
            USHORT rxHdr = (USHORT)((USHORT)rx[2] | ((USHORT)rx[3] << 8));
            UCHAR rxType = (UCHAR)(rxHdr & 0x1FU);
            UCHAR rxNum = (UCHAR)((rxHdr >> 12) & 0x07U);
            BattLogWrite(Log, "PD RX(pre-TX): cnt=%u ft=%u hdr=0x%04X type=%u nobj=%u",
                rx[0], rx[1], rxHdr, rxType, rxNum);
            if ((rxHdr & 0x8000U) == 0 && rxType == PD_DATA_SOURCE_CAP && rxNum > 0) {
                ULONG caps[PD_MAX_CAPS];
                if (rxNum > PD_MAX_CAPS) rxNum = PD_MAX_CAPS;
                for (UCHAR i = 0; i < rxNum; i++) {
                    UCHAR b = (UCHAR)(4U + i * 4U);
                    caps[i] =
                        ((ULONG)rx[b]) |
                        ((ULONG)rx[b + 1U] << 8) |
                        ((ULONG)rx[b + 2U] << 16) |
                        ((ULONG)rx[b + 3U] << 24);
                }
                PdParseSourceCaps(Pd, rxNum, caps, Log);
            }
        }
    }

    // Clear fault (0x0200), vendor (0x8000), HardReset, and previous TX alert flags before TX
    PdClearAllNonRxAlerts(I2c5Base);

    USHORT hdr = (USHORT)(
        (((USHORT)NumObj & 0x07U) << 12) |
        (((USHORT)Pd->TxMsgId & 0x07U) << 9) |
        (2U << 6) | // PD 3.0 SpecRev
        (Pd->DataRoleDfp ? (1U << 5) : 0U) |
        ((USHORT)MsgType & 0x1FU)
    );

    UCHAR tx[31];
    UCHAR byteCnt = (UCHAR)(2U + NumObj * 4U);
    tx[0] = byteCnt;
    tx[1] = (UCHAR)(hdr & 0xFFU);
    tx[2] = (UCHAR)((hdr >> 8) & 0xFFU);
    for (UCHAR i = 0; i < NumObj; i++) {
        ULONG obj = Objs ? Objs[i] : 0;
        UCHAR b = (UCHAR)(3U + i * 4U);
        tx[b]      = (UCHAR)(obj & 0xFFU);
        tx[b + 1U] = (UCHAR)((obj >> 8) & 0xFFU);
        tx[b + 2U] = (UCHAR)((obj >> 16) & 0xFFU);
        tx[b + 3U] = (UCHAR)((obj >> 24) & 0xFFU);
    }

    if (!PdWriteTxBufChunked(I2c5Base, tx, (USHORT)(byteCnt + 1U))) {
        BattLogWrite(Log, "PD: TX msg=%u buf write failed", MsgType);
        return FALSE;
    }

    // TRANSMIT = 0x20 (SOP, 2 retries — matches Android 5-0034_regs.txt 0050: 20)
    if (!BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_TRANSMIT, 0x20U)) {
        BattLogWrite(Log, "PD: TX msg=%u TRANSMIT write failed", MsgType);
        return FALSE;
    }

    USHORT lastAlert = 0;
    ULONGLONG startMs = BattTickMs();
    for (;;) {
        USHORT alert = 0;
        if (BattI2cRead16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, &alert)) {
            lastAlert = alert;
            if (alert & TCPC_ALERT_TX_SUCCESS) {
                BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, TCPC_ALERT_TX_ALL);
                Pd->TxMsgId = (UCHAR)((Pd->TxMsgId + 1U) & 0x07U);
                return TRUE;
            }
            if (alert & (TCPC_ALERT_TX_FAILED | TCPC_ALERT_TX_DISCARDED)) {
                BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, TCPC_ALERT_TX_ALL);
                const CHAR *why = (alert & TCPC_ALERT_TX_DISCARDED) ? "TX_DISC" : "TX_FAIL";
                BattLogWrite(Log, "PD: TX msg=%u %s alert=0x%04X", MsgType, why, alert);
                return FALSE;
            }
        }
        if ((BattTickMs() - startMs) >= 40ULL) {
            BattLogWrite(Log, "PD: TX msg=%u timeout alert=0x%04X", MsgType, lastAlert);
            return FALSE;
        }
        MtkDelayMs(1);
    }
}

static __inline VOID PdParseSourceCaps(
    _Inout_ PMT6375_PD_STATE Pd,
    _In_ UCHAR NumObj,
    _In_reads_(NumObj) const ULONG *Objs,
    _In_opt_ PBATT_LOGGER Log
) {
    Pd->CapCount = 0;
    Pd->CapsValid = FALSE;
    Pd->PdContractActive = FALSE;
    if (NumObj > PD_MAX_CAPS) NumObj = PD_MAX_CAPS;

    for (UCHAR i = 0; i < NumObj; i++) {
        ULONG raw = Objs[i];
        ULONG pdoType = (raw >> 30) & 0x03U;
        PPD_CAP_ENTRY cap = &Pd->Caps[Pd->CapCount];
        RtlZeroMemory(cap, sizeof(*cap));
        cap->ObjPos = (UCHAR)(i + 1U);
        cap->RawPdo = raw;

        if (pdoType == 0U) { // Fixed supply
            cap->IsPps = FALSE;
            cap->MinMv = ((raw >> 10) & 0x3FFUL) * 50UL;
            cap->MaxMv = cap->MinMv;
            cap->MaxMa = (raw & 0x3FFUL) * 10UL;
            cap->MaxPowerMw = (cap->MaxMv * cap->MaxMa) / 1000UL;
            Pd->CapCount++;
            BattLogWrite(Log, "PD CAP[%u] FIXED raw=0x%08X %lumV %lumA (%lu.%luW)",
                cap->ObjPos, raw, cap->MaxMv, cap->MaxMa,
                cap->MaxPowerMw / 1000UL, (cap->MaxPowerMw % 1000UL) / 100UL);
        } else if (pdoType == 3U && ((raw >> 28) & 0x03U) == 0U) { // PPS APDO
            cap->IsPps = TRUE;
            cap->MinMv = ((raw >> 8) & 0xFFUL) * 100UL;
            cap->MaxMv = ((raw >> 17) & 0xFFUL) * 100UL;
            cap->MaxMa = (raw & 0x7FUL) * 50UL;
            cap->MaxPowerMw = (cap->MaxMv * cap->MaxMa) / 1000UL;
            Pd->CapCount++;
            BattLogWrite(Log, "PD CAP[%u] PPS   raw=0x%08X %lu-%lumV %lumA (%lu.%luW)",
                cap->ObjPos, raw, cap->MinMv, cap->MaxMv, cap->MaxMa,
                cap->MaxPowerMw / 1000UL, (cap->MaxPowerMw % 1000UL) / 100UL);
        } else {
            BattLogWrite(Log, "PD CAP[%u] OTHER raw=0x%08X type=%lu", cap->ObjPos, raw, pdoType);
        }
    }
    Pd->CapsValid = (Pd->CapCount > 0U);
}

static __inline BOOLEAN PdWaitSourceCapMsg(
    _In_opt_ volatile UCHAR *I2c5Base,
    _Inout_ PMT6375_PD_STATE Pd,
    _In_ ULONG TimeoutMs,
    _In_opt_ PBATT_LOGGER Log
) {
    ULONGLONG startMs = BattTickMs();
    for (;;) {
        ULONG elapsed = (ULONG)(BattTickMs() - startMs);
        if (elapsed >= TimeoutMs) return FALSE;
        UCHAR msgType = 0, numObj = 0;
        ULONG objs[PD_MAX_CAPS];
        PD_RX_RESULT res = PdPollRx(I2c5Base, Pd, &msgType, &numObj, objs, TimeoutMs - elapsed, Log);
        if (res == PD_RX_MSG && numObj > 0 && msgType == PD_DATA_SOURCE_CAP) {
            PdParseSourceCaps(Pd, numObj, objs, Log);
            return Pd->CapsValid;
        }
        if (res == PD_RX_TIMEOUT || res == PD_RX_ERROR) {
            return FALSE;
        }
    }
}

static __inline BOOLEAN PdRequestFixed(
    _In_opt_ volatile UCHAR *I2c5Base,
    _Inout_ PMT6375_PD_STATE Pd,
    _In_ UCHAR ObjPos,
    _In_ ULONG OpMa,
    _In_ ULONG MaxMa,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base || ObjPos == 0 || ObjPos > PD_MAX_CAPS) return FALSE;
    ULONG opUnit = (OpMa / 10UL) & 0x3FFUL;
    ULONG maxUnit = (MaxMa / 10UL) & 0x3FFUL;
    ULONG rdo = ((ULONG)ObjPos << 28) | (1UL << 24) /* NoUsbSuspend */ | (opUnit << 10) | maxUnit;

    if (!PdSendMsg(I2c5Base, Pd, PD_DATA_REQUEST, 1, &rdo, Log)) {
        BattLogWrite(Log, "PD: Fixed REQ(%u, %lumA) TX fail", ObjPos, OpMa);
        return FALSE;
    }

    BOOLEAN accepted = FALSE;
    ULONGLONG startMs = BattTickMs();
    for (;;) {
        ULONG elapsed = (ULONG)(BattTickMs() - startMs);
        if (elapsed >= 400UL) break;
        UCHAR msgType = 0, numObj = 0;
        ULONG objs[PD_MAX_CAPS];
        PD_RX_RESULT res = PdPollRx(I2c5Base, Pd, &msgType, &numObj, objs, 400UL - elapsed, Log);
        if (res != PD_RX_MSG) break;
        if (numObj == 0 && msgType == PD_CTRL_ACCEPT) {
            accepted = TRUE;
            break;
        }
        if (numObj == 0 && (msgType == PD_CTRL_REJECT || msgType == PD_CTRL_WAIT)) {
            BattLogWrite(Log, "PD: Fixed REQ(%u) rejected/wait (%u)", ObjPos, msgType);
            return FALSE;
        }
        if (numObj > 0 && msgType == PD_DATA_SOURCE_CAP) {
            PdParseSourceCaps(Pd, numObj, objs, Log);
            return FALSE;
        }
    }
    if (!accepted) return FALSE;

    startMs = BattTickMs();
    for (;;) {
        ULONG elapsed = (ULONG)(BattTickMs() - startMs);
        if (elapsed >= 600UL) break;
        UCHAR msgType = 0, numObj = 0;
        ULONG objs[PD_MAX_CAPS];
        PD_RX_RESULT res = PdPollRx(I2c5Base, Pd, &msgType, &numObj, objs, 600UL - elapsed, Log);
        if (res != PD_RX_MSG) break;
        if (numObj == 0 && msgType == PD_CTRL_PS_RDY) {
            Pd->PdContractActive = TRUE;
            Pd->ActiveObjPos = ObjPos;
            Pd->ActiveIsPps = FALSE;
            Pd->ActiveReqMv = (ObjPos <= Pd->CapCount) ? Pd->Caps[ObjPos - 1].MaxMv : 5000UL;
            Pd->ActiveReqMa = OpMa;
            Pd->LastRequestTickMs = BattTickMs();
            return TRUE;
        }
        if (numObj > 0 && msgType == PD_DATA_SOURCE_CAP) {
            PdParseSourceCaps(Pd, numObj, objs, Log);
            return FALSE;
        }
    }
    return FALSE;
}

static __inline BOOLEAN PdRequestPps(
    _In_opt_ volatile UCHAR *I2c5Base,
    _Inout_ PMT6375_PD_STATE Pd,
    _In_ UCHAR ObjPos,
    _In_ ULONG ReqMv,
    _In_ ULONG ReqMa,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base || ObjPos == 0 || ObjPos > PD_MAX_CAPS) return FALSE;
    ULONG mvUnit = ((ReqMv / 20UL) & 0x7FFUL);
    ULONG maUnit = ((ReqMa / 50UL) & 0x7FUL);
    ULONG rdo = ((ULONG)ObjPos << 28) | (1UL << 24) /* NoUsbSuspend */ | (mvUnit << 9) | maUnit;

    if (!PdSendMsg(I2c5Base, Pd, PD_DATA_REQUEST, 1, &rdo, Log)) {
        BattLogWrite(Log, "PD: PPS REQ(%u, %lumV, %lumA) TX fail", ObjPos, ReqMv, ReqMa);
        return FALSE;
    }

    BOOLEAN accepted = FALSE;
    ULONGLONG startMs = BattTickMs();
    for (;;) {
        ULONG elapsed = (ULONG)(BattTickMs() - startMs);
        if (elapsed >= 400UL) break;
        UCHAR msgType = 0, numObj = 0;
        ULONG objs[PD_MAX_CAPS];
        PD_RX_RESULT res = PdPollRx(I2c5Base, Pd, &msgType, &numObj, objs, 400UL - elapsed, Log);
        if (res != PD_RX_MSG) break;
        if (numObj == 0 && msgType == PD_CTRL_ACCEPT) {
            accepted = TRUE;
            break;
        }
        if (numObj == 0 && (msgType == PD_CTRL_REJECT || msgType == PD_CTRL_WAIT)) {
            BattLogWrite(Log, "PD: PPS REQ(%u, %lumV, %lumA) rej/wait=%u", ObjPos, ReqMv, ReqMa, msgType);
            return FALSE;
        }
        if (numObj > 0 && msgType == PD_DATA_SOURCE_CAP) {
            PdParseSourceCaps(Pd, numObj, objs, Log);
            return FALSE;
        }
    }
    if (!accepted) return FALSE;

    startMs = BattTickMs();
    for (;;) {
        ULONG elapsed = (ULONG)(BattTickMs() - startMs);
        if (elapsed >= 600UL) break;
        UCHAR msgType = 0, numObj = 0;
        ULONG objs[PD_MAX_CAPS];
        PD_RX_RESULT res = PdPollRx(I2c5Base, Pd, &msgType, &numObj, objs, 600UL - elapsed, Log);
        if (res != PD_RX_MSG) break;
        if (numObj == 0 && msgType == PD_CTRL_PS_RDY) {
            Pd->PdContractActive = TRUE;
            Pd->ActiveObjPos = ObjPos;
            Pd->ActiveIsPps = TRUE;
            Pd->ActiveReqMv = mvUnit * 20UL;
            Pd->ActiveReqMa = maUnit * 50UL;
            Pd->LastRequestTickMs = BattTickMs();
            return TRUE;
        }
        if (numObj > 0 && msgType == PD_DATA_SOURCE_CAP) {
            PdParseSourceCaps(Pd, numObj, objs, Log);
            return FALSE;
        }
    }
    return FALSE;
}

static __inline BOOLEAN PdDiscoverSourceCaps(
    _In_opt_ volatile UCHAR *I2c5Base,
    _Inout_ PMT6375_PD_STATE Pd,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base) return FALSE;
    PdExitLowPowerMode(I2c5Base);
    PdUpdateOrientation(I2c5Base, Pd);
    PdClearAllNonRxAlerts(I2c5Base);
    if (!Pd->Attached) return FALSE;

    // 1. Wait 450 ms continuously for unsolicited Source_Capabilities
    if (PdWaitSourceCapMsg(I2c5Base, Pd, 450UL, Log)) {
        return TRUE;
    }

    // 2. Send Get_Source_Cap (up to 3 tries, check if pre-TX RX drain already parsed caps)
    for (ULONG t = 0; t < 3; t++) {
        if (PdSendMsg(I2c5Base, Pd, PD_CTRL_GET_SOURCE_CAP, 0, NULL, Log)) {
            if (Pd->CapsValid || PdWaitSourceCapMsg(I2c5Base, Pd, 250UL, Log)) {
                return TRUE;
            }
        } else if (Pd->CapsValid) {
            return TRUE;
        }
        MtkDelayMs(30);
    }

    // 3. Send Soft_Reset (reset TxMsgId = 0), wait Accept/Source_Cap, then Get_Source_Cap
    BattLogWrite(Log, "PD: trying Soft_Reset");
    Pd->TxMsgId = 0;
    if (PdSendMsg(I2c5Base, Pd, PD_CTRL_SOFT_RESET, 0, NULL, Log)) {
        if (Pd->CapsValid) return TRUE;
        if (PdWaitSourceCapMsg(I2c5Base, Pd, 300UL, Log)) {
            return TRUE;
        }
        if (PdSendMsg(I2c5Base, Pd, PD_CTRL_GET_SOURCE_CAP, 0, NULL, Log)) {
            if (Pd->CapsValid || PdWaitSourceCapMsg(I2c5Base, Pd, 250UL, Log)) {
                return TRUE;
            }
        }
    } else if (Pd->CapsValid) {
        return TRUE;
    }

    // 4. Last resort: 1x Hard_Reset if still attached with VBUS present
    if (!Pd->CapsValid && PdIsAttached(I2c5Base, NULL)) {
        BattLogWrite(Log, "PD: trying 1x Hard_Reset");
        PdClearAllNonRxAlerts(I2c5Base);
        BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, 0xFFFFU);
        BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_TRANSMIT, 0x05U); // HardReset
        Pd->TxMsgId = 0;
        Pd->PdContractActive = FALSE;
        Pd->DataRoleDfp = FALSE;
        Pd->XiaomiAuthAttempted = FALSE;
        Pd->XiaomiAuthVerified = FALSE;
        Pd->AdapterId = 0;

        // Wait up to 1200 ms for VBUS_PRESENT (0x9F[5]) or vbus >= 3500mV after Hard_Reset
        ULONGLONG hrStart = BattTickMs();
        BOOLEAN vbusBack = FALSE;
        MtkDelayMs(200);
        while ((BattTickMs() - hrStart) < 1200ULL) {
            UCHAR r9f = 0;
            if ((BattI2cRead8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MT_PWR_STAT, &r9f) &&
                 (r9f & TCPC_MT_PWR_VBUS_PRESENT) != 0) ||
                PdReadVbusMv(I2c5Base) >= 3500UL) {
                vbusBack = TRUE;
                break;
            }
            MtkDelayMs(20);
        }
        PdExitLowPowerMode(I2c5Base);
        PdClearAllNonRxAlerts(I2c5Base);
        BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MSG_HEADER_INFO, 0x02U);
        BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_RECEIVE_DETECT, 0x21U);
        BattLogWrite(Log, "PD: post-HardReset vbusBack=%u vbus=%lumV", vbusBack ? 1 : 0, PdReadVbusMv(I2c5Base));
        if (PdWaitSourceCapMsg(I2c5Base, Pd, 1200UL, Log)) {
            return TRUE;
        }
    }

    BattLogWrite(Log, "PD: no Source_Capabilities received");
    return FALSE;
}

static __inline BOOLEAN PdRequestDrSwapToDfp(
    _In_opt_ volatile UCHAR *I2c5Base,
    _Inout_ PMT6375_PD_STATE Pd,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base) return FALSE;
    if (Pd->DataRoleDfp) return TRUE;

    if (!PdSendMsg(I2c5Base, Pd, PD_CTRL_DR_SWAP, 0, NULL, Log)) {
        BattLogWrite(Log, "PD: DR_Swap TX fail");
        return FALSE;
    }

    ULONGLONG startMs = BattTickMs();
    for (;;) {
        ULONG elapsed = (ULONG)(BattTickMs() - startMs);
        if (elapsed >= 300UL) break;
        UCHAR msgType = 0, numObj = 0;
        ULONG objs[PD_MAX_CAPS];
        PD_RX_RESULT res = PdPollRx(I2c5Base, Pd, &msgType, &numObj, objs, 300UL - elapsed, Log);
        if (res != PD_RX_MSG) break;
        if (numObj == 0U && msgType == PD_CTRL_ACCEPT) {
            Pd->DataRoleDfp = TRUE;
            BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MSG_HEADER_INFO, 0x0AU);
            BattLogWrite(Log, "PD: DR_Swap -> DFP OK");
            return TRUE;
        }
        if (numObj == 0U && (msgType == PD_CTRL_REJECT || msgType == PD_CTRL_WAIT)) {
            BattLogWrite(Log, "PD: DR_Swap rejected/wait (%u)", msgType);
            return FALSE;
        }
        if (numObj > 0U && msgType == PD_DATA_SOURCE_CAP) {
            PdParseSourceCaps(Pd, numObj, objs, Log);
        }
    }
    BattLogWrite(Log, "PD: DR_Swap timeout");
    return FALSE;
}

static __inline BOOLEAN PdPeekUnsolicitedRx(
    _In_opt_ volatile UCHAR *I2c5Base,
    _Inout_ PMT6375_PD_STATE Pd,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base) return FALSE;
    USHORT alert = 0;
    if (!BattI2cRead16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, &alert)) {
        return FALSE;
    }
    if ((alert & TCPC_ALERT_RX_STATUS) == 0U) {
        return FALSE;
    }
    UCHAR rx[32];
    BOOLEAN readOk = PdReadRxBuf16x2(I2c5Base, rx);
    BattI2cWrite16LE(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_ALERT, TCPC_ALERT_RX_STATUS);
    if (readOk && rx[1] == 0U && rx[0] >= 3U) {
        USHORT hdr = (USHORT)((USHORT)rx[2] | ((USHORT)rx[3] << 8));
        UCHAR msgType = (UCHAR)(hdr & 0x1FU);
        UCHAR numObj = (UCHAR)((hdr >> 12) & 0x07U);
        BattLogWrite(Log, "PD RX(async): cnt=%u ft=%u hdr=0x%04X type=%u nobj=%u",
            rx[0], rx[1], hdr, msgType, numObj);
        if ((hdr & 0x8000U) == 0 && msgType == PD_CTRL_DR_SWAP && numObj == 0U) {
            BattLogWrite(Log, "PD RX(async): DR_Swap received -> sending ACCEPT (DFP)");
            if (PdSendMsg(I2c5Base, Pd, PD_CTRL_ACCEPT, 0, NULL, Log)) {
                Pd->DataRoleDfp = TRUE;
                BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MSG_HEADER_INFO, 0x0AU);
            }
            return FALSE;
        }
        if ((hdr & 0x8000U) == 0 && msgType == PD_DATA_SOURCE_CAP && numObj > 0U) {
            ULONG caps[PD_MAX_CAPS];
            if (numObj > PD_MAX_CAPS) numObj = PD_MAX_CAPS;
            for (UCHAR i = 0; i < numObj; i++) {
                UCHAR b = (UCHAR)(4U + i * 4U);
                caps[i] =
                    ((ULONG)rx[b]) |
                    ((ULONG)rx[b + 1U] << 8) |
                    ((ULONG)rx[b + 2U] << 16) |
                    ((ULONG)rx[b + 3U] << 24);
            }
            PdParseSourceCaps(Pd, numObj, caps, Log);
            return Pd->CapsValid;
        }
    }
    return FALSE;
}

#endif // _MT6899_MT6375_H_
