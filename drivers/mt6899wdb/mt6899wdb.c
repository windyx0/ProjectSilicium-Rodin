#include <ntddk.h>
#include <wdf.h>
#include "mt6899_hw.h"
#include "wdb_ioctl.h"

#define WDB_POOL_TAG 'bdWM'

//
// MT6899 Physical Register Bases
//
#define MT6899_MTU3_MAC_PHYS        0x11201000ULL
#define MT6899_MTU3_MAP_SIZE        0x3000UL    // MAC (0x0000..0x2DFF) + IPPC (0x2E00..0x2EFF)
#define MT6899_IPPC_OFF             0x2E00UL    // phys 0x11203E00
#define MT6899_XSPHY_PHYS           0x11C90000ULL
#define MT6899_XSPHY_MAP_SIZE       0x1000UL

//
// MTU3 Device MAC Registers (relative to 0x11201000)
//
#define U3D_LV1ISR                  0x0000UL
#define U3D_LV1IER                  0x0004UL
#define U3D_LV1IESR                 0x0008UL
#define U3D_LV1IECR                 0x000CUL
#define   LV1_EP_CTRL_INTR          (1UL << 5)
#define   LV1_MAC2_INTR             (1UL << 4)
#define   LV1_DMA_INTR              (1UL << 3)
#define   LV1_MAC3_INTR             (1UL << 2)
#define   LV1_QMU_INTR              (1UL << 1)
#define   LV1_BMU_INTR              (1UL << 0)

#define U3D_EPISR                   0x0080UL
#define U3D_EPIER                   0x0084UL
#define U3D_EPIESR                  0x0088UL
#define U3D_EPIECR                  0x008CUL
#define   EP_SETUPENDISR            (1UL << 16)
#define   EP_EP0ISR                 (1UL << 0)

#define U3D_EP0CSR                  0x0100UL
#define   EP0_SENDSTALL             (1UL << 25)
#define   EP0_FIFOFULL              (1UL << 23)
#define   EP0_SENTSTALL             (1UL << 22)
#define   EP0_DPHTX                 (1UL << 20)
#define   EP0_DATAEND               (1UL << 19)
#define   EP0_TXPKTRDY              (1UL << 18)
#define   EP0_SETUPPKTRDY           (1UL << 17)
#define   EP0_RXPKTRDY              (1UL << 16)
#define   EP0_MAXPKTSZ_MSK          0x000003FFUL
#define   EP0_W1C_BITS              (~(EP0_RXPKTRDY | EP0_SETUPPKTRDY | EP0_SENTSTALL))

#define U3D_RXCOUNT0                0x0108UL

#define U3D_TX1CSR0                 0x0110UL
#define U3D_TX1CSR1                 0x0114UL
#define U3D_TX1CSR2                 0x0118UL
#define   TX_DMAREQEN               (1UL << 29)
#define   TX_SENTSTALL              (1UL << 22)
#define   TX_SENDSTALL              (1UL << 21)
#define   TX_FLUSHFIFO              (1UL << 20)
#define   TX_W1C_BITS               (~TX_SENTSTALL)

#define U3D_RX1CSR0                 0x0210UL
#define U3D_RX1CSR1                 0x0214UL
#define U3D_RX1CSR2                 0x0218UL
#define   RX_DMAREQEN               (1UL << 29)
#define   RX_SENTSTALL              (1UL << 22)
#define   RX_SENDSTALL              (1UL << 21)
#define   RX_RXPKTRDY               (1UL << 16)
#define   RX_W1C_BITS               (~(RX_SENTSTALL | RX_RXPKTRDY))

#define U3D_FIFO0                   0x0300UL

#define U3D_QCR0                    0x0400UL
#define U3D_QCR1                    0x0404UL
#define U3D_QCR2                    0x0408UL
#define U3D_QCR3                    0x040CUL
#define U3D_QFCR                    0x0428UL
#define U3D_TXQHIAR1                0x0484UL
#define U3D_RXQHIAR1                0x04C4UL
#define   QMU_TX_ZLP(ep)            (1UL << (ep))
#define   QMU_RX_COZ(ep)            (1UL << (16 + (ep)))
#define   QMU_RX_ZLP(ep)            (1UL << (ep))

#define U3D_TXQCSR1                 0x0510UL
#define U3D_TXQSAR1                 0x0514UL
#define U3D_TXQCPR1                 0x0518UL
#define U3D_RXQCSR1                 0x0610UL
#define U3D_RXQSAR1                 0x0614UL
#define U3D_RXQCPR1                 0x0618UL
#define U3D_RXQLDPR1                0x061CUL
#define   QMU_Q_ACTIVE              (1UL << 15)
#define   QMU_Q_STOP                (1UL << 2)
#define   QMU_Q_RESUME              (1UL << 1)
#define   QMU_Q_START               (1UL << 0)

#define U3D_QISAR0                  0x0700UL
#define U3D_QIER0                   0x0704UL
#define U3D_QIESR0                  0x0708UL
#define U3D_QIECR0                  0x070CUL
#define   QMU_RX_DONE_INT(ep)       (1UL << (16 + (ep)))
#define   QMU_TX_DONE_INT(ep)       (1UL << (ep))

#define U3D_QISAR1                  0x0710UL
#define U3D_QIER1                   0x0714UL
#define U3D_QIESR1                  0x0718UL
#define U3D_QIECR1                  0x071CUL
#define   QMU_QISAR1_ERR_MASK       0x001F0007UL

#define U3D_TQERRIR0                0x0780UL
#define U3D_TQERRIER0               0x0784UL
#define U3D_TQERRIESR0              0x0788UL
#define U3D_TQERRIECR0              0x078CUL
#define   QMU_TX_LEN_ERR(ep)        (1UL << (16 + (ep)))
#define   QMU_TX_CS_ERR(ep)         (1UL << (ep))

#define U3D_RQERRIR0                0x07C0UL
#define U3D_RQERRIER0               0x07C4UL
#define U3D_RQERRIESR0              0x07C8UL
#define U3D_RQERRIECR0              0x07CCUL
#define   QMU_RX_LEN_ERR(ep)        (1UL << (16 + (ep)))
#define   QMU_RX_CS_ERR(ep)         (1UL << (ep))

#define U3D_RQERRIR1                0x07D0UL
#define U3D_RQERRIER1               0x07D4UL
#define U3D_RQERRIESR1              0x07D8UL
#define U3D_RQERRIECR1              0x07DCUL
#define   QMU_RX_ZLP_ERR(ep)        (1UL << (16 + (ep)))

#define U3D_DEVICE_CONF             0x0800UL
#define   DEV_ADDR_MSK              (0x7FUL << 24)
#define   DEV_ADDR_SET(x)           (((ULONG)(x) & 0x7FUL) << 24)
#define   DEV_SPEED(v)              ((v) & 0x7UL)
#define   MTU3_SPEED_NONE           0UL
#define   MTU3_SPEED_FULL           1UL
#define   MTU3_SPEED_HIGH           3UL

#define U3D_EP_RST                  0x0804UL
#define   EP1_IN_RST                (1UL << 17)
#define   EP1_OUT_RST               (1UL << 1)
#define   EP0_RST                   (1UL << 0)

#define U3D_DEV_LINK_INTR_ENABLE    0x0850UL
#define U3D_DEV_LINK_INTR           0x0854UL
#define   DEV_SPEED_CHG_INTR        (1UL << 0)

#define U3D_CAP_EP0FFSZ             0x0C04UL
#define U3D_CAP_EPNTXFFSZ           0x0C08UL
#define U3D_CAP_EPNRXFFSZ           0x0C0CUL
#define U3D_CAP_EPINFO              0x0C10UL
#define U3D_MISC_CTRL               0x0C84UL
#define   MISC_VBUS_ON              (1UL << 1)
#define   MISC_VBUS_FRC_EN          (1UL << 0)

#define U3D_USB3_CONFIG             0x141CUL
#define   USB3_EN                   (1UL << 0)

#define U3D_POWER_MANAGEMENT        0x2404UL
#define   PM_LPM_HRWE               (1UL << 10)
#define   PM_SOFT_CONN              (1UL << 6)
#define   PM_HS_ENABLE              (1UL << 5)
#define   PM_SUSPENDM_ENABLE        (1UL << 0)

#define U3D_COMMON_USB_INTR_ENABLE  0x2418UL
#define U3D_COMMON_USB_INTR         0x241CUL
#define   U2_RESET_INTR             (1UL << 2)
#define   U2_RESUME_INTR            (1UL << 1)
#define   U2_SUSPEND_INTR           (1UL << 0)

#define U3D_LINK_RESET_INFO         0x2424UL
#define   WTCHRP_MSK                (0xFUL << 16)

//
// IPPC Registers (relative to MT6899_IPPC_OFF / 0x11203E00)
//
#define IPPC_IP_PW_CTRL2            (MT6899_IPPC_OFF + 0x0008UL)
#define   IP_DEV_PDN                (1UL << 0)
#define IPPC_IP_PW_STS1             (MT6899_IPPC_OFF + 0x0010UL)
#define IPPC_IP_PW_STS2             (MT6899_IPPC_OFF + 0x0014UL)
#define IPPC_IP_DEV_CAP             (MT6899_IPPC_OFF + 0x0028UL)
#define IPPC_U2_CTRL_0P             (MT6899_IPPC_OFF + 0x0050UL)
#define   U2_PORT_RG_IDDIG          (1UL << 12)
#define   U2_PORT_FORCE_IDDIG       (1UL << 11)
#define   U2_PORT_VBUSVALID         (1UL << 9)
#define   U2_PORT_OTG_SEL           (1UL << 7)
#define   U2_PORT_HOST              (1UL << 2)
#define   U2_PORT_PDN               (1UL << 1)
#define   U2_PORT_DIS               (1UL << 0)
#define IPPC_DEV_RST_CTRL           (MT6899_IPPC_OFF + 0x0098UL)
#define   DEV_SW_RST                (1UL << 0)
#define IPPC_PORT_CTRL              (MT6899_IPPC_OFF + 0x009CUL)
#define IPPC_HW_ID                  (MT6899_IPPC_OFF + 0x00A0UL)
#define IPPC_HW_SUB_ID              (MT6899_IPPC_OFF + 0x00A4UL)

//
// USB2 XS-PHY Registers (relative to 0x11C90000)
//
#define XSP_USBPHYACR0              0x0300UL
#define XSP_USBPHYACR6              0x0318UL
#define XSP_U2PHYACR4               0x0320UL
#define XSP_U2PHYDTM0               0x0368UL
#define XSP_U2PHYDTM1               0x036CUL

//
// MT6375 I2C5 Slaves
//
#define MT6375_CHG_ADDR             0x34
#define MT6375_TCPC_ADDR            0x4E

//
// QMU GPD Structure & Flags
//
#pragma pack(push, 1)
typedef struct _QMU_GPD {
    volatile ULONG Dw0Info;
    volatile ULONG NextGpd;
    volatile ULONG Buffer;
    volatile ULONG Dw3Info;
} QMU_GPD;
#pragma pack(pop)

C_ASSERT(sizeof(QMU_GPD) == 16);

#define GPD_FLAGS_HWO               (1UL << 0)
#define GPD_FLAGS_ZLP               (1UL << 6)
#define GPD_FLAGS_IOC               (1UL << 7)
#define GPD_EXT_FLAG_ZLP            (1UL << 29)

#define GPD_RX_BUF_LEN_ENCODE(g2, len) \
    ((g2) ? (((ULONG)(len) & 0xFFFFFUL) << 12) : (((ULONG)(len) & 0xFFFFUL) << 16))
#define GPD_DATA_LEN_DECODE(g2, dw3) \
    ((g2) ? ((ULONG)(dw3) & 0xFFFFFUL) : ((ULONG)(dw3) & 0xFFFFUL))
#define GPD_DATA_LEN_ENCODE(g2, len) \
    ((g2) ? ((ULONG)(len) & 0xFFFFFUL) : ((ULONG)(len) & 0xFFFFUL))

//
// DMA Pool Geometry
//
#define QMU_RING_LEN                16UL
#define QMU_NUM_SLOTS               8UL
#define QMU_BUF_SIZE                16384UL
#define RX_RING_CAP                 (256UL * 1024UL)

