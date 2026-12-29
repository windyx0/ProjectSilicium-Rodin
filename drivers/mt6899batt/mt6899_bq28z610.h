#ifndef _MT6899_BQ28Z610_H_
#define _MT6899_BQ28Z610_H_

#include <ntddk.h>
#include "mt6899_i2c_lock.h"
#include "mt6899_batt_log.h"

//
// TI BQ28Z610 / NFG1000B Fuel Gauge on I2C10 (0x11280000), slave 0x55
// Verified against bq28z610.ko on rodin:
//   raw Current (0x0C) is ALREADY signed (+ charging / - discharging).
//   Do NOT negate it!
//
#define BQ28Z610_I2C_ADDR       0x55U

#define BQ_REG_TEMP             0x06U   // 0.1 K (unsigned LE16)
#define BQ_REG_VOLT             0x08U   // mV (unsigned LE16)
#define BQ_REG_FLAGS            0x0AU   // BatteryStatus (bit6=DSG, bit5=FC)
#define BQ_REG_CURR             0x0CU   // mA (signed LE16: +chg / -dsg)
#define BQ_REG_RM               0x10U   // mAh (unsigned LE16)
#define BQ_REG_FCC              0x12U   // mAh (unsigned LE16)
#define BQ_REG_AVG_CURR         0x14U   // mA (signed LE16: +chg / -dsg)
#define BQ_REG_CYCLE            0x2AU   // CycleCount (unsigned LE16)
#define BQ_REG_RSOC             0x2CU   // % (0..100, unsigned LE16)
#define BQ_REG_DESIGN_CAP       0x3CU   // mAh (unsigned LE16)

#define BQ_FLAG_FC              0x0020U
#define BQ_FLAG_DSG             0x0040U

#define RODIN_DESIGN_VOLTAGE_MV 3890UL
#define RODIN_DESIGN_MAH_DEF    6000UL

typedef struct _BATT_TELEMETRY {
    ULONG   TemperatureDeciK;
    LONG    TempDeciC;
    ULONG   VoltageMv;
    LONG    CurrentMa;          // + charging, - discharging
    LONG    AvgCurrentMa;       // + charging, - discharging
    ULONG   RemainingMah;
    ULONG   FullChargedMah;
    ULONG   DesignMah;
    ULONG   CycleCount;
    ULONG   RsocPct;
    USHORT  Flags;
    BOOLEAN PowerOnline;
    BOOLEAN ValidHardware;

    // Live charger / PD telemetry
    ULONG   VbusMv;
    ULONG   IbusMa;
    LONG    CpTdieC;
    BOOLEAN CpEnabled;
    UCHAR   CpMode;             // 0=4:1, 1=2:1, 2=1:1
    BOOLEAN PdAttached;
    BOOLEAN Mt6375PwrRdy;
    BOOLEAN OtgActive;

    // Extended PD / UCSI telemetry cached for mt6899chg.sys (v1.1.0.0)
    BOOLEAN PolarityCc2;
    BOOLEAN PdContractActive;
    BOOLEAN ActiveIsPps;
    BOOLEAN XiaomiAuthVerified;
    BOOLEAN Sc8581Present;
    UCHAR   UcState;
    UCHAR   ActiveObjPos;
    UCHAR   CapCount;
    UCHAR   CcStatus;
    UCHAR   RoleCtrl;
    UCHAR   PowerStatus9F;
    UCHAR   ChgStat0;
    UCHAR   IcStat;
    ULONG   AdapterId;
    ULONG   ActiveReqMv;
    ULONG   ActiveReqMa;
    ULONG   TargetFccMa;
    ULONG   RawPdos[7];
} BATT_TELEMETRY, *PBATT_TELEMETRY;

static __inline BOOLEAN Bq28z610ReadWord(
    _In_opt_ volatile UCHAR *I2c10Base,
    _In_ UCHAR Reg,
    _Out_ PUSHORT OutVal,
    _Out_opt_ PUSHORT OutErrStat
) {
    BOOLEAN usedSs = FALSE;
    BOOLEAN ok = BattI2cRead16LEEx(I2c10Base, BQ28Z610_I2C_ADDR, Reg, OutVal, &usedSs, OutErrStat);
    // TI BQ28Z610 / NFG1000B requires >=66 us bus-free time (tBUF) between SBS commands
    KeStallExecutionProcessor(200);
    return ok;
}

