#ifndef _MT6899_SC8581_H_
#define _MT6899_SC8581_H_

#include <ntddk.h>
#include "mt6899_i2c_lock.h"
#include "mt6899_batt_log.h"

//
// Southchip SC8581 Switched-Capacitor Charge Pump on I2C10 (0x11280000), slave 0x6F
// Verified bit-for-bit against sc858x_charger.ko (sc858x_init_device / ops_cp_*) on rodin:
//   Reg 0x6E = 0x81 (Device ID)
//   Reg 0x03[3:0] = VAC1/USB_OVP: 0x0B=22V (4:1), 0x03=14V (2:1), 0x0F=6.5V (1:1)
//   Reg 0x05[7:2] = VBUS_OVP (0x28=40 -> 22V in 4:1, 11V in 2:1, 6V in 1:1)
//   Reg 0x06[4:0] = IBUS_OCP (2500mA + val*125mA)
//   Reg 0x0A[1]   = CP_ACTIVE / CHG_EN status (read by ops_cp_get_charge_enabled)
//   Reg 0x0B      = CHG_EN[7], ACDRV_MANUAL[5], OVPGATE/USB_GATE[3]
//   Reg 0x0E      = SENSE_R[4], REG_RST[3], WORK_MODE[2:0] (0=4:1, 1=2:1, 2=1:1)
//   Reg 0x10      = STAT0
//   Reg 0x15[7]   = ADC_EN
//   Reg 0x17..0x18 (BE16) = IBUS_ADC (1.5625 mA/LSB = raw*15625/10000)
//   Reg 0x19..0x1A (BE16) = VBUS_ADC (6.25 mV/LSB   = raw*625/100)
//   Reg 0x27..0x28 (BE16) = TDIE_ADC (0.5 degC/LSB  = raw/2)
//   Reg 0x40[7]   = init bit (sc858x_reg_fields[55] = 1)
//   Reg 0x7C      = 0x01 (explicit regmap_write(0x7C, 0x01) in sc858x_init_device!)
//
#define SC8581_I2C_ADDR             0x6FU
#define SC8581_REG_CHIP_ID          0x6EU
#define SC8581_CHIP_ID_VAL          0x81U

#define SC8581_REG_VAC1_OVP         0x03U
#define SC8581_REG_VAC2_OVP         0x04U
#define SC8581_REG_VBUS_OVP         0x05U
#define SC8581_REG_IBUS_OCP         0x06U
#define SC8581_REG_CONV_STAT        0x0AU
#define SC8581_REG_CTRL1            0x0BU
#define SC8581_REG_CTRL2            0x0CU
#define SC8581_REG_CTRL3            0x0DU
#define SC8581_REG_WORK_MODE        0x0EU
#define SC8581_REG_CTRL5            0x0FU
#define SC8581_REG_STAT0            0x10U
#define SC8581_REG_FLAG0            0x11U
#define SC8581_REG_FLAG1            0x12U
#define SC8581_REG_FLAG2            0x13U
#define SC8581_REG_FLAG3            0x14U
#define SC8581_REG_ADC_CTRL         0x15U
#define SC8581_REG_ADC_FN_DIS       0x16U
#define SC8581_REG_IBUS_ADC         0x17U
#define SC8581_REG_VBUS_ADC         0x19U
#define SC8581_REG_VUSB_ADC         0x1BU
#define SC8581_REG_VWPC_ADC         0x1DU
#define SC8581_REG_VOUT_ADC         0x21U
#define SC8581_REG_IBAT_ADC         0x23U
#define SC8581_REG_TDIE_ADC         0x27U
#define SC8581_REG_DIAG_29          0x29U
#define SC8581_REG_CTRL_40          0x40U
#define SC8581_REG_HIDDEN_79        0x79U
#define SC8581_REG_HIDDEN_7C        0x7CU

#define SC8581_CONV_STAT_CP_ACTIVE  0x02U
#define SC8581_CTRL1_CHG_EN         0x80U
#define SC8581_CTRL1_ACDRV_MANUAL   0x20U
#define SC8581_CTRL1_OVPGATE_EN     0x08U

#define SC8581_MODE_4_1             0U
#define SC8581_MODE_2_1             1U
#define SC8581_MODE_1_1             2U

typedef struct _SC8581_TELEMETRY {
    ULONG   VbusMv;
    ULONG   VusbMv;
    ULONG   VwpcMv;
    ULONG   VoutMv;
    ULONG   IbusMa;
    ULONG   IbatMa;
    LONG    TdieC;
    BOOLEAN Enabled;
    ULONG   FaultFlags;     // [31:24]=F3, [23:16]=F2, [15:8]=F1, [7:0]=F0
} SC8581_TELEMETRY, *PSC8581_TELEMETRY;