#define WDB_TX_RING_OFF             0x0000UL
#define WDB_RX_RING_OFF             0x0100UL
#define WDB_TX_BUFS_OFF             0x1000UL
#define WDB_RX_BUFS_OFF             (WDB_TX_BUFS_OFF + (QMU_NUM_SLOTS * QMU_BUF_SIZE))
#define WDB_DMA_TOTAL_SIZE          (WDB_RX_BUFS_OFF + (QMU_NUM_SLOTS * QMU_BUF_SIZE))

//
// EP0 State Machine
//
typedef enum _WDB_EP0_STATE {
    EP0_STATE_SETUP = 0,
    EP0_STATE_TX,
    EP0_STATE_RX,
    EP0_STATE_TX_END
} WDB_EP0_STATE;

#pragma pack(push, 1)
typedef struct _USB_SETUP_PACKET {
    UCHAR  bmRequestType;
    UCHAR  bRequest;
    USHORT wValue;
    USHORT wIndex;
    USHORT wLength;
} USB_SETUP_PACKET;
#pragma pack(pop)

//
// USB 2.0 High-Speed Descriptors + Microsoft OS 1.0 WCID
//
static const UCHAR g_DeviceDesc[18] = {
    18,                                     // bLength
    0x01,                                   // bDescriptorType (DEVICE)
    0x00, 0x02,                             // bcdUSB 2.00
    0x00,                                   // bDeviceClass (per-interface)
    0x00,                                   // bDeviceSubClass
    0x00,                                   // bDeviceProtocol
    64,                                     // bMaxPacketSize0
    (UCHAR)(WDB_USB_VID & 0xFF),
    (UCHAR)(WDB_USB_VID >> 8),              // idVendor  0x2717 (Xiaomi)
    (UCHAR)(WDB_USB_PID & 0xFF),
    (UCHAR)(WDB_USB_PID >> 8),              // idProduct 0x5744 ("WD")
    (UCHAR)(WDB_USB_BCD_DEVICE & 0xFF),
    (UCHAR)(WDB_USB_BCD_DEVICE >> 8),       // bcdDevice 0x0100
    1,                                      // iManufacturer
    2,                                      // iProduct
    3,                                      // iSerialNumber
    1                                       // bNumConfigurations
};

static const UCHAR g_DeviceQualDesc[10] = {
    10,                                     // bLength
    0x06,                                   // bDescriptorType (DEVICE_QUALIFIER)
    0x00, 0x02,                             // bcdUSB 2.00
    0x00, 0x00, 0x00,                       // Class/Sub/Proto
    64,                                     // bMaxPacketSize0
    1,                                      // bNumConfigurations
    0                                       // bReserved
};

static const UCHAR g_ConfigDescHS[32] = {
    // Configuration Descriptor (9B)
    9, 0x02, 32, 0, 1, 1, 0, 0xC0, 250,
    // Interface 0 Descriptor (9B)
    9, 0x04, 0, 0, 2, 0xFF, 0x57, 0x01, 0,
    // Endpoint 0x01 Bulk OUT 512B (7B)
    7, 0x05, 0x01, 0x02, 0x00, 0x02, 0x00,
    // Endpoint 0x81 Bulk IN 512B (7B)
    7, 0x05, 0x81, 0x02, 0x00, 0x02, 0x00
};

static const UCHAR g_ConfigDescFS[32] = {
    // Configuration Descriptor (9B)
    9, 0x02, 32, 0, 1, 1, 0, 0xC0, 250,
    // Interface 0 Descriptor (9B)
    9, 0x04, 0, 0, 2, 0xFF, 0x57, 0x01, 0,
    // Endpoint 0x01 Bulk OUT 64B (7B)
    7, 0x05, 0x01, 0x02, 0x40, 0x00, 0x00,
    // Endpoint 0x81 Bulk IN 64B (7B)
    7, 0x05, 0x81, 0x02, 0x40, 0x00, 0x00
};

static const UCHAR g_StringLangId[4] = { 4, 0x03, 0x09, 0x04 };

static const UCHAR g_StringMsftOs[18] = {
    18, 0x03,
    'M', 0, 'S', 0, 'F', 0, 'T', 0, '1', 0, '0', 0, '0', 0,
    WDB_USB_VENDOR_CODE, 0x00
};

static const UCHAR g_MsOsCompatId[40] = {
    40, 0, 0, 0,                            // dwLength = 40
    0x00, 0x01,                             // bcdVersion = 1.00
    0x04, 0x00,                             // wIndex = 4 (Extended Compat ID)
    0x01,                                   // bCount = 1
    0, 0, 0, 0, 0, 0, 0,                    // reserved[7]
    0x00,                                   // bFirstInterfaceNumber = 0
    0x01,                                   // bReserved1 = 1
    'W', 'I', 'N', 'U', 'S', 'B', 0, 0,     // compatibleID
    0, 0, 0, 0, 0, 0, 0, 0,                 // subCompatibleID
    0, 0, 0, 0, 0, 0                        // reserved[6]
};

// MS OS 1.0 Extended Properties (DeviceInterfaceGUID = {77646231-5369-6C69-6369-756D57444231})
static const UCHAR g_MsOsExtProps[142] = {
    // Header (10B)
    142, 0, 0, 0,                           // dwLength = 142
    0x00, 0x01,                             // bcdVersion = 1.00
    0x05, 0x00,                             // wIndex = 5 (Extended Properties)
    0x01, 0x00,                             // wCount = 1
    // Property Section (132B)
    132, 0, 0, 0,                           // dwSize = 132
    0x01, 0, 0, 0,                          // dwPropertyDataType = REG_SZ (1)
    40, 0,                                  // wPropertyNameLength = 40
    'D',0,'e',0,'v',0,'i',0,'c',0,'e',0,'I',0,'n',0,'t',0,'e',0,
    'r',0,'f',0,'a',0,'c',0,'e',0,'G',0,'U',0,'I',0,'D',0,0,0,
    78, 0, 0, 0,                            // dwPropertyDataLength = 78
    '{',0,'7',0,'7',0,'6',0,'4',0,'6',0,'2',0,'3',0,'1',0,'-',0,
    '5',0,'3',0,'6',0,'9',0,'-',0,'6',0,'C',0,'6',0,'9',0,'-',0,
    '6',0,'3',0,'6',0,'9',0,'-',0,'7',0,'5',0,'6',0,'D',0,'5',0,
    '7',0,'4',0,'4',0,'4',0,'2',0,'3',0,'1',0,'}',0,0,0
};

static const WCHAR g_StrManuf[]  = L"Xiaomi / Project Silicium";
static const WCHAR g_StrProd[]   = L"POCO X7 Pro (WDB)";
static const WCHAR g_StrSerial[] = L"<YOUR_DEVICE_SERIAL>";

static ULONG BuildUtf16StringDesc(const WCHAR *Str, PUCHAR OutBuf, ULONG OutCap) {
    ULONG chars = 0;
    while (Str[chars] != 0) chars++;
    ULONG total = 2 + chars * 2;
    if (total > OutCap) total = OutCap;
    OutBuf[0] = (UCHAR)total;
    OutBuf[1] = 0x03;
    for (ULONG i = 0; i < (total - 2) / 2; i++) {
        OutBuf[2 + i * 2] = (UCHAR)(Str[i] & 0xFF);
        OutBuf[3 + i * 2] = (UCHAR)((Str[i] >> 8) & 0xFF);
    }
    return total;
}

//
// Driver Context
//
typedef struct _WDB_DEVICE_CONTEXT {
    WDFDEVICE       WdfDevice;
    WDFQUEUE        DefaultQueue;
    WDFQUEUE        PendingReadQueue;
    WDFQUEUE        PendingWriteQueue;
    WDFWAITLOCK     ModeLock;

    volatile UCHAR *MacBase;
    volatile UCHAR *PhyBase;
    volatile UCHAR *I2c5Base;

    // Contiguous non-cached DMA pool (< 4 GiB)
    PUCHAR          DmaVirt;
    ULONG           DmaPhysLow;
    QMU_GPD        *TxRing;
    ULONG           TxRingPhys;
    QMU_GPD        *RxRing;
    ULONG           RxRingPhys;
    PUCHAR          TxBufs;
    ULONG           TxBufsPhys;
    PUCHAR          RxBufs;
    ULONG           RxBufsPhys;

    // QMU Ring state (accessed by poll thread only)
    ULONG           TxEnq;
    ULONG           TxDeq;
    ULONG           TxInFlight;
    ULONG           RxEnq;
    ULONG           RxDeq;
    ULONG           RxInFlight;
    BOOLEAN         Ep1Configured;
    ULONG           MaxPktSize;

    // Current pending write request chunk tracking (poll thread only)
    WDFREQUEST      ActiveWriteReq;
    PUCHAR          ActiveWritePtr;
    size_t          ActiveWriteTotal;
    size_t          ActiveWriteSent;
    size_t          ActiveWriteCompleted;
    ULONG           ActiveWriteQueuedChunks;
    ULONG           ActiveWriteDoneChunks;

    // TX chunk completion metadata indexed by ring entry
    BOOLEAN         TxGpdIsLastOfReq[QMU_RING_LEN];
    ULONG           TxGpdPayloadLen[QMU_RING_LEN];

    // RX Kernel Ring Buffer (protected by RxLock)
    KSPIN_LOCK      RxLock;
    PUCHAR          RxRingBuf;
    ULONG           RxHead;
    ULONG           RxTail;
    ULONG           RxCount;

    // EP0 state (poll thread only)
    WDB_EP0_STATE   Ep0State;
    UCHAR           Ep0TxBuf[256];
    ULONG           Ep0TxLen;
    ULONG           Ep0TxPos;
    BOOLEAN         Ep0NeedZlp;

    // Hardware & Mode state
    volatile LONG   TargetMode;       // WDB_USB_MODE_DEVICE or WDB_USB_MODE_HOST
    volatile LONG   CurrentMode;      // 1 = Device, 0 = Host
    volatile LONG   ReconnectReq;
    volatile LONG   StopThread;
    PETHREAD        PollThreadObj;

    // Telemetry
    ULONG           Speed;
    ULONG           DeviceAddr;
    ULONG           Configured;
    ULONG           HwVersion;
    BOOLEAN         Gen2cp;
    BOOLEAN         SeparateFifo;
    ULONG           ResetCount;
    ULONG           Ep0SetupCount;
    ULONG           RxDoneCount;
    ULONG           TxDoneCount;
    ULONG           QmuErrCount;
    ULONG           LastEp0Req;
    ULONGLONG       RxBytes;
    ULONGLONG       TxBytes;
    UCHAR           Mt6375Reg20;
    UCHAR           TcpcReg1A;
    UCHAR           TcpcReg1D;
} WDB_DEVICE_CONTEXT, *PWDB_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(WDB_DEVICE_CONTEXT, GetWdbContext);

//
// Shared I2C5 retry helpers (coexists with mt6899chg.sys polling every 1s)
//
static BOOLEAN WdbI2cRead8(_In_ PWDB_DEVICE_CONTEXT Ctx, UCHAR Slave, UCHAR Reg, PUCHAR Val) {
    if (!Ctx->I2c5Base || MtkRegRead16(Ctx->I2c5Base, MTK_I2C_TIMING) == 0) return FALSE;
    for (int i = 0; i < 6; i++) {
        if (MtkI2cReadReg8(Ctx->I2c5Base, Slave, Reg, Val)) return TRUE;
        MtkDelayMs(2);
    }
    return FALSE;
}

static BOOLEAN WdbI2cWrite8(_In_ PWDB_DEVICE_CONTEXT Ctx, UCHAR Slave, UCHAR Reg, UCHAR Val) {
    if (!Ctx->I2c5Base || MtkRegRead16(Ctx->I2c5Base, MTK_I2C_TIMING) == 0) return FALSE;
    for (int i = 0; i < 6; i++) {
        if (MtkI2cWriteReg8(Ctx->I2c5Base, Slave, Reg, Val)) return TRUE;
        MtkDelayMs(2);
    }
    return FALSE;
}

