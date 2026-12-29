#ifndef _WDB_IOCTL_H_
#define _WDB_IOCTL_H_

#ifdef _KERNEL_MODE
#include <ntddk.h>
#else
#include <windows.h>
#include <winioctl.h>
#endif

// Symbolic link exposed to user-mode daemon (wdbd.exe) and diagnostics
#define WDB_DEVICE_NAME_NT      L"\\Device\\MT6899WDB"
#define WDB_DEVICE_NAME_DOS     L"\\DosDevices\\MT6899WDB"
#define WDB_DEVICE_PATH_USER    L"\\\\.\\MT6899WDB"

// USB Identity & Microsoft OS 1.0 WCID DeviceInterfaceGUID
// {77646231-5369-6C69-6369-756D57444231} -> "wdb1-Sili-cium-WDB1"
#define WDB_USB_VID             0x2717
#define WDB_USB_PID             0x5744
#define WDB_USB_BCD_DEVICE      0x0100
#define WDB_USB_VENDOR_CODE     0x57
#define WDB_INTERFACE_GUID_STR  L"{77646231-5369-6C69-6369-756D57444231}"

// USB Mode values for IOCTL_WDB_SET_USB_MODE
#define WDB_USB_MODE_DEVICE     0UL
#define WDB_USB_MODE_HOST       1UL

// IOCTLs
#define IOCTL_WDB_GET_STATUS    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x840, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_WDB_SET_USB_MODE  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x841, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_WDB_RECONNECT     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x842, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _WDB_DRIVER_STATUS {
    ULONG     Mode;           // 0 = Host/OTG, 1 = Device/WDB
    ULONG     Speed;          // 0 = None, 1 = FS, 3 = HS
    ULONG     DeviceAddr;
    ULONG     Configured;
    ULONG     HwVersion;
    ULONG     Gen2cp;
    ULONG     SeparateFifo;
    ULONG     ResetCount;
    ULONG     Ep0SetupCount;
    ULONG     RxDoneCount;
    ULONG     TxDoneCount;
    ULONG     QmuErrCount;
    ULONG     LastEp0Req;     // (bRequestType | bRequest<<8 | wValue<<16)
    ULONGLONG RxBytes;
    ULONGLONG TxBytes;
    ULONG     RegU2Ctrl0P;
    ULONG     RegIpPwCtrl2;
    ULONG     RegIpPwSts1;
    ULONG     RegIpPwSts2;
    ULONG     RegPowerMgmt;
    ULONG     RegDevConf;
    ULONG     RegEp0Csr;
    ULONG     RegTxQCsr1;
    ULONG     RegRxQCsr1;
    ULONG     RegQisar1;
    ULONG     RegPhyDtm1;
    ULONG     RegMiscCtrl;
    UCHAR     Mt6375Reg20;
    UCHAR     TcpcReg1A;
    UCHAR     TcpcReg1D;
    UCHAR     Reserved;
} WDB_DRIVER_STATUS, *PWDB_DRIVER_STATUS;

#endif // _WDB_IOCTL_H_