static __inline BOOLEAN Sc8581ReadTelemetry(
    _In_opt_ volatile UCHAR *I2c10Base,
    _Out_ PSC8581_TELEMETRY Out
);

static __inline BOOLEAN Sc8581Probe(_In_opt_ volatile UCHAR *I2c10Base, _Out_ PUCHAR OutChipId) {
    *OutChipId = 0;
    if (!I2c10Base) return FALSE;
    UCHAR id = 0;
    if (!BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CHIP_ID, &id)) {
        return FALSE;
    }
    *OutChipId = id;
    return (id == SC8581_CHIP_ID_VAL);
}

static __inline VOID Sc8581DumpRegs(
    _In_opt_ volatile UCHAR *I2c10Base,
    _In_opt_ PBATT_LOGGER Log,
    _In_z_ const CHAR *Tag
) {
    if (!I2c10Base) return;
    UCHAR r[0x17];
    RtlZeroMemory(r, sizeof(r));
    for (UCHAR reg = 0; reg <= 0x16U; reg++) {
        (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, reg, &r[reg]);
    }
    UCHAR r29 = 0, r40 = 0, r79 = 0, r7c = 0;
    (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_DIAG_29, &r29);
    (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL_40, &r40);
    (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_HIDDEN_79, &r79);
    (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_HIDDEN_7C, &r7c);

    BattLogWrite(Log,
        "SC8581 REGS[%s]: 00-07=%02X %02X %02X %02X %02X %02X %02X %02X 08-0F=%02X %02X %02X %02X %02X %02X %02X %02X 10-16=%02X %02X %02X %02X %02X %02X %02X 29=%02X 40=%02X 79=%02X 7C=%02X",
        Tag,
        r[0x00], r[0x01], r[0x02], r[0x03], r[0x04], r[0x05], r[0x06], r[0x07],
        r[0x08], r[0x09], r[0x0A], r[0x0B], r[0x0C], r[0x0D], r[0x0E], r[0x0F],
        r[0x10], r[0x11], r[0x12], r[0x13], r[0x14], r[0x15], r[0x16], r29, r40, r79, r7c);

    SC8581_TELEMETRY adc;
    (VOID)Sc8581ReadTelemetry(I2c10Base, &adc);
    BattLogWrite(Log,
        "SC8581 ADC[%s]: VBUS=%lu VUSB=%lu VWPC=%lu VOUT=%lu IBUS=%lu IBAT=%lu TDIE=%ld",
        Tag, adc.VbusMv, adc.VusbMv, adc.VwpcMv, adc.VoutMv, adc.IbusMa, adc.IbatMa, adc.TdieC);
}

static __inline BOOLEAN Sc8581InitDevice(
    _In_opt_ volatile UCHAR *I2c10Base,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c10Base) return FALSE;

    // Exact match to sc858x_charger.ko :: sc858x_init_device:
    // Step 0: REG_RST (reg 0x0E[3] = 1)
    (VOID)BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_WORK_MODE, 0x08U, 0x08U);
    MtkDelayMs(10);

    // Step 1: Bitfield-only updates preserving factory default bits on 0x00, 0x07, 0x08, 0x09, 0x0A, 0x40
    BOOLEAN ok = TRUE;
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, 0x01U, 0x9FU, 0x82U); // bat_ovp_dis=1, bat_ovp_th=2
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, 0x02U, 0x8FU, 0x84U); // bat_ocp_dis=1, bat_ocp_th=4
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_VAC1_OVP, 0x0FU, 0x0AU); // usb_ovp_th=0xA
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_VAC2_OVP, 0x0FU, 0x0AU); // wpc_ovp_th=0xA
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_VBUS_OVP, 0xFFU, 0xA1U); // bus_ovp_th=0x28, out_ovp_th=1
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_IBUS_OCP, 0x9FU, 0x11U); // bus_ocp_dis=0, th=0x11
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, 0x07U, 0x30U, 0x10U); // bus_ucp_fall_dg=1
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, 0x08U, 0x07U, 0x02U); // pmid2out_ovp_th=2
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, 0x09U, 0x07U, 0x04U); // pmid2out_uvp_th=4
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL2, 0xF9U, 0x60U); // fsw_set=12, acdrv_hi_en=0
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL3, 0x7FU, 0x00U); // ss_timeout=0, wd_timeout=0
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_WORK_MODE, 0xD7U, 0x11U); // [7]=0,[6]=0,sense_r=1,mode=1
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL5, 0x3FU, 0x30U); // tsbat_flt_dis=1,tshut_dis=1,OVPs on
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_ADC_CTRL, 0x80U, 0x80U); // ADC_EN=1
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL_40, 0x80U, 0x80U); // field[55]=1
    ok &= BattI2cWrite8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_HIDDEN_7C, 0x01U); // critical hidden init reg!
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL1, 0xA8U, SC8581_CTRL1_OVPGATE_EN); // CHG_EN=0, ACDRV_MANUAL=0, USB_GATE=1

    // Clear latched fault flags by reading FLAG0..3
    UCHAR f[4] = {0, 0, 0, 0};
    (VOID)BattI2cReadBuf(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_FLAG0, f, 4);

    BattLogWrite(Log, "SC8581: InitDevice ok=%u", ok ? 1 : 0);
    Sc8581DumpRegs(I2c10Base, Log, "INIT");
    return ok;
}