static BOOLEAN WdbI2cUpdateBits8(_In_ PWDB_DEVICE_CONTEXT Ctx, UCHAR Slave, UCHAR Reg, UCHAR Mask, UCHAR Val) {
    if (!Ctx->I2c5Base || MtkRegRead16(Ctx->I2c5Base, MTK_I2C_TIMING) == 0) return FALSE;
    for (int i = 0; i < 6; i++) {
        if (MtkI2cUpdateBits8(Ctx->I2c5Base, Slave, Reg, Mask, Val)) return TRUE;
        MtkDelayMs(2);
    }
    return FALSE;
}

static VOID WdbRefreshI2cTelemetry(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    UCHAR v = 0;
    if (WdbI2cRead8(Ctx, MT6375_CHG_ADDR, 0x20, &v)) Ctx->Mt6375Reg20 = v;
    if (WdbI2cRead8(Ctx, MT6375_TCPC_ADDR, 0x1A, &v)) Ctx->TcpcReg1A = v;
    if (WdbI2cRead8(Ctx, MT6375_TCPC_ADDR, 0x1D, &v)) Ctx->TcpcReg1D = v;
}

//
// RX Ring Buffer Helpers
//
static ULONG RxRingFree(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    KIRQL irql;
    KeAcquireSpinLock(&Ctx->RxLock, &irql);
    ULONG freeBytes = RX_RING_CAP - Ctx->RxCount;
    KeReleaseSpinLock(&Ctx->RxLock, irql);
    return freeBytes;
}

static VOID RxRingPush(_In_ PWDB_DEVICE_CONTEXT Ctx, const UCHAR *Data, ULONG Len) {
    if (Len == 0) return;
    KIRQL irql;
    KeAcquireSpinLock(&Ctx->RxLock, &irql);
    ULONG space = RX_RING_CAP - Ctx->RxCount;
    if (Len > space) Len = space;
    ULONG first = RX_RING_CAP - Ctx->RxHead;
    if (first > Len) first = Len;
    RtlCopyMemory(Ctx->RxRingBuf + Ctx->RxHead, Data, first);
    if (Len > first) {
        RtlCopyMemory(Ctx->RxRingBuf, Data + first, Len - first);
    }
    Ctx->RxHead = (Ctx->RxHead + Len) % RX_RING_CAP;
    Ctx->RxCount += Len;
    KeReleaseSpinLock(&Ctx->RxLock, irql);
}

static ULONG RxRingPop(_In_ PWDB_DEVICE_CONTEXT Ctx, PUCHAR Out, ULONG MaxLen) {
    KIRQL irql;
    KeAcquireSpinLock(&Ctx->RxLock, &irql);
    ULONG take = (Ctx->RxCount < MaxLen) ? Ctx->RxCount : MaxLen;
    if (take > 0) {
        ULONG first = RX_RING_CAP - Ctx->RxTail;
        if (first > take) first = take;
        RtlCopyMemory(Out, Ctx->RxRingBuf + Ctx->RxTail, first);
        if (take > first) {
            RtlCopyMemory(Out + first, Ctx->RxRingBuf, take - first);
        }
        Ctx->RxTail = (Ctx->RxTail + take) % RX_RING_CAP;
        Ctx->RxCount -= take;
    }
    KeReleaseSpinLock(&Ctx->RxLock, irql);
    return take;
}

static VOID RxRingClear(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    KIRQL irql;
    KeAcquireSpinLock(&Ctx->RxLock, &irql);
    Ctx->RxHead = 0;
    Ctx->RxTail = 0;
    Ctx->RxCount = 0;
    KeReleaseSpinLock(&Ctx->RxLock, irql);
}

//
// Fail any queued user-mode reads/writes on disconnect or mode switch
//
static VOID WdbDrainPendingRequestsWithStatus(_In_ PWDB_DEVICE_CONTEXT Ctx, NTSTATUS Status) {
    if (Ctx->ActiveWriteReq != NULL) {
        WDFREQUEST req = Ctx->ActiveWriteReq;
        Ctx->ActiveWriteReq = NULL;
        WdfRequestCompleteWithInformation(req, Status, Ctx->ActiveWriteCompleted);
    }
    WDFREQUEST req;
    while (NT_SUCCESS(WdfIoQueueRetrieveNextRequest(Ctx->PendingWriteQueue, &req))) {
        WdfRequestComplete(req, Status);
    }
    while (NT_SUCCESS(WdfIoQueueRetrieveNextRequest(Ctx->PendingReadQueue, &req))) {
        WdfRequestComplete(req, Status);
    }
}

static VOID WdbCompletePendingReads(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    for (;;) {
        KIRQL irql;
        KeAcquireSpinLock(&Ctx->RxLock, &irql);
        ULONG avail = Ctx->RxCount;
        KeReleaseSpinLock(&Ctx->RxLock, irql);
        if (avail == 0) break;

        WDFREQUEST req;
        NTSTATUS st = WdfIoQueueRetrieveNextRequest(Ctx->PendingReadQueue, &req);
        if (!NT_SUCCESS(st)) break;

        PVOID outBuf = NULL;
        size_t outLen = 0;
        st = WdfRequestRetrieveOutputBuffer(req, 1, &outBuf, &outLen);
        if (!NT_SUCCESS(st) || outBuf == NULL || outLen == 0) {
            WdfRequestCompleteWithInformation(req, st, 0);
            continue;
        }
        ULONG toCopy = (outLen > 0x100000UL) ? 0x100000UL : (ULONG)outLen;
        ULONG got = RxRingPop(Ctx, (PUCHAR)outBuf, toCopy);
        WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, got);
    }
}

//
// QMU & EP1 Management
//
static VOID WdbQmuResume(_In_ PWDB_DEVICE_CONTEXT Ctx, BOOLEAN IsIn) {
    ULONG off = IsIn ? U3D_TXQCSR1 : U3D_RXQCSR1;
    MtkRegWrite32(Ctx->MacBase, off, QMU_Q_RESUME);
    if ((MtkRegRead32(Ctx->MacBase, off) & QMU_Q_ACTIVE) == 0) {
        MtkRegWrite32(Ctx->MacBase, off, QMU_Q_RESUME);
    }
}

static VOID WdbQmuStop(_In_ PWDB_DEVICE_CONTEXT Ctx, BOOLEAN IsIn) {
    ULONG qcsr = IsIn ? U3D_TXQCSR1 : U3D_RXQCSR1;
    if ((MtkRegRead32(Ctx->MacBase, qcsr) & QMU_Q_ACTIVE) == 0) {
        return;
    }
    MtkRegWrite32(Ctx->MacBase, qcsr, QMU_Q_STOP);
    if (IsIn) {
        MtkRegModify32(Ctx->MacBase, U3D_TX1CSR0, 0, TX_FLUSHFIFO);
    }
    for (ULONG i = 0; i < 1000; i++) {
        if ((MtkRegRead32(Ctx->MacBase, qcsr) & QMU_Q_ACTIVE) == 0) break;
        KeStallExecutionProcessor(2);
    }
    if (IsIn) {
        MtkRegModify32(Ctx->MacBase, U3D_TX1CSR0, 0, TX_FLUSHFIFO);
    }
}

static VOID WdbDeconfigEp1(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    if (!Ctx->MacBase) return;
    WdbQmuStop(Ctx, TRUE);
    WdbQmuStop(Ctx, FALSE);

    MtkRegWrite32(Ctx->MacBase, U3D_QIECR0, QMU_TX_DONE_INT(1) | QMU_RX_DONE_INT(1));
    MtkRegWrite32(Ctx->MacBase, U3D_TX1CSR0, 0);
    MtkRegWrite32(Ctx->MacBase, U3D_TX1CSR1, 0);
    MtkRegWrite32(Ctx->MacBase, U3D_TX1CSR2, 0);
    MtkRegWrite32(Ctx->MacBase, U3D_RX1CSR0, 0);
    MtkRegWrite32(Ctx->MacBase, U3D_RX1CSR1, 0);
    MtkRegWrite32(Ctx->MacBase, U3D_RX1CSR2, 0);

    MtkRegModify32(Ctx->MacBase, U3D_EP_RST, 0, EP1_IN_RST | EP1_OUT_RST);
    KeStallExecutionProcessor(10);
    MtkRegModify32(Ctx->MacBase, U3D_EP_RST, EP1_IN_RST | EP1_OUT_RST, 0);

    Ctx->Ep1Configured = FALSE;
    Ctx->TxEnq = Ctx->TxDeq = Ctx->TxInFlight = 0;
    Ctx->RxEnq = Ctx->RxDeq = Ctx->RxInFlight = 0;
    if (Ctx->ActiveWriteReq != NULL) {
        WDFREQUEST req = Ctx->ActiveWriteReq;
        Ctx->ActiveWriteReq = NULL;
        WdfRequestCompleteWithInformation(req, STATUS_DEVICE_NOT_CONNECTED, Ctx->ActiveWriteCompleted);
    }
}

static VOID WdbArmRxGpds(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    if (!Ctx->Ep1Configured) return;
    BOOLEAN armed = FALSE;
    while (Ctx->RxInFlight < QMU_NUM_SLOTS) {
        ULONG freeBytes = RxRingFree(Ctx);
        if (freeBytes < (Ctx->RxInFlight + 1UL) * QMU_BUF_SIZE) {
            break; // Natural USB NAK flow control
        }
        ULONG idx = Ctx->RxEnq;
        ULONG nextIdx = (idx + 1UL) % QMU_RING_LEN;
        ULONG bufSlot = idx % QMU_NUM_SLOTS;

        QMU_GPD *gpd = &Ctx->RxRing[idx];
        QMU_GPD *nextGpd = &Ctx->RxRing[nextIdx];

        gpd->Dw0Info = 0;
        gpd->Buffer = Ctx->RxBufsPhys + (bufSlot * QMU_BUF_SIZE);
        gpd->Dw0Info = GPD_RX_BUF_LEN_ENCODE(Ctx->Gen2cp, QMU_BUF_SIZE);

        nextGpd->Dw0Info &= ~GPD_FLAGS_HWO;
        gpd->NextGpd = Ctx->RxRingPhys + (nextIdx * sizeof(QMU_GPD));
        gpd->Dw3Info = 0;

        KeMemoryBarrier();
        gpd->Dw0Info |= (GPD_FLAGS_IOC | GPD_FLAGS_HWO);
        KeMemoryBarrier();

        Ctx->RxEnq = nextIdx;
        Ctx->RxInFlight++;
        armed = TRUE;
    }
    if (armed) {
        WdbQmuResume(Ctx, FALSE);
    }
}

