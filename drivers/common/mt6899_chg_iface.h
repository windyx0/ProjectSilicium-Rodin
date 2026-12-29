#ifndef _MT6899_CHG_IFACE_H_
#define _MT6899_CHG_IFACE_H_

#include <ntddk.h>

#define MT6899_BATT_CHG_SYMLINK             L"\\DosDevices\\MT6899BattChg"
#define IOCTL_MT6899_BATT_GET_CHG_TELEMETRY CTL_CODE(FILE_DEVICE_BATTERY, 0x830, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_MT6899_BATT_SET_OTG_FORCE     CTL_CODE(FILE_DEVICE_BATTERY, 0x831, METHOD_BUFFERED, FILE_WRITE_ACCESS)
// Input: ULONG mode (0 = Auto DRP, 1 = Force OTG 5V ON, 2 = Force OTG OFF / Sink-only)

#define MT6899_BATT_CHG_TELEM_VERSION       1UL
#define MT6899_PD_MAX_PDOS                  7U

typedef struct _MT6899_BATT_CHG_TELEMETRY {
    ULONG   Version;            // MT6899_BATT_CHG_TELEM_VERSION (1)
    ULONG   Size;               // sizeof(MT6899_BATT_CHG_TELEMETRY)
    BOOLEAN ValidHardware;
    BOOLEAN Attached;
    BOOLEAN PowerOnline;
    BOOLEAN Mt6375PwrRdy;
    BOOLEAN PolarityCc2;
    BOOLEAN PdContractActive;
    BOOLEAN ActiveIsPps;
    BOOLEAN XiaomiAuthVerified;
    BOOLEAN Sc8581Present;
    BOOLEAN CpEnabled;
    UCHAR   UcState;            // 0=IDLE,1=ATTACHED,2=BUCK,3=CP_ENTRY,4=CP_TUNE,5=CP_EXIT,6=OTG_HOST
    UCHAR   CpMode;             // 0=4:1, 1=2:1, 2=1:1
    UCHAR   ActiveObjPos;       // 1..7
    UCHAR   CapCount;           // 0..7
    UCHAR   CcStatus;           // TCPC reg 0x1D
    UCHAR   RoleCtrl;           // TCPC reg 0x1A
    UCHAR   PowerStatus9F;      // TCPC reg 0x9F
    UCHAR   ChgStat0;           // MT6375 reg 0xE0
    UCHAR   IcStat;             // MT6375 reg 0x34
    BOOLEAN OtgActive;
    ULONG   AdapterId;
    ULONG   ActiveReqMv;
    ULONG   ActiveReqMa;
    ULONG   VbusMv;
    ULONG   IbusMa;
    ULONG   VoltageMv;
    LONG    CurrentMa;
    LONG    TempDeciC;
    LONG    CpTdieC;
    ULONG   RsocPct;
    ULONG   RemainingMah;
    ULONG   FullChargedMah;
    ULONG   DesignMah;
    ULONG   TargetFccMa;
    ULONG   RawPdos[MT6899_PD_MAX_PDOS];
} MT6899_BATT_CHG_TELEMETRY, *PMT6899_BATT_CHG_TELEMETRY;

#endif // _MT6899_CHG_IFACE_H_