static __inline BOOLEAN Sc8581EnableCharge(
    _In_opt_ volatile UCHAR *I2c10Base,
    _In_ BOOLEAN Enable,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c10Base) return FALSE;
    // Update only CHG_EN bit (0x0B[7]), preserving all other bits (matching ops_cp_enable_charge)
    if (!BattI2cUpdateBits8(
            I2c10Base,
            SC8581_I2C_ADDR,
            SC8581_REG_CTRL1,
            SC8581_CTRL1_CHG_EN,
            Enable ? SC8581_CTRL1_CHG_EN : 0x00U)) {
        BattLogWrite(Log, "SC8581: write CHG_EN=%u failed", Enable ? 1 : 0);
        return FALSE;
    }
    if (Enable) {
        UCHAR rb0 = 0, a0 = 0, rb1 = 0, a1 = 0, rb2 = 0, a2 = 0, r10 = 0, r13 = 0;
        (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL1, &rb0);
        (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CONV_STAT, &a0);
        MtkDelayMs(15);
        (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL1, &rb1);
        (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CONV_STAT, &a1);
        MtkDelayMs(85);
        if (!BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL1, &rb2)) {
            return FALSE;
        }
        (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CONV_STAT, &a2);
        (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_STAT0, &r10);
        (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_FLAG2, &r13);

        BOOLEAN isOn = ((rb2 & SC8581_CTRL1_CHG_EN) != 0) || ((a2 & SC8581_CONV_STAT_CP_ACTIVE) != 0);
        BattLogWrite(Log, "SC8581: CHG_EN=1 t0=%02X/%02X t15=%02X/%02X t100=%02X/%02X r10=%02X r13=%02X on=%u",
            rb0, a0, rb1, a1, rb2, a2, r10, r13, isOn ? 1 : 0);
        if (!isOn) {
            Sc8581DumpRegs(I2c10Base, Log, "EN_FAIL");
            return FALSE;
        }
        return TRUE;
    }

    UCHAR rb = 0, r0a = 0, r10 = 0;
    if (!BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL1, &rb)) {
        return FALSE;
    }
    (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CONV_STAT, &r0a);
    (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_STAT0, &r10);

    BOOLEAN isOn = ((rb & SC8581_CTRL1_CHG_EN) != 0) || ((r0a & SC8581_CONV_STAT_CP_ACTIVE) != 0);
    if (isOn) {
        BattLogWrite(Log, "SC8581: CHG_EN verify mismatch want=0 rb=0x%02X r0a=0x%02X r10=0x%02X",
            rb, r0a, r10);
        Sc8581DumpRegs(I2c10Base, Log, "EN_FAIL");
        return FALSE;
    }
    return TRUE;
}