static VOID WdbConfigureEp1(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    WdbDeconfigEp1(Ctx);
    RxRingClear(Ctx);

    ULONG txFifoAddr, rxFifoAddr, slot;
    if (Ctx->SeparateFifo) {
        txFifoAddr = 0;
        rxFifoAddr = 0;
        slot = 2;
    } else {
        ULONG txCap = MtkRegRead32(Ctx->MacBase, U3D_CAP_EPNTXFFSZ);
        ULONG txLimit = (txCap / 512UL) >> 1;
        if (txLimit == 0) txLimit = 2;
        txFifoAddr = 64UL;
        rxFifoAddr = 64UL + (txLimit * 512UL);
        slot = 1;
    }

    ULONG maxp = (Ctx->Speed == MTU3_SPEED_HIGH) ? 512UL : 64UL;
    Ctx->MaxPktSize = maxp;
    ULONG fifoSgsz = 9UL; // ilog2(512)

    // Clear QMU rings (all HWO=0)
    RtlZeroMemory(Ctx->TxRing, QMU_RING_LEN * sizeof(QMU_GPD));
    RtlZeroMemory(Ctx->RxRing, QMU_RING_LEN * sizeof(QMU_GPD));
    RtlZeroMemory(Ctx->TxGpdIsLastOfReq, sizeof(Ctx->TxGpdIsLastOfReq));
    RtlZeroMemory(Ctx->TxGpdPayloadLen, sizeof(Ctx->TxGpdPayloadLen));
    Ctx->TxEnq = Ctx->TxDeq = Ctx->TxInFlight = 0;
    Ctx->RxEnq = Ctx->RxDeq = Ctx->RxInFlight = 0;

    // Reset EP1 IN/OUT data toggle
    MtkRegModify32(Ctx->MacBase, U3D_EP_RST, 0, EP1_IN_RST | EP1_OUT_RST);
    KeStallExecutionProcessor(10);
    MtkRegModify32(Ctx->MacBase, U3D_EP_RST, EP1_IN_RST | EP1_OUT_RST, 0);

    // TX EP1 (0x81 Bulk IN)
    ULONG txCsr0 = (maxp & 0x7FFUL) | TX_DMAREQEN;
    ULONG txCsr1 = (slot & 0x3FUL) << 8; // TYPE_BULK=0, burst=0, mult=0
    ULONG txCsr2 = (fifoSgsz << 16) | ((txFifoAddr >> 4) & 0x1FFFUL);
    MtkRegWrite32(Ctx->MacBase, U3D_TX1CSR0, txCsr0);
    MtkRegWrite32(Ctx->MacBase, U3D_TX1CSR1, txCsr1);
    MtkRegWrite32(Ctx->MacBase, U3D_TX1CSR2, txCsr2);

    // RX EP1 (0x01 Bulk OUT)
    ULONG rxCsr0 = (maxp & 0x7FFUL) | RX_DMAREQEN;
    ULONG rxCsr1 = (slot & 0x3FUL) << 8;
    ULONG rxCsr2 = (fifoSgsz << 16) | ((rxFifoAddr >> 4) & 0x1FFFUL);
    MtkRegWrite32(Ctx->MacBase, U3D_RX1CSR0, rxCsr0);
    MtkRegWrite32(Ctx->MacBase, U3D_RX1CSR1, rxCsr1);
    MtkRegWrite32(Ctx->MacBase, U3D_RX1CSR2, rxCsr2);

    // Enable QMU Done interrupts for EP1 IN/OUT
    MtkRegWrite32(Ctx->MacBase, U3D_QIESR0, QMU_TX_DONE_INT(1) | QMU_RX_DONE_INT(1));

    // Start TX QMU
    MtkRegWrite32(Ctx->MacBase, U3D_TXQSAR1, Ctx->TxRingPhys);
    MtkRegWrite32(Ctx->MacBase, U3D_TXQHIAR1, 0);
    MtkRegModify32(Ctx->MacBase, U3D_QCR1, 0, QMU_TX_ZLP(1));
    MtkRegWrite32(Ctx->MacBase, U3D_TQERRIESR0, QMU_TX_LEN_ERR(1) | QMU_TX_CS_ERR(1));
    if ((MtkRegRead32(Ctx->MacBase, U3D_TXQCSR1) & QMU_Q_ACTIVE) == 0) {
        MtkRegWrite32(Ctx->MacBase, U3D_TXQCSR1, QMU_Q_START);
    }

    // Start RX QMU
    MtkRegWrite32(Ctx->MacBase, U3D_RXQSAR1, Ctx->RxRingPhys);
    MtkRegWrite32(Ctx->MacBase, U3D_RXQHIAR1, 0);
    MtkRegModify32(Ctx->MacBase, U3D_QCR3, QMU_RX_ZLP(1), QMU_RX_COZ(1));
    MtkRegWrite32(Ctx->MacBase, U3D_RQERRIESR0, QMU_RX_LEN_ERR(1) | QMU_RX_CS_ERR(1));
    MtkRegWrite32(Ctx->MacBase, U3D_RQERRIESR1, QMU_RX_ZLP_ERR(1));
    if ((MtkRegRead32(Ctx->MacBase, U3D_RXQCSR1) & QMU_Q_ACTIVE) == 0) {
        MtkRegWrite32(Ctx->MacBase, U3D_RXQCSR1, QMU_Q_START);
    }

    Ctx->Ep1Configured = TRUE;
    WdbArmRxGpds(Ctx);
}

static VOID WdbPumpTx(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    if (!Ctx->Ep1Configured || !Ctx->Configured) return;

    BOOLEAN queuedAny = FALSE;
    while (Ctx->TxInFlight < QMU_NUM_SLOTS) {
        if (Ctx->ActiveWriteReq == NULL) {
            WDFREQUEST req;
            if (!NT_SUCCESS(WdfIoQueueRetrieveNextRequest(Ctx->PendingWriteQueue, &req))) {
                break;
            }
            PVOID inBuf = NULL;
            size_t inLen = 0;
            if (inLen == 0) {
                WDF_REQUEST_PARAMETERS params;
                WDF_REQUEST_PARAMETERS_INIT(&params);
                WdfRequestGetParameters(req, &params);
                if (params.Parameters.Write.Length == 0) {
                    WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, 0);
                    continue;
                }
            }
            NTSTATUS st = WdfRequestRetrieveInputBuffer(req, 1, &inBuf, &inLen);
            if (!NT_SUCCESS(st) || inBuf == NULL) {
                WdfRequestCompleteWithInformation(req, st, 0);
                continue;
            }
            Ctx->ActiveWriteReq = req;
            Ctx->ActiveWritePtr = (PUCHAR)inBuf;
            Ctx->ActiveWriteTotal = inLen;
            Ctx->ActiveWriteSent = 0;
            Ctx->ActiveWriteCompleted = 0;
            Ctx->ActiveWriteQueuedChunks = 0;
            Ctx->ActiveWriteDoneChunks = 0;
        }

        size_t rem = Ctx->ActiveWriteTotal - Ctx->ActiveWriteSent;
        if (rem == 0) break;

        ULONG chunk = (rem > QMU_BUF_SIZE) ? QMU_BUF_SIZE : (ULONG)rem;
        BOOLEAN isLast = (Ctx->ActiveWriteSent + chunk >= Ctx->ActiveWriteTotal);
        ULONG maxp = Ctx->MaxPktSize ? Ctx->MaxPktSize : 512UL;
        BOOLEAN sendZlp = (isLast && (chunk > 0) && ((chunk % maxp) == 0));

        ULONG idx = Ctx->TxEnq;
        ULONG nextIdx = (idx + 1UL) % QMU_RING_LEN;
        ULONG bufSlot = idx % QMU_NUM_SLOTS;

        PUCHAR dst = Ctx->TxBufs + (bufSlot * QMU_BUF_SIZE);
        RtlCopyMemory(dst, Ctx->ActiveWritePtr + Ctx->ActiveWriteSent, chunk);

        QMU_GPD *gpd = &Ctx->TxRing[idx];
        QMU_GPD *nextGpd = &Ctx->TxRing[nextIdx];

        gpd->Dw0Info = 0;
        gpd->Buffer = Ctx->TxBufsPhys + (bufSlot * QMU_BUF_SIZE);
        ULONG dw3 = GPD_DATA_LEN_ENCODE(Ctx->Gen2cp, chunk);
        ULONG dw0 = 0;

        nextGpd->Dw0Info &= ~GPD_FLAGS_HWO;
        gpd->NextGpd = Ctx->TxRingPhys + (nextIdx * sizeof(QMU_GPD));

        if (sendZlp) {
            if (Ctx->Gen2cp) {
                dw0 |= GPD_FLAGS_ZLP;
            } else {
                dw3 |= GPD_EXT_FLAG_ZLP;
            }
        }
        gpd->Dw3Info = dw3;
        gpd->Dw0Info = dw0;

        KeMemoryBarrier();
        gpd->Dw0Info |= (GPD_FLAGS_IOC | GPD_FLAGS_HWO);
        KeMemoryBarrier();

        Ctx->TxGpdIsLastOfReq[idx] = isLast;
        Ctx->TxGpdPayloadLen[idx] = chunk;
        Ctx->TxEnq = nextIdx;
        Ctx->TxInFlight++;
        Ctx->ActiveWriteSent += chunk;
        Ctx->ActiveWriteQueuedChunks++;
        queuedAny = TRUE;

        if (isLast) {
            // Wait for completion before fetching next WriteFile request
            break;
        }
    }

    if (queuedAny) {
        WdbQmuResume(Ctx, TRUE);
    }
}

static BOOLEAN WdbProcessTxDone(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    BOOLEAN didWork = FALSE;
    while (Ctx->TxInFlight > 0) {
        ULONG idx = Ctx->TxDeq;
        QMU_GPD *gpd = &Ctx->TxRing[idx];
        if ((gpd->Dw0Info & GPD_FLAGS_HWO) != 0) {
            break;
        }
        ULONG len = Ctx->TxGpdPayloadLen[idx];
        BOOLEAN isLast = Ctx->TxGpdIsLastOfReq[idx];
        Ctx->TxGpdPayloadLen[idx] = 0;
        Ctx->TxGpdIsLastOfReq[idx] = FALSE;

        Ctx->TxDeq = (idx + 1UL) % QMU_RING_LEN;
        Ctx->TxInFlight--;
        Ctx->TxDoneCount++;
        Ctx->TxBytes += len;
        didWork = TRUE;

        if (Ctx->ActiveWriteReq != NULL) {
            Ctx->ActiveWriteCompleted += len;
            Ctx->ActiveWriteDoneChunks++;
            if (isLast && Ctx->ActiveWriteDoneChunks >= Ctx->ActiveWriteQueuedChunks) {
                WDFREQUEST req = Ctx->ActiveWriteReq;
                size_t totalDone = Ctx->ActiveWriteCompleted;
                Ctx->ActiveWriteReq = NULL;
                WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, totalDone);
            }
        }
    }
    return didWork;
}

static BOOLEAN WdbProcessRxDone(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    BOOLEAN didWork = FALSE;
    while (Ctx->RxInFlight > 0) {
        ULONG idx = Ctx->RxDeq;
        QMU_GPD *gpd = &Ctx->RxRing[idx];
        if ((gpd->Dw0Info & GPD_FLAGS_HWO) != 0) {
            break;
        }
        KeMemoryBarrier();
        ULONG actual = GPD_DATA_LEN_DECODE(Ctx->Gen2cp, gpd->Dw3Info);
        ULONG bufSlot = idx % QMU_NUM_SLOTS;
        if (actual > QMU_BUF_SIZE) actual = QMU_BUF_SIZE;
        if (actual > 0) {
            RxRingPush(Ctx, Ctx->RxBufs + (bufSlot * QMU_BUF_SIZE), actual);
            Ctx->RxBytes += actual;
        }
        Ctx->RxDeq = (idx + 1UL) % QMU_RING_LEN;
        Ctx->RxInFlight--;
        Ctx->RxDoneCount++;
        didWork = TRUE;
    }
    if (didWork) {
        WdbCompletePendingReads(Ctx);
        WdbArmRxGpds(Ctx);
    }
    return didWork;
}

//
// EP0 PIO Helpers & USB Request Handler
//
static VOID Ep0WriteFifo(_In_ PWDB_DEVICE_CONTEXT Ctx, const UCHAR *Src, ULONG Len) {
    volatile UCHAR *fifo = Ctx->MacBase + U3D_FIFO0;
    ULONG idx = 0;
    while (idx + 4 <= Len) {
        ULONG val;
        RtlCopyMemory(&val, Src + idx, 4);
        WRITE_REGISTER_ULONG((volatile ULONG *)fifo, val);
        idx += 4;
    }
    if (Len & 2) {
        USHORT val;
        RtlCopyMemory(&val, Src + idx, 2);
        WRITE_REGISTER_USHORT((volatile USHORT *)fifo, val);
        idx += 2;
    }
    if (Len & 1) {
        WRITE_REGISTER_UCHAR(fifo, Src[idx]);
    }
}

static VOID Ep0ReadFifo(_In_ PWDB_DEVICE_CONTEXT Ctx, PUCHAR Dst, ULONG Len) {
    volatile UCHAR *fifo = Ctx->MacBase + U3D_FIFO0;
    ULONG idx = 0;
    while (idx + 4 <= Len) {
        ULONG val = READ_REGISTER_ULONG((volatile ULONG *)fifo);
        RtlCopyMemory(Dst + idx, &val, 4);
        idx += 4;
    }
    if (Len & 3) {
        ULONG val = READ_REGISTER_ULONG((volatile ULONG *)fifo);
        RtlCopyMemory(Dst + idx, &val, Len & 3);
    }
}