static __inline VOID Bq28z610ProbeDiag(
    _In_opt_ volatile UCHAR *I2c10Base,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c10Base) return;
    USHORT origClkDiv = MtkRegRead16(I2c10Base, BATT_I2C_CLOCK_DIV);
    USHORT volt = 0, rsoc = 0, errV = 0, errR = 0;
    BOOLEAN okV = Bq28z610ReadWord(I2c10Base, BQ_REG_VOLT, &volt, &errV);
    BOOLEAN okR = Bq28z610ReadWord(I2c10Base, BQ_REG_RSOC, &rsoc, &errR);
    BattLogWrite(Log, "BQ28Z610 diag clkdiv=0x%04X: volt(ok=%u v=%u err=0x%04X) rsoc(ok=%u r=%u err=0x%04X)",
        origClkDiv, okV ? 1 : 0, volt, errV, okR ? 1 : 0, rsoc, errR);

    if (!okV || !okR) {
        // Test slowing I2C10 from LK clkdiv (~400 kHz) to 0x003F (~100 kHz)
        MtkRegWrite16(I2c10Base, BATT_I2C_CLOCK_DIV, 0x003FU);
        KeStallExecutionProcessor(200);
        volt = 0; rsoc = 0; errV = 0; errR = 0;
        okV = Bq28z610ReadWord(I2c10Base, BQ_REG_VOLT, &volt, &errV);
        okR = Bq28z610ReadWord(I2c10Base, BQ_REG_RSOC, &rsoc, &errR);
        BattLogWrite(Log, "BQ28Z610 diag clkdiv=0x003F (100kHz): volt(ok=%u v=%u err=0x%04X) rsoc(ok=%u r=%u err=0x%04X)",
            okV ? 1 : 0, volt, errV, okR ? 1 : 0, rsoc, errR);
        if (!okV && !okR) {
            MtkRegWrite16(I2c10Base, BATT_I2C_CLOCK_DIV, origClkDiv);
        }
    }
}

static __inline BOOLEAN Bq28z610ReadTelemetry(
    _In_opt_ volatile UCHAR *I2c10Base,
    _Inout_ PBATT_TELEMETRY Out
) {
    if (!I2c10Base || !Out) return FALSE;

    USHORT temp = 0, volt = 0, flags = 0, curRaw = 0, avgRaw = 0;
    USHORT rm = 0, fcc = 0, cyc = 0, rsoc = 0, dc = 0;
    BOOLEAN voltOk = FALSE;
    BOOLEAN rsocOk = FALSE;

    if (Bq28z610ReadWord(I2c10Base, BQ_REG_VOLT, &volt, NULL) &&
        volt >= 2500U && volt <= 5200U) {
        Out->VoltageMv = volt;
        voltOk = TRUE;
    }

    if (Bq28z610ReadWord(I2c10Base, BQ_REG_TEMP, &temp, NULL) &&
        temp >= 2300U && temp <= 3700U) {
        Out->TemperatureDeciK = temp;
        Out->TempDeciC = (LONG)temp - 2731L;
    }

    if (Bq28z610ReadWord(I2c10Base, BQ_REG_FLAGS, &flags, NULL)) {
        Out->Flags = flags;
    }

    if (Bq28z610ReadWord(I2c10Base, BQ_REG_CURR, &curRaw, NULL)) {
        Out->CurrentMa = (LONG)(SHORT)curRaw;
    }

    if (Bq28z610ReadWord(I2c10Base, BQ_REG_AVG_CURR, &avgRaw, NULL)) {
        Out->AvgCurrentMa = (LONG)(SHORT)avgRaw;
    }

    if (Bq28z610ReadWord(I2c10Base, BQ_REG_RM, &rm, NULL) && rm <= 15000U) {
        Out->RemainingMah = rm;
    }

    if (Bq28z610ReadWord(I2c10Base, BQ_REG_FCC, &fcc, NULL) &&
        fcc >= 500U && fcc <= 15000U) {
        Out->FullChargedMah = fcc;
    }

    if (Bq28z610ReadWord(I2c10Base, BQ_REG_CYCLE, &cyc, NULL)) {
        Out->CycleCount = cyc;
    }

    if (Bq28z610ReadWord(I2c10Base, BQ_REG_RSOC, &rsoc, NULL) && rsoc <= 100U) {
        Out->RsocPct = rsoc;
        rsocOk = TRUE;
    }

    if (Bq28z610ReadWord(I2c10Base, BQ_REG_DESIGN_CAP, &dc, NULL) &&
        dc >= 500U && dc <= 15000U) {
        Out->DesignMah = dc;
    } else if (voltOk && rsocOk && Out->DesignMah == 0) {
        Out->DesignMah = (Out->FullChargedMah >= 500UL) ? Out->FullChargedMah : RODIN_DESIGN_MAH_DEF;
    }

    if (voltOk && rsocOk) {
        Out->ValidHardware = TRUE;
        return TRUE;
    }
    return FALSE;
}

#endif // _MT6899_BQ28Z610_H_