static __inline BOOLEAN Sc8581ConfigureMode(
    _In_opt_ volatile UCHAR *I2c10Base,
    _In_ UCHAR Mode,
    _In_ ULONG MaxApdoMa,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c10Base || Mode > SC8581_MODE_1_1) return FALSE;

    // Disable CHG_EN before changing WORK_MODE or OVP/OCP thresholds
    if (!BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL1, SC8581_CTRL1_CHG_EN, 0x00U)) {
        BattLogWrite(Log, "SC8581: failed to disable before mode=%u config", Mode);
        return FALSE;
    }

    // Verified rodin DT / ops_cp_device_init register values (bitfield updates only!):
    //   Reg 0x03[3:0] (VAC1/USB OVP): 4:1=0x0B (22V), 2:1=0x03 (14V), 1:1=0x0F (6.5V)
    //   Reg 0x06[4:0] (IBUS_OCP):     4:1=0x11 (4625mA), 2:1=0x1D (6125mA for 67W) or 0x14 (5000mA), 1:1=0x18 (5500mA)
    UCHAR vac1Ovp = 0x03U;
    UCHAR ibusOcp = 0x14U;
    if (Mode == SC8581_MODE_4_1) {
        vac1Ovp = 0x0BU; // 22000 mV
        ibusOcp = 0x11U; // 4625 mA
    } else if (Mode == SC8581_MODE_2_1) {
        vac1Ovp = 0x03U; // 14000 mV
        ibusOcp = (MaxApdoMa >= 5500UL) ? 0x1DU : 0x14U; // 6125 mA or 5000 mA
    } else {
        vac1Ovp = 0x0FU; // 6500 mV
        ibusOcp = 0x18U; // 5500 mA
    }

    BOOLEAN ok = TRUE;
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_WORK_MODE, 0x07U, (UCHAR)(Mode & 0x07U));
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_VBUS_OVP, 0xFCU, 0xA0U); // val=40 (0x28 << 2), preserve out_ovp
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_IBUS_OCP, 0x1FU, ibusOcp);
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_VAC1_OVP, 0x0FU, vac1Ovp);
    ok &= BattI2cUpdateBits8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_ADC_CTRL, 0x80U, 0x80U); // ADC_EN=1

    // Clear latched fault flags (including 0x07 IBUS_UCP flags set during Buck charging)
    UCHAR r07 = 0;
    (VOID)BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, 0x07U, &r07);
    UCHAR f[4] = {0, 0, 0, 0};
    (VOID)BattI2cReadBuf(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_FLAG0, f, 4);

    BattLogWrite(Log, "SC8581: cfg mode=%s ok=%u vac1=0x%02X ocp=0x%02X maxApdoMa=%lu r07=0x%02X flg=%02X%02X%02X%02X",
        (Mode == SC8581_MODE_4_1) ? "4:1" : ((Mode == SC8581_MODE_2_1) ? "2:1" : "1:1"),
        ok ? 1 : 0, vac1Ovp, ibusOcp, MaxApdoMa, r07, f[3], f[2], f[1], f[0]);
    return ok;
}

static __inline BOOLEAN Sc8581ReadTelemetry(
    _In_opt_ volatile UCHAR *I2c10Base,
    _Out_ PSC8581_TELEMETRY Out
) {
    RtlZeroMemory(Out, sizeof(*Out));
    if (!I2c10Base) return FALSE;

    USHORT ibusRaw = 0, vbusRaw = 0, vusbRaw = 0, vwpcRaw = 0, voutRaw = 0, ibatRaw = 0, tdieRaw = 0;
    UCHAR ctrl1 = 0, convStat = 0;
    UCHAR flg[4] = {0, 0, 0, 0};

    BOOLEAN vOk = BattI2cRead16BE(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_VBUS_ADC, &vbusRaw);
    BOOLEAN vusbOk = BattI2cRead16BE(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_VUSB_ADC, &vusbRaw);
    BOOLEAN vwpcOk = BattI2cRead16BE(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_VWPC_ADC, &vwpcRaw);
    BOOLEAN voutOk = BattI2cRead16BE(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_VOUT_ADC, &voutRaw);
    BOOLEAN iOk = BattI2cRead16BE(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_IBUS_ADC, &ibusRaw);
    BOOLEAN ibatOk = BattI2cRead16BE(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_IBAT_ADC, &ibatRaw);
    BattI2cRead16BE(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_TDIE_ADC, &tdieRaw);
    BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CTRL1, &ctrl1);
    BattI2cRead8(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_CONV_STAT, &convStat);
    BattI2cReadBuf(I2c10Base, SC8581_I2C_ADDR, SC8581_REG_FLAG0, flg, 4);

    if (vOk) Out->VbusMv = ((ULONG)vbusRaw * 625UL) / 100UL;
    if (vusbOk) Out->VusbMv = ((ULONG)vusbRaw * 625UL) / 100UL;
    if (vwpcOk) Out->VwpcMv = ((ULONG)vwpcRaw * 625UL) / 100UL;
    if (voutOk) Out->VoutMv = ((ULONG)voutRaw * 125UL) / 100UL;
    if (iOk) Out->IbusMa = ((ULONG)ibusRaw * 15625UL) / 10000UL;
    if (ibatOk) Out->IbatMa = ((ULONG)ibatRaw * 375UL) / 100UL;
    Out->TdieC = (LONG)(tdieRaw >> 1);
    Out->Enabled = ((ctrl1 & SC8581_CTRL1_CHG_EN) != 0) || ((convStat & SC8581_CONV_STAT_CP_ACTIVE) != 0);
    Out->FaultFlags =
        ((ULONG)flg[0]) |
        ((ULONG)flg[1] << 8) |
        ((ULONG)flg[2] << 16) |
        ((ULONG)flg[3] << 24);
    return (vOk || iOk);
}

#endif // _MT6899_SC8581_H_