static VOID Ep0SendNextPacket(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    ULONG rem = Ctx->Ep0TxLen - Ctx->Ep0TxPos;
    ULONG chunk = (rem > 64UL) ? 64UL : rem;
    if (chunk > 0) {
        Ep0WriteFifo(Ctx, Ctx->Ep0TxBuf + Ctx->Ep0TxPos, chunk);
        Ctx->Ep0TxPos += chunk;
    }
    if (chunk < 64UL || (Ctx->Ep0TxPos >= Ctx->Ep0TxLen && !Ctx->Ep0NeedZlp)) {
        Ctx->Ep0State = EP0_STATE_TX_END;
        Ctx->Ep0NeedZlp = FALSE;
    } else if (Ctx->Ep0TxPos >= Ctx->Ep0TxLen && Ctx->Ep0NeedZlp) {
        // Next IRQ will send the ZLP
        Ctx->Ep0NeedZlp = FALSE;
    }
    ULONG csr = MtkRegRead32(Ctx->MacBase, U3D_EP0CSR) & EP0_W1C_BITS;
    MtkRegWrite32(Ctx->MacBase, U3D_EP0CSR, csr | EP0_TXPKTRDY);
}

static VOID Ep0Stall(_In_ PWDB_DEVICE_CONTEXT Ctx, BOOLEAN IncludeSetupPktRdy) {
    ULONG csr = MtkRegRead32(Ctx->MacBase, U3D_EP0CSR) & EP0_W1C_BITS;
    csr |= EP0_SENDSTALL;
    if (IncludeSetupPktRdy) csr |= EP0_SETUPPKTRDY;
    MtkRegWrite32(Ctx->MacBase, U3D_EP0CSR, csr);
    Ctx->Ep0State = EP0_STATE_SETUP;
}

static VOID Ep0StatusStage(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    ULONG csr = MtkRegRead32(Ctx->MacBase, U3D_EP0CSR) & EP0_W1C_BITS;
    MtkRegWrite32(Ctx->MacBase, U3D_EP0CSR, csr | EP0_SETUPPKTRDY | EP0_DATAEND);
    Ctx->Ep0State = EP0_STATE_SETUP;
}

static VOID Ep0StartInData(_In_ PWDB_DEVICE_CONTEXT Ctx, const UCHAR *Data, ULONG TotalLen, USHORT wLength) {
    ULONG sendLen = (TotalLen < wLength) ? TotalLen : (ULONG)wLength;
    if (sendLen > sizeof(Ctx->Ep0TxBuf)) sendLen = sizeof(Ctx->Ep0TxBuf);
    if (sendLen > 0) {
        RtlCopyMemory(Ctx->Ep0TxBuf, Data, sendLen);
    }
    Ctx->Ep0TxLen = sendLen;
    Ctx->Ep0TxPos = 0;
    Ctx->Ep0NeedZlp = (sendLen > 0 && sendLen < wLength && (sendLen % 64UL) == 0);

    ULONG csr = MtkRegRead32(Ctx->MacBase, U3D_EP0CSR) & EP0_W1C_BITS;
    MtkRegWrite32(Ctx->MacBase, U3D_EP0CSR, csr | EP0_SETUPPKTRDY | EP0_DPHTX);
    Ctx->Ep0State = EP0_STATE_TX;
    Ep0SendNextPacket(Ctx);
}

static VOID Ep0HandleSetup(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    USB_SETUP_PACKET s;
    RtlZeroMemory(&s, sizeof(s));
    Ep0ReadFifo(Ctx, (PUCHAR)&s, 8);
    Ctx->Ep0SetupCount++;
    Ctx->LastEp0Req = (ULONG)s.bmRequestType | ((ULONG)s.bRequest << 8) | ((ULONG)s.wValue << 16);

    UCHAR reqType = s.bmRequestType & 0x60U; // 0x00=Std, 0x20=Class, 0x40=Vendor
    UCHAR isIn = (s.bmRequestType & 0x80U) != 0;

    if (s.wLength == 0) {
        if (reqType == 0x00) {
            switch (s.bRequest) {
            case 0x05: // SET_ADDRESS
                Ctx->DeviceAddr = s.wValue & 0x7FU;
                MtkRegModify32(Ctx->MacBase, U3D_DEVICE_CONF, DEV_ADDR_MSK, DEV_ADDR_SET(Ctx->DeviceAddr));
                Ep0StatusStage(Ctx);
                return;
            case 0x09: // SET_CONFIGURATION
                if ((s.wValue & 0xFFU) == 1) {
                    Ctx->Configured = 1;
                    WdbConfigureEp1(Ctx);
                    Ep0StatusStage(Ctx);
                    return;
                } else if ((s.wValue & 0xFFU) == 0) {
                    Ctx->Configured = 0;
                    WdbDeconfigEp1(Ctx);
                    Ep0StatusStage(Ctx);
                    return;
                }
                break;
            case 0x0B: // SET_INTERFACE
                Ep0StatusStage(Ctx);
                return;
            case 0x01: // CLEAR_FEATURE
                if ((s.bmRequestType & 0x1FU) == 0x02 && s.wValue == 0x0000) { // ENDPOINT_HALT
                    if (s.wIndex == 0x0081) {
                        MtkRegModify32(Ctx->MacBase, U3D_TX1CSR0, TX_SENDSTALL | ~TX_W1C_BITS, TX_SENTSTALL);
                        MtkRegModify32(Ctx->MacBase, U3D_EP_RST, 0, EP1_IN_RST);
                        KeStallExecutionProcessor(5);
                        MtkRegModify32(Ctx->MacBase, U3D_EP_RST, EP1_IN_RST, 0);
                    } else if (s.wIndex == 0x0001) {
                        MtkRegModify32(Ctx->MacBase, U3D_RX1CSR0, RX_SENDSTALL | ~RX_W1C_BITS, RX_SENTSTALL);
                        MtkRegModify32(Ctx->MacBase, U3D_EP_RST, 0, EP1_OUT_RST);
                        KeStallExecutionProcessor(5);
                        MtkRegModify32(Ctx->MacBase, U3D_EP_RST, EP1_OUT_RST, 0);
                    }
                }
                Ep0StatusStage(Ctx);
                return;
            case 0x03: // SET_FEATURE
                if ((s.bmRequestType & 0x1FU) == 0x02 && s.wValue == 0x0000) {
                    if (s.wIndex == 0x0081) {
                        MtkRegModify32(Ctx->MacBase, U3D_TX1CSR0, ~TX_W1C_BITS, TX_SENDSTALL);
                    } else if (s.wIndex == 0x0001) {
                        MtkRegModify32(Ctx->MacBase, U3D_RX1CSR0, ~RX_W1C_BITS, RX_SENDSTALL);
                    }
                }
                Ep0StatusStage(Ctx);
                return;
            }
        }
        Ep0Stall(Ctx, TRUE);
        return;
    }

    if (isIn) {
        if (reqType == 0x00) {
            switch (s.bRequest) {
            case 0x06: { // GET_DESCRIPTOR
                UCHAR dType = (UCHAR)(s.wValue >> 8);
                UCHAR dIdx  = (UCHAR)(s.wValue & 0xFFU);
                if (dType == 0x01) { // DEVICE
                    Ep0StartInData(Ctx, g_DeviceDesc, sizeof(g_DeviceDesc), s.wLength);
                    return;
                } else if (dType == 0x02) { // CONFIGURATION
                    const UCHAR *cfg = (Ctx->Speed == MTU3_SPEED_HIGH) ? g_ConfigDescHS : g_ConfigDescFS;
                    Ep0StartInData(Ctx, cfg, sizeof(g_ConfigDescHS), s.wLength);
                    return;
                } else if (dType == 0x06) { // DEVICE_QUALIFIER
                    Ep0StartInData(Ctx, g_DeviceQualDesc, sizeof(g_DeviceQualDesc), s.wLength);
                    return;
                } else if (dType == 0x07) { // OTHER_SPEED_CONFIGURATION
                    UCHAR other[32];
                    const UCHAR *src = (Ctx->Speed == MTU3_SPEED_HIGH) ? g_ConfigDescFS : g_ConfigDescHS;
                    RtlCopyMemory(other, src, 32);
                    other[1] = 0x07;
                    Ep0StartInData(Ctx, other, 32, s.wLength);
                    return;
                } else if (dType == 0x03) { // STRING
                    UCHAR strBuf[128];
                    if (dIdx == 0) {
                        Ep0StartInData(Ctx, g_StringLangId, sizeof(g_StringLangId), s.wLength);
                        return;
                    } else if (dIdx == 1) {
                        ULONG n = BuildUtf16StringDesc(g_StrManuf, strBuf, sizeof(strBuf));
                        Ep0StartInData(Ctx, strBuf, n, s.wLength);
                        return;
                    } else if (dIdx == 2) {
                        ULONG n = BuildUtf16StringDesc(g_StrProd, strBuf, sizeof(strBuf));
                        Ep0StartInData(Ctx, strBuf, n, s.wLength);
                        return;
                    } else if (dIdx == 3) {
                        ULONG n = BuildUtf16StringDesc(g_StrSerial, strBuf, sizeof(strBuf));
                        Ep0StartInData(Ctx, strBuf, n, s.wLength);
                        return;
                    } else if (dIdx == 0xEE) {
                        Ep0StartInData(Ctx, g_StringMsftOs, sizeof(g_StringMsftOs), s.wLength);
                        return;
                    }
                }
                break;
            }
            case 0x08: { // GET_CONFIGURATION
                UCHAR cfg = (UCHAR)(Ctx->Configured ? 1 : 0);
                Ep0StartInData(Ctx, &cfg, 1, s.wLength);
                return;
            }
            case 0x0A: { // GET_INTERFACE
                UCHAR alt = 0;
                Ep0StartInData(Ctx, &alt, 1, s.wLength);
                return;
            }
            case 0x00: { // GET_STATUS
                UCHAR status[2] = { 0, 0 };
                if ((s.bmRequestType & 0x1FU) == 0x00) {
                    status[0] = 0x01; // Self-powered
                } else if ((s.bmRequestType & 0x1FU) == 0x02) {
                    if (s.wIndex == 0x0081 && (MtkRegRead32(Ctx->MacBase, U3D_TX1CSR0) & TX_SENDSTALL)) status[0] = 1;
                    if (s.wIndex == 0x0001 && (MtkRegRead32(Ctx->MacBase, U3D_RX1CSR0) & RX_SENDSTALL)) status[0] = 1;
                }
                Ep0StartInData(Ctx, status, 2, s.wLength);
                return;
            }
            }
        } else if (reqType == 0x40 && s.bRequest == WDB_USB_VENDOR_CODE) {
            if (s.wIndex == 0x0004) {
                Ep0StartInData(Ctx, g_MsOsCompatId, sizeof(g_MsOsCompatId), s.wLength);
                return;
            } else if (s.wIndex == 0x0005) {
                Ep0StartInData(Ctx, g_MsOsExtProps, sizeof(g_MsOsExtProps), s.wLength);
                return;
            }
        }
    }

    Ep0Stall(Ctx, FALSE);
}

static BOOLEAN WdbHandleEp0Isr(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    ULONG epInt = MtkRegRead32(Ctx->MacBase, U3D_EPISR);
    epInt &= MtkRegRead32(Ctx->MacBase, U3D_EPIER);
    if (epInt != 0) {
        MtkRegWrite32(Ctx->MacBase, U3D_EPISR, epInt);
    }

    if ((epInt & (EP_EP0ISR | EP_SETUPENDISR)) == 0) {
        // Only peek EP0CSR directly when idle in SETUP state; TX/TX_END MUST wait for EP_EP0ISR!
        if (Ctx->Ep0State != EP0_STATE_SETUP) {
            return FALSE;
        }
        ULONG csrPeek = MtkRegRead32(Ctx->MacBase, U3D_EP0CSR);
        if ((csrPeek & EP0_SETUPPKTRDY) == 0) {
            return FALSE;
        }
    }

    if (epInt & EP_SETUPENDISR) {
        Ctx->Ep0State = EP0_STATE_SETUP;
    }

    ULONG csr = MtkRegRead32(Ctx->MacBase, U3D_EP0CSR);
    if (csr & EP0_SENTSTALL) {
        csr = (csr & EP0_W1C_BITS & ~EP0_SENDSTALL) | EP0_SENTSTALL;
        MtkRegWrite32(Ctx->MacBase, U3D_EP0CSR, csr);
        Ctx->Ep0State = EP0_STATE_SETUP;
        csr = MtkRegRead32(Ctx->MacBase, U3D_EP0CSR);
    }

    switch (Ctx->Ep0State) {
    case EP0_STATE_TX:
        if ((csr & EP0_FIFOFULL) == 0 && (csr & EP0_TXPKTRDY) == 0) {
            Ep0SendNextPacket(Ctx);
            return TRUE;
        }
        break;
    case EP0_STATE_TX_END:
        if ((csr & EP0_TXPKTRDY) == 0) {
            MtkRegWrite32(Ctx->MacBase, U3D_EP0CSR, (csr & EP0_W1C_BITS) | EP0_DATAEND);
            Ctx->Ep0State = EP0_STATE_SETUP;
            return TRUE;
        }
        break;
    case EP0_STATE_SETUP:
        if (csr & EP0_SETUPPKTRDY) {
            ULONG cnt = MtkRegRead32(Ctx->MacBase, U3D_RXCOUNT0);
            if (cnt == 8) {
                Ep0HandleSetup(Ctx);
                return TRUE;
            } else {
                Ep0Stall(Ctx, TRUE);
                return TRUE;
            }
        }
        break;
    default:
        Ctx->Ep0State = EP0_STATE_SETUP;
        break;
    }
    return FALSE;
}

static VOID WdbHandleBusReset(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    Ctx->ResetCount++;
    Ctx->DeviceAddr = 0;
    Ctx->Configured = 0;
    Ctx->Ep0State = EP0_STATE_SETUP;
    Ctx->Ep0TxLen = Ctx->Ep0TxPos = 0;
    Ctx->Ep0NeedZlp = FALSE;

    WdbDeconfigEp1(Ctx);
    WdbDrainPendingRequestsWithStatus(Ctx, STATUS_DEVICE_NOT_CONNECTED);

    MtkRegModify32(Ctx->MacBase, U3D_DEVICE_CONF, DEV_ADDR_MSK, 0);
    ULONG ep0 = MtkRegRead32(Ctx->MacBase, U3D_EP0CSR);
    ep0 = (ep0 & ~EP0_MAXPKTSZ_MSK) | 64UL;
    ep0 &= EP0_W1C_BITS;
    MtkRegWrite32(Ctx->MacBase, U3D_EP0CSR, ep0);
}

static VOID WdbDisableAllIntr(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    MtkRegWrite32(Ctx->MacBase, U3D_LV1IECR, 0xFFFFFFFFUL);
    MtkRegWrite32(Ctx->MacBase, U3D_COMMON_USB_INTR_ENABLE, 0);
    MtkRegWrite32(Ctx->MacBase, U3D_DEV_LINK_INTR_ENABLE, 0);
    MtkRegWrite32(Ctx->MacBase, U3D_EPIECR, 0xFFFFFFFFUL);
    MtkRegWrite32(Ctx->MacBase, U3D_QIECR0, 0xFFFFFFFFUL);
    MtkRegWrite32(Ctx->MacBase, U3D_QIECR1, 0xFFFFFFFFUL);
}

static VOID WdbEnableCoreIntr(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    MtkRegWrite32(Ctx->MacBase, U3D_LV1IESR, LV1_EP_CTRL_INTR | LV1_MAC2_INTR | LV1_QMU_INTR | LV1_BMU_INTR);
    MtkRegWrite32(Ctx->MacBase, U3D_COMMON_USB_INTR_ENABLE, U2_RESET_INTR | U2_RESUME_INTR | U2_SUSPEND_INTR);
    MtkRegWrite32(Ctx->MacBase, U3D_DEV_LINK_INTR_ENABLE, DEV_SPEED_CHG_INTR);
    MtkRegWrite32(Ctx->MacBase, U3D_EPIESR, EP_EP0ISR | EP_SETUPENDISR);
    MtkRegWrite32(Ctx->MacBase, U3D_QIESR1, QMU_QISAR1_ERR_MASK);
}

//
// Mode Switching: Device (WDB) <-> Host (OTG)
// NOTE: NEVER assert IP_PW_CTRL0 bit 0 (IP_SW_RST) or IP_PW_CTRL1 bit 0 (HOST_PDN)!
//
static VOID WdbSwitchToDeviceMode(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    // 1. Disable MT6375 OTG 5V Boost FIRST so phone never back-feeds 5V into PC!
    (VOID)WdbI2cUpdateBits8(Ctx, MT6375_CHG_ADDR, 0x20, 0x04, 0x00);
    (VOID)WdbI2cWrite8(Ctx, MT6375_CHG_ADDR, 0x53, 0x00);
    (VOID)WdbI2cWrite8(Ctx, MT6375_CHG_ADDR, 0x54, 0x00);
    (VOID)WdbI2cWrite8(Ctx, MT6375_CHG_ADDR, 0x56, 0x00);
    MtkDelayMs(15);

    // Switch TCPC (0x4E) Role Control to UFP Sink (Rd/Rd = 0x0A)
    (VOID)WdbI2cWrite8(Ctx, MT6375_TCPC_ADDR, 0x1A, 0x0A);
    MtkDelayMs(10);

    // 2. Full MT6899 XS-PHY wake & override clear sequence (from phy-mtk-xsphy.ko)
    MtkRegModify32(Ctx->PhyBase, XSP_U2PHYDTM0, 0, (1UL << 18));       // FORCE_SUSPENDM=1
    MtkRegModify32(Ctx->PhyBase, XSP_U2PHYDTM0, (1UL << 3), 0);        // RG_SUSPENDM=0
    MtkRegModify32(Ctx->PhyBase, XSP_U2PHYDTM0, 0, (1UL << 3));        // RG_SUSPENDM=1
    KeStallExecutionProcessor(50);
    MtkRegModify32(Ctx->PhyBase, XSP_U2PHYDTM0, (1UL << 18), 0);       // FORCE_SUSPENDM=0
    MtkRegModify32(Ctx->PhyBase, XSP_U2PHYDTM0, (1UL << 3), 0);        // RG_SUSPENDM=0
    MtkRegModify32(Ctx->PhyBase, XSP_U2PHYDTM0, (1UL << 26), 0);       // FORCE_UART_EN=0

    // DTM1: clear UART (16) and SESSEND (4); set FORCE_IDDIG(9), VBUSVALID(5), AVALID(2), RG_IDDIG(1)
    MtkRegModify32(Ctx->PhyBase, XSP_U2PHYDTM1,
        (1UL << 16) | (1UL << 4),
        (1UL << 9) | (1UL << 5) | (1UL << 2) | (1UL << 1));

    // Clear DP/DM 100K pull overrides
    MtkRegModify32(Ctx->PhyBase, XSP_U2PHYACR4, 0x00000300UL, 0);

    // Clear all FORCE_DPPULLDOWN/DMPULLDOWN/OPMODE/TERMSEL/XCVRSEL overrides
    MtkRegModify32(Ctx->PhyBase, XSP_U2PHYDTM0, (1UL << 18), 0);
    ULONG dtm0 = MtkRegRead32(Ctx->PhyBase, XSP_U2PHYDTM0);
    MtkRegWrite32(Ctx->PhyBase, XSP_U2PHYDTM0, dtm0 & 0xFF41C30BUL);

    // ACR6: disable BC1.1 switch (23), enable OTG VBUS comparator (20)
    MtkRegModify32(Ctx->PhyBase, XSP_USBPHYACR6, (1UL << 23), (1UL << 20));

    // ACR0: enable BGR/PLL ref (5), clear bits [26:24]
    MtkRegModify32(Ctx->PhyBase, XSP_USBPHYACR0, 0x07000000UL, (1UL << 5));

    // ACR6: final analog switch bits from stock phy-mtk-xsphy.ko (0x4460..0x4488)
    ULONG acr6 = MtkRegRead32(Ctx->PhyBase, XSP_USBPHYACR6);
    acr6 = (acr6 & 0x3DFFFFFFUL) | 0x40000000UL;
    MtkRegWrite32(Ctx->PhyBase, XSP_USBPHYACR6, acr6);
    KeStallExecutionProcessor(800);

    // 3. Query IPPC hardware capabilities (KEEP HOST_PDN = 0!)
    ULONG subId = MtkRegRead32(Ctx->MacBase, IPPC_HW_SUB_ID);
    Ctx->HwVersion = (subId >> 16) & 0xFFFFUL;
    Ctx->Gen2cp = (Ctx->HwVersion >= 0x1003UL);
    ULONG devCap = MtkRegRead32(Ctx->MacBase, IPPC_IP_DEV_CAP);
    Ctx->SeparateFifo = ((devCap & 0xFFUL) != 0);

    // Power up Device domain
    MtkRegModify32(Ctx->MacBase, IPPC_IP_PW_CTRL2, IP_DEV_PDN, 0);

    // Two-step U2_CTRL_0P switch (mtu3_dr.c:ssusb_port0_switch)
    // NOTE: U2_PORT_OTG_SEL (BIT7) MUST be 0 when force-vbus (MISC_CTRL=0x3) is used!
    MtkRegModify32(Ctx->MacBase, IPPC_U2_CTRL_0P, 0, U2_PORT_PDN | U2_PORT_DIS);
    KeStallExecutionProcessor(100);
    MtkRegModify32(Ctx->MacBase, IPPC_U2_CTRL_0P,
        U2_PORT_DIS | U2_PORT_PDN | U2_PORT_HOST | U2_PORT_VBUSVALID | U2_PORT_OTG_SEL,
        U2_PORT_FORCE_IDDIG | U2_PORT_RG_IDDIG);

    // Ensure port control bit 3 is enabled (mtu3.ko:mtu3_device_enable)
    MtkRegModify32(Ctx->MacBase, IPPC_PORT_CTRL, 0, (1UL << 3));

    // Wait for PLL & U2 MAC clocks
    for (ULONG i = 0; i < 500; i++) {
        ULONG s1 = MtkRegRead32(Ctx->MacBase, IPPC_IP_PW_STS1);
        ULONG s2 = MtkRegRead32(Ctx->MacBase, IPPC_IP_PW_STS2);
        if ((s1 & 0x0501UL) == 0x0501UL && (s2 & 0x1UL) == 0x1UL) break;
        KeStallExecutionProcessor(100);
    }

    // Pulse Device-only soft reset (NOT global IP_SW_RST!)
    MtkRegModify32(Ctx->MacBase, IPPC_DEV_RST_CTRL, 0, DEV_SW_RST);
    KeStallExecutionProcessor(50);
    MtkRegModify32(Ctx->MacBase, IPPC_DEV_RST_CTRL, DEV_SW_RST, 0);
    MtkDelayMs(2);

    for (ULONG i = 0; i < 200; i++) {
        if ((MtkRegRead32(Ctx->MacBase, IPPC_IP_PW_STS2) & 0x1UL) == 0x1UL) break;
        KeStallExecutionProcessor(100);
    }

    // 4. Initialize MTU3 MAC registers for USB 2.0 High-Speed Device
    WdbDisableAllIntr(Ctx);
    MtkRegWrite32(Ctx->MacBase, U3D_DEVICE_CONF, 0);
    MtkRegModify32(Ctx->MacBase, U3D_MISC_CTRL, 0, MISC_VBUS_FRC_EN | MISC_VBUS_ON);
    MtkRegWrite32(Ctx->MacBase, U3D_QCR0, 0);
    if (Ctx->Gen2cp) {
        MtkRegWrite32(Ctx->MacBase, U3D_QFCR, 0xFFFFFFFFUL);
    }
    MtkRegModify32(Ctx->MacBase, U3D_USB3_CONFIG, USB3_EN, 0);
    MtkRegModify32(Ctx->MacBase, U3D_LINK_RESET_INFO, WTCHRP_MSK, 0);

    // Ensure SOFT_CONN=0 & SUSPENDM_ENABLE=0 first (clean SE0 disconnect pulse)
    MtkRegModify32(Ctx->MacBase, U3D_POWER_MANAGEMENT,
        PM_SOFT_CONN | PM_SUSPENDM_ENABLE, PM_HS_ENABLE | PM_LPM_HRWE);
    MtkDelayMs(60);

    // Clear stale interrupts
    MtkRegWrite32(Ctx->MacBase, U3D_COMMON_USB_INTR, MtkRegRead32(Ctx->MacBase, U3D_COMMON_USB_INTR));
    MtkRegWrite32(Ctx->MacBase, U3D_DEV_LINK_INTR, MtkRegRead32(Ctx->MacBase, U3D_DEV_LINK_INTR));
    MtkRegWrite32(Ctx->MacBase, U3D_EPISR, MtkRegRead32(Ctx->MacBase, U3D_EPISR));
    MtkRegWrite32(Ctx->MacBase, U3D_QISAR0, MtkRegRead32(Ctx->MacBase, U3D_QISAR0));

    // EP0 maxpacket = 64
    ULONG ep0 = MtkRegRead32(Ctx->MacBase, U3D_EP0CSR);
    ep0 = (ep0 & ~EP0_MAXPKTSZ_MSK) | 64UL;
    ep0 &= EP0_W1C_BITS;
    MtkRegWrite32(Ctx->MacBase, U3D_EP0CSR, ep0);

    Ctx->Speed = MTU3_SPEED_NONE;
    Ctx->DeviceAddr = 0;
    Ctx->Configured = 0;
    Ctx->Ep1Configured = FALSE;
    Ctx->Ep0State = EP0_STATE_SETUP;

    WdbEnableCoreIntr(Ctx);

    // 5. Pull up D+ (SOFT_CONN | SUSPENDM_ENABLE | HS_ENABLE | LPM_HRWE = 0x0461)
    MtkRegModify32(Ctx->MacBase, U3D_POWER_MANAGEMENT, 0,
        PM_SOFT_CONN | PM_SUSPENDM_ENABLE | PM_HS_ENABLE | PM_LPM_HRWE);
    InterlockedExchange(&Ctx->CurrentMode, 1);
    WdbRefreshI2cTelemetry(Ctx);
}

static VOID WdbSwitchToHostMode(_In_ PWDB_DEVICE_CONTEXT Ctx) {
    // 1. Disconnect D+ & stop QMU
    MtkRegModify32(Ctx->MacBase, U3D_POWER_MANAGEMENT, PM_SOFT_CONN, 0);
    MtkDelayMs(20);
    WdbDeconfigEp1(Ctx);
    WdbDisableAllIntr(Ctx);
    WdbDrainPendingRequestsWithStatus(Ctx, STATUS_DEVICE_NOT_CONNECTED);

    Ctx->Speed = MTU3_SPEED_NONE;
    Ctx->DeviceAddr = 0;
    Ctx->Configured = 0;

    // 2. Two-step switch IPPC U2 Port 0 back to Host and power down Device domain
    MtkRegModify32(Ctx->MacBase, IPPC_U2_CTRL_0P, 0, U2_PORT_PDN | U2_PORT_DIS);
    KeStallExecutionProcessor(100);
    MtkRegModify32(Ctx->MacBase, IPPC_U2_CTRL_0P,
        U2_PORT_RG_IDDIG | U2_PORT_FORCE_IDDIG | U2_PORT_OTG_SEL | U2_PORT_PDN | U2_PORT_DIS,
        U2_PORT_VBUSVALID | U2_PORT_HOST);
    MtkRegModify32(Ctx->MacBase, IPPC_IP_PW_CTRL2, 0, IP_DEV_PDN);

    // 3. Switch XS-PHY back to Host IDDIG=0
    MtkRegModify32(Ctx->PhyBase, XSP_U2PHYDTM1,
        (1UL << 16) | (1UL << 1),
        (1UL << 9) | (1UL << 5) | (1UL << 2));

    // 4. Restore MT6375 TCPC to DFP (Rp 3.0A = 0x25) & OTG 5V Boost ON
    (VOID)WdbI2cWrite8(Ctx, MT6375_TCPC_ADDR, 0x1A, 0x25);
    MtkDelayMs(10);
    (VOID)WdbI2cUpdateBits8(Ctx, MT6375_CHG_ADDR, 0x20, 0x04, 0x04);

    InterlockedExchange(&Ctx->CurrentMode, 0);
    WdbRefreshI2cTelemetry(Ctx);
}

//
// Adaptive Polling Kernel Thread
//
static VOID WdbPollThreadProc(_In_ PVOID Context) {
    PWDB_DEVICE_CONTEXT ctx = (PWDB_DEVICE_CONTEXT)Context;

    LARGE_INTEGER lastActive;
    KeQueryTickCount(&lastActive);
    ULONG tickInc = KeQueryTimeIncrement(); // 100ns units
    ULONG spinCount = 0;

    // Enter Device (WDB) mode automatically on driver start
    WdbSwitchToDeviceMode(ctx);

    while (!InterlockedCompareExchange(&ctx->StopThread, 0, 0)) {
        LONG target = InterlockedCompareExchange(&ctx->TargetMode, 0, 0);
        LONG current = InterlockedCompareExchange(&ctx->CurrentMode, 0, 0);

        if (target == (LONG)WDB_USB_MODE_DEVICE && current == 0) {
            WdbSwitchToDeviceMode(ctx);
            KeQueryTickCount(&lastActive);
        } else if (target == (LONG)WDB_USB_MODE_HOST && current == 1) {
            WdbSwitchToHostMode(ctx);
        }

        if (InterlockedExchange(&ctx->ReconnectReq, 0) != 0) {
            if (InterlockedCompareExchange(&ctx->CurrentMode, 0, 0) == 1) {
                MtkRegModify32(ctx->MacBase, U3D_POWER_MANAGEMENT, PM_SOFT_CONN, 0);
                WdbDeconfigEp1(ctx);
                ctx->Configured = 0;
                ctx->DeviceAddr = 0;
                MtkDelayMs(100);
                MtkRegModify32(ctx->MacBase, U3D_POWER_MANAGEMENT, 0, PM_SOFT_CONN);
                KeQueryTickCount(&lastActive);
            }
        }

        if (InterlockedCompareExchange(&ctx->CurrentMode, 0, 0) == 0) {
            MtkDelayMs(20);
            continue;
        }

        BOOLEAN hadActivity = FALSE;
        ULONG lv1 = MtkRegRead32(ctx->MacBase, U3D_LV1ISR);

        if (lv1 & LV1_EP_CTRL_INTR) {
            ULONG link = MtkRegRead32(ctx->MacBase, U3D_DEV_LINK_INTR);
            if (link) MtkRegWrite32(ctx->MacBase, U3D_DEV_LINK_INTR, link);
            if (link & DEV_SPEED_CHG_INTR) {
                ULONG spd = DEV_SPEED(MtkRegRead32(ctx->MacBase, U3D_DEVICE_CONF));
                ctx->Speed = spd;
                hadActivity = TRUE;
            }
        }

        if (lv1 & LV1_MAC2_INTR) {
            ULONG u2c = MtkRegRead32(ctx->MacBase, U3D_COMMON_USB_INTR);
            if (u2c) MtkRegWrite32(ctx->MacBase, U3D_COMMON_USB_INTR, u2c);
            if (u2c & U2_RESET_INTR) {
                WdbHandleBusReset(ctx);
                hadActivity = TRUE;
            }
        }

        if ((lv1 & LV1_BMU_INTR) || ctx->Ep0State != EP0_STATE_SETUP) {
            if (WdbHandleEp0Isr(ctx)) {
                hadActivity = TRUE;
            }
        } else {
            // Quick fallback check in case EP0 SETUP arrived
            ULONG csr = MtkRegRead32(ctx->MacBase, U3D_EP0CSR);
            if (csr & EP0_SETUPPKTRDY) {
                if (WdbHandleEp0Isr(ctx)) hadActivity = TRUE;
            }
        }

        if (ctx->Ep1Configured) {
            if (lv1 & LV1_QMU_INTR) {
                ULONG q0 = MtkRegRead32(ctx->MacBase, U3D_QISAR0);
                if (q0) MtkRegWrite32(ctx->MacBase, U3D_QISAR0, q0);
                ULONG q1 = MtkRegRead32(ctx->MacBase, U3D_QISAR1);
                if (q1) {
                    ctx->QmuErrCount++;
                    ULONG te0 = MtkRegRead32(ctx->MacBase, U3D_TQERRIR0);
                    if (te0) MtkRegWrite32(ctx->MacBase, U3D_TQERRIR0, te0);
                    ULONG re0 = MtkRegRead32(ctx->MacBase, U3D_RQERRIR0);
                    if (re0) MtkRegWrite32(ctx->MacBase, U3D_RQERRIR0, re0);
                    ULONG re1 = MtkRegRead32(ctx->MacBase, U3D_RQERRIR1);
                    if (re1) MtkRegWrite32(ctx->MacBase, U3D_RQERRIR1, re1);
                    hadActivity = TRUE;
                }
            }

            if (WdbProcessRxDone(ctx)) hadActivity = TRUE;
            if (WdbProcessTxDone(ctx)) hadActivity = TRUE;
            WdbCompletePendingReads(ctx);
            WdbArmRxGpds(ctx);
            WdbPumpTx(ctx);
            if (ctx->TxInFlight > 0) hadActivity = TRUE;
        }

        LARGE_INTEGER now;
        KeQueryTickCount(&now);
        if (hadActivity) {
            lastActive = now;
            spinCount = 0;
        } else {
            ULONGLONG elapsed100ns = (ULONGLONG)(now.QuadPart - lastActive.QuadPart) * (ULONGLONG)tickInc;
            if (elapsed100ns < 150000ULL) { // Active within last 15ms
                spinCount++;
                if ((spinCount % 100UL) == 0) {
                    LARGE_INTEGER shortDelay;
                    shortDelay.QuadPart = -1000LL; // 100us yield
                    KeDelayExecutionThread(KernelMode, FALSE, &shortDelay);
                } else {
                    KeStallExecutionProcessor(10);
                }
            } else {
                spinCount = 0;
                LARGE_INTEGER idleDelay;
                idleDelay.QuadPart = ctx->Configured ? -10000LL : -50000LL; // 1ms or 5ms
                KeDelayExecutionThread(KernelMode, FALSE, &idleDelay);
            }
        }
    }

    // Clean teardown: switch back to OTG Host mode when driver stops
    if (InterlockedCompareExchange(&ctx->CurrentMode, 0, 0) == 1) {
        WdbSwitchToHostMode(ctx);
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

//
// WDF I/O Callbacks
//
static VOID WdbEvtIoRead(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request, _In_ size_t Length) {
    PWDB_DEVICE_CONTEXT ctx = GetWdbContext(WdfIoQueueGetDevice(Queue));
    if (Length == 0) {
        WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, 0);
        return;
    }
    if (InterlockedCompareExchange(&ctx->CurrentMode, 0, 0) == 0) {
        WdfRequestCompleteWithInformation(Request, STATUS_DEVICE_NOT_CONNECTED, 0);
        return;
    }

    // Fast path: if RX ring already has bytes, satisfy immediately!
    PVOID outBuf = NULL;
    size_t outLen = 0;
    NTSTATUS st = WdfRequestRetrieveOutputBuffer(Request, 1, &outBuf, &outLen);
    if (!NT_SUCCESS(st) || outBuf == NULL) {
        WdfRequestCompleteWithInformation(Request, st, 0);
        return;
    }

    ULONG toCopy = (outLen > 0x100000UL) ? 0x100000UL : (ULONG)outLen;
    ULONG got = RxRingPop(ctx, (PUCHAR)outBuf, toCopy);
    if (got > 0) {
        WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, got);
        return;
    }

    st = WdfRequestForwardToIoQueue(Request, ctx->PendingReadQueue);
    if (!NT_SUCCESS(st)) {
        WdfRequestCompleteWithInformation(Request, st, 0);
    }
}

static VOID WdbEvtIoWrite(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request, _In_ size_t Length) {
    PWDB_DEVICE_CONTEXT ctx = GetWdbContext(WdfIoQueueGetDevice(Queue));
    if (Length == 0) {
        WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, 0);
        return;
    }
    if (InterlockedCompareExchange(&ctx->CurrentMode, 0, 0) == 0 || !ctx->Configured) {
        WdfRequestCompleteWithInformation(Request, STATUS_DEVICE_NOT_CONNECTED, 0);
        return;
    }

    NTSTATUS st = WdfRequestForwardToIoQueue(Request, ctx->PendingWriteQueue);
    if (!NT_SUCCESS(st)) {
        WdfRequestCompleteWithInformation(Request, st, 0);
    }
}

static VOID WdbEvtIoDeviceControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    PWDB_DEVICE_CONTEXT ctx = GetWdbContext(WdfIoQueueGetDevice(Queue));
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    size_t bytes = 0;

    switch (IoControlCode) {
    case IOCTL_WDB_GET_STATUS: {
        PWDB_DRIVER_STATUS out = NULL;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*out), (PVOID *)&out, NULL);
        if (NT_SUCCESS(st)) {
            RtlZeroMemory(out, sizeof(*out));
            out->Mode = (ULONG)InterlockedCompareExchange(&ctx->CurrentMode, 0, 0);
            out->Speed = ctx->Speed;
            out->DeviceAddr = ctx->DeviceAddr;
            out->Configured = ctx->Configured;
            out->HwVersion = ctx->HwVersion;
            out->Gen2cp = ctx->Gen2cp ? 1 : 0;
            out->SeparateFifo = ctx->SeparateFifo ? 1 : 0;
            out->ResetCount = ctx->ResetCount;
            out->Ep0SetupCount = ctx->Ep0SetupCount;
            out->RxDoneCount = ctx->RxDoneCount;
            out->TxDoneCount = ctx->TxDoneCount;
            out->QmuErrCount = ctx->QmuErrCount;
            out->LastEp0Req = ctx->LastEp0Req;
            out->RxBytes = ctx->RxBytes;
            out->TxBytes = ctx->TxBytes;
            if (ctx->MacBase) {
                out->RegU2Ctrl0P  = MtkRegRead32(ctx->MacBase, IPPC_U2_CTRL_0P);
                out->RegIpPwCtrl2 = MtkRegRead32(ctx->MacBase, IPPC_IP_PW_CTRL2);
                out->RegIpPwSts1  = MtkRegRead32(ctx->MacBase, IPPC_IP_PW_STS1);
                out->RegIpPwSts2  = MtkRegRead32(ctx->MacBase, IPPC_IP_PW_STS2);
                out->RegPowerMgmt = MtkRegRead32(ctx->MacBase, U3D_POWER_MANAGEMENT);
                out->RegDevConf   = MtkRegRead32(ctx->MacBase, U3D_DEVICE_CONF);
                out->RegEp0Csr    = MtkRegRead32(ctx->MacBase, U3D_EP0CSR);
                out->RegTxQCsr1   = MtkRegRead32(ctx->MacBase, U3D_TXQCSR1);
                out->RegRxQCsr1   = MtkRegRead32(ctx->MacBase, U3D_RXQCSR1);
                out->RegQisar1    = MtkRegRead32(ctx->MacBase, U3D_QISAR1);
                out->RegMiscCtrl  = MtkRegRead32(ctx->MacBase, U3D_MISC_CTRL);
            }
            if (ctx->PhyBase) {
                out->RegPhyDtm1 = MtkRegRead32(ctx->PhyBase, XSP_U2PHYDTM1);
            }
            out->Mt6375Reg20 = ctx->Mt6375Reg20;
            out->TcpcReg1A   = ctx->TcpcReg1A;
            out->TcpcReg1D   = ctx->TcpcReg1D;
            bytes = sizeof(*out);
        }
        break;
    }
    case IOCTL_WDB_SET_USB_MODE: {
        PULONG modePtr = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(ULONG), (PVOID *)&modePtr, NULL);
        if (NT_SUCCESS(st)) {
            ULONG m = *modePtr;
            if (m == WDB_USB_MODE_DEVICE || m == WDB_USB_MODE_HOST) {
                InterlockedExchange(&ctx->TargetMode, (LONG)m);
                st = STATUS_SUCCESS;
            } else {
                st = STATUS_INVALID_PARAMETER;
            }
        }
        break;
    }
    case IOCTL_WDB_RECONNECT:
        InterlockedExchange(&ctx->ReconnectReq, 1);
        st = STATUS_SUCCESS;
        break;
    }

    WdfRequestCompleteWithInformation(Request, st, bytes);
}

//
// PnP Hardware Lifecycle
//
static NTSTATUS WdbPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesRaw);
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PWDB_DEVICE_CONTEXT ctx = GetWdbContext(Device);

    PHYSICAL_ADDRESS pa;
    pa.QuadPart = (LONGLONG)MT6899_MTU3_MAC_PHYS;
    ctx->MacBase = (volatile UCHAR *)MmMapIoSpaceEx(pa, MT6899_MTU3_MAP_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    if (!ctx->MacBase) return STATUS_INSUFFICIENT_RESOURCES;

    pa.QuadPart = (LONGLONG)MT6899_XSPHY_PHYS;
    ctx->PhyBase = (volatile UCHAR *)MmMapIoSpaceEx(pa, MT6899_XSPHY_MAP_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    if (!ctx->PhyBase) return STATUS_INSUFFICIENT_RESOURCES;

    pa.QuadPart = (LONGLONG)MT6899_I2C5_PHYS;
    ctx->I2c5Base = (volatile UCHAR *)MmMapIoSpaceEx(pa, 0x1000UL, PAGE_READWRITE | PAGE_NOCACHE);
    if (!ctx->I2c5Base) return STATUS_INSUFFICIENT_RESOURCES;

    // Allocate contiguous non-cached DMA pool below 4 GiB
    PHYSICAL_ADDRESS lowAddr, highAddr, boundary;
    lowAddr.QuadPart = 0;
    highAddr.QuadPart = 0xFFFFFFFFLL;
    boundary.QuadPart = 0;
    ctx->DmaVirt = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(
        WDB_DMA_TOTAL_SIZE, lowAddr, highAddr, boundary, MmNonCached);
    if (!ctx->DmaVirt) return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(ctx->DmaVirt, WDB_DMA_TOTAL_SIZE);
    PHYSICAL_ADDRESS dmaPa = MmGetPhysicalAddress(ctx->DmaVirt);
    ctx->DmaPhysLow = dmaPa.LowPart;
    ctx->TxRing     = (QMU_GPD *)(ctx->DmaVirt + WDB_TX_RING_OFF);
    ctx->TxRingPhys = ctx->DmaPhysLow + WDB_TX_RING_OFF;
    ctx->RxRing     = (QMU_GPD *)(ctx->DmaVirt + WDB_RX_RING_OFF);
    ctx->RxRingPhys = ctx->DmaPhysLow + WDB_RX_RING_OFF;
    ctx->TxBufs     = ctx->DmaVirt + WDB_TX_BUFS_OFF;
    ctx->TxBufsPhys = ctx->DmaPhysLow + WDB_TX_BUFS_OFF;
    ctx->RxBufs     = ctx->DmaVirt + WDB_RX_BUFS_OFF;
    ctx->RxBufsPhys = ctx->DmaPhysLow + WDB_RX_BUFS_OFF;

    ctx->RxRingBuf = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, RX_RING_CAP, WDB_POOL_TAG);
    if (!ctx->RxRingBuf) return STATUS_INSUFFICIENT_RESOURCES;

    InterlockedExchange(&ctx->TargetMode, (LONG)WDB_USB_MODE_DEVICE);
    InterlockedExchange(&ctx->CurrentMode, 0);
    InterlockedExchange(&ctx->StopThread, 0);
    InterlockedExchange(&ctx->ReconnectReq, 0);

    HANDLE threadHandle = NULL;
    NTSTATUS st = PsCreateSystemThread(
        &threadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, WdbPollThreadProc, ctx);
    if (!NT_SUCCESS(st)) return st;

    st = ObReferenceObjectByHandle(
        threadHandle, THREAD_ALL_ACCESS, *PsThreadType, KernelMode,
        (PVOID *)&ctx->PollThreadObj, NULL);
    ZwClose(threadHandle);
    if (!NT_SUCCESS(st)) return st;

    return STATUS_SUCCESS;
}

static NTSTATUS WdbReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PWDB_DEVICE_CONTEXT ctx = GetWdbContext(Device);

    if (ctx->PollThreadObj) {
        InterlockedExchange(&ctx->StopThread, 1);
        KeWaitForSingleObject(ctx->PollThreadObj, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(ctx->PollThreadObj);
        ctx->PollThreadObj = NULL;
    }

    WdbDrainPendingRequestsWithStatus(ctx, STATUS_DEVICE_REMOVED);

    if (ctx->RxRingBuf) {
        ExFreePoolWithTag(ctx->RxRingBuf, WDB_POOL_TAG);
        ctx->RxRingBuf = NULL;
    }
    if (ctx->DmaVirt) {
        MmFreeContiguousMemorySpecifyCache(ctx->DmaVirt, WDB_DMA_TOTAL_SIZE, MmNonCached);
        ctx->DmaVirt = NULL;
    }
    if (ctx->I2c5Base) {
        MmUnmapIoSpace((PVOID)ctx->I2c5Base, 0x1000UL);
        ctx->I2c5Base = NULL;
    }
    if (ctx->PhyBase) {
        MmUnmapIoSpace((PVOID)ctx->PhyBase, MT6899_XSPHY_MAP_SIZE);
        ctx->PhyBase = NULL;
    }
    if (ctx->MacBase) {
        MmUnmapIoSpace((PVOID)ctx->MacBase, MT6899_MTU3_MAP_SIZE);
        ctx->MacBase = NULL;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS WdbEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit) {
    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = WdbPrepareHardware;
    pnp.EvtDeviceReleaseHardware = WdbReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    DECLARE_CONST_UNICODE_STRING(devName, WDB_DEVICE_NAME_NT);
    NTSTATUS st = WdfDeviceInitAssignName(DeviceInit, &devName);
    if (!NT_SUCCESS(st)) return st;

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, WDB_DEVICE_CONTEXT);

    WDFDEVICE device = NULL;
    st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st)) return st;

    PWDB_DEVICE_CONTEXT ctx = GetWdbContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;
    KeInitializeSpinLock(&ctx->RxLock);

    st = WdfWaitLockCreate(WDF_NO_OBJECT_ATTRIBUTES, &ctx->ModeLock);
    if (!NT_SUCCESS(st)) return st;

    DECLARE_CONST_UNICODE_STRING(symLink, WDB_DEVICE_NAME_DOS);
    st = WdfDeviceCreateSymbolicLink(device, &symLink);
    if (!NT_SUCCESS(st)) return st;

    WDF_IO_QUEUE_CONFIG qCfg;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qCfg, WdfIoQueueDispatchParallel);
    qCfg.EvtIoRead = WdbEvtIoRead;
    qCfg.EvtIoWrite = WdbEvtIoWrite;
    qCfg.EvtIoDeviceControl = WdbEvtIoDeviceControl;
    st = WdfIoQueueCreate(device, &qCfg, WDF_NO_OBJECT_ATTRIBUTES, &ctx->DefaultQueue);
    if (!NT_SUCCESS(st)) return st;

    WDF_IO_QUEUE_CONFIG manCfg;
    WDF_IO_QUEUE_CONFIG_INIT(&manCfg, WdfIoQueueDispatchManual);
    st = WdfIoQueueCreate(device, &manCfg, WDF_NO_OBJECT_ATTRIBUTES, &ctx->PendingReadQueue);
    if (!NT_SUCCESS(st)) return st;

    WDF_IO_QUEUE_CONFIG_INIT(&manCfg, WdfIoQueueDispatchManual);
    st = WdfIoQueueCreate(device, &manCfg, WDF_NO_OBJECT_ATTRIBUTES, &ctx->PendingWriteQueue);
    if (!NT_SUCCESS(st)) return st;

    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath) {
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, WdbEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
