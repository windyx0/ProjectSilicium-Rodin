#include <ntddk.h>
#include <wdf.h>
#include <vhf.h>

#define MT6899_TOUCH_TAG 'cuTM'

// MT6899 PERICFG_AO, TOPCKGEN, HW_CCF, IOCFG_TM1, SPMI, GPIO & SPI1 register offsets
// Verified from ColorOS 17 dtbo.img, clk-mt6899-peri.ko, clk-mt6899.ko, pinctrl-mt6899.ko, spmi-mtk-pmif.ko, spi-mt65xx.ko
#define PERAO_CG0_STA_OFF    0x10
#define PERAO_CG0_CLR_OFF    0x28
#define PERAO_SPI1_B_BIT     (1UL << 13)

#define MT6899_TOPCKGEN_PA   0x10000000ULL
#define TOPCK_CLK_CFG_UPD0   0x04
#define TOPCK_CLK_CFG8_STA   0x80
#define TOPCK_CLK_CFG8_CLR   0x88
#define TOPCK_SPI1_B_PDN_BIT (1UL << 7)
#define TOPCK_SPI1_B_UPD_BIT (1UL << 28)

#define MT6899_HW_CCF_PA     0x10320000ULL
#define HWV_PERI0_SET_OFF    0x0008
#define HWV_PERI0_STA_OFF    0x1C04
#define HWV_TOPCK8_SET_OFF   0x0020
#define HWV_TOPCK8_STA_OFF   0x1C10

#define MT6899_IOCFG_TM1_PA  0x11F50000ULL
#define IOCFG_TM1_IES_OFF    0x60
#define IOCFG_SPI1_IES_BITS  0x000F0000UL

#define MT6899_SPMI_BASE_PA  0x1CC04000ULL
#define PMIF_ACC_OFF         0x0800
#define PMIF_WDATA_OFF       0x0804
#define PMIF_RDATA_OFF       0x0814
#define PMIF_VLD_CLR_OFF     0x0824
#define PMIF_STA_OFF         0x0828

#define SPI_CFG0_OFF         0x00
#define SPI_CFG1_OFF         0x04
#define SPI_TX_SRC_OFF       0x08
#define SPI_RX_DST_OFF       0x0C
#define SPI_TX_DATA_OFF      0x10
#define SPI_RX_DATA_OFF      0x14
#define SPI_CMD_OFF          0x18
#define SPI_STATUS0_OFF      0x1C
#define SPI_STATUS1_OFF      0x20
#define SPI_PAD_SEL_OFF      0x24
#define SPI_CFG2_OFF         0x28
#define SPI_TX_SRC_64_OFF    0x2C
#define SPI_RX_DST_64_OFF    0x30
#define SPI_CFG3_OFF         0x40
#define SPI_CFG3_IPM_OFF     0x5C
#define SPI_CFG1_EX_OFF      0x68

#define SPI_CMD_ACT          (1UL << 0)
#define SPI_CMD_RESUME       (1UL << 1)
#define SPI_CMD_RST          (1UL << 2)
#define SPI_CMD_PAUSE_EN     (1UL << 4)
#define SPI_CMD_CS_LOW       (1UL << 7)
#define SPI_CMD_RX_DMA       (1UL << 10)
#define SPI_CMD_TX_DMA       (1UL << 11)
#define SPI_CMD_BASE         0x050C3000UL // tickdly=0x14<<22 + BIT19|BIT18 (IPM) + BIT13|BIT12 (MSB-first)
#define SPI_DMA_BUF_SIZE     4096UL
#define SPI_DMA_HALF_SIZE    2048UL

// Goodix Berlin (GT9916) & FocalTech (FT3683G) SPI protocol constants
#define BRL_CMD_WRITE        0xF0
#define BRL_CMD_READ         0xF1
#define BRL_SPI_MODE_ADDR    0x0000C900UL
#define BRL_IC_INFO_ADDR_V1  0x00010068UL
#define BRL_IC_INFO_ADDR_V2  0x00010070UL
#define BRL_DEFAULT_TOUCH_ADDR 0x00010308UL
#define BRL_DEFAULT_FRAME_ADDR 0x00010400UL

#define THP_TX_NUM           18UL
#define THP_RX_NUM           40UL
#define THP_NODE_NUM         (THP_TX_NUM * THP_RX_NUM)
#define THP_DEFAULT_MAT_OFF  0xC6UL

#define FTS_CMD_READ         0xA0
#define FTS_REG_CHIP_ID      0xA3
#define FTS_REG_TOUCH_DATA   0x01

typedef enum _TOUCH_IC_TYPE {
    TOUCH_IC_NONE = 0,
    TOUCH_IC_GOODIX = 1,
    TOUCH_IC_FOCALTECH = 2
} TOUCH_IC_TYPE;

#define SCREEN_WIDTH         1220
#define SCREEN_HEIGHT        2712
#define COORD_SCALE          4UL
#define HID_WIDTH            (SCREEN_WIDTH * COORD_SCALE)
#define HID_HEIGHT           (SCREEN_HEIGHT * COORD_SCALE)
#define MAX_CONTACTS         10

// Report ID 1: Multi-touch input report (1 + 10*6 + 2 + 1 = 64 bytes)
// Report ID 2: Feature Report MaxContacts (2 bytes)
// Report ID 3: Feature Report Microsoft THQA Touch Certification Blob (257 bytes)
static const UCHAR g_TouchHidReportDesc[] = {
    0x05, 0x0D,             // Usage Page (Digitizers)
    0x09, 0x04,             // Usage (Touch Screen)
    0xA1, 0x01,             // Collection (Application)
    0x85, 0x01,             //   Report ID (1)

    // Contact 0
    0x09, 0x22,             //   Usage (Finger)
    0xA1, 0x02,             //   Collection (Logical)
    0x09, 0x42,             //     Usage (Tip Switch)
    0x09, 0x32,             //     Usage (In Range)
    0x15, 0x00,             //     Logical Minimum (0)
    0x25, 0x01,             //     Logical Maximum (1)
    0x75, 0x01,             //     Report Size (1)
    0x95, 0x02,             //     Report Count (2)
    0x81, 0x02,             //     Input (Data,Var,Abs)
    0x95, 0x06,             //     Report Count (6)
    0x81, 0x03,             //     Input (Const,Var,Abs)
    0x09, 0x51,             //     Usage (Contact Identifier)
    0x75, 0x08,             //     Report Size (8)
    0x95, 0x01,             //     Report Count (1)
    0x25, 0x7F,             //     Logical Maximum (127)
    0x81, 0x02,             //     Input (Data,Var,Abs)
    0x05, 0x01,             //     Usage Page (Generic Desktop)
    0x15, 0x00,             //     Logical Minimum (0)
    0x75, 0x10,             //     Report Size (16)
    0x55, 0x0E,             //     Unit Exponent (-2: cm)
    0x65, 0x11,             //     Unit (SI Lin: Distance)
    0x09, 0x30,             //     Usage (X)
    0x35, 0x00,             //     Physical Minimum (0)
    0x46, 0xA4, 0x02,       //     Physical Maximum (676 = 6.76 cm)
    0x26, 0x0F, 0x13,       //     Logical Maximum (1219)
    0x81, 0x02,             //     Input (Data,Var,Abs)
    0x09, 0x31,             //     Usage (Y)
    0x46, 0xDC, 0x05,       //     Physical Maximum (1500 = 15.00 cm)
    0x26, 0x5F, 0x2A,       //     Logical Maximum (2711)
    0x81, 0x02,             //     Input (Data,Var,Abs)
    0xC0,                   //   End Collection

    // Contacts 1..9 share identical layout (repeated for cleanest WDK compatibility)
    // Contact 1
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x09, 0x51, 0x75, 0x08, 0x95, 0x01, 0x25, 0x7F, 0x81, 0x02,
    0x05, 0x01, 0x75, 0x10, 0x09, 0x30, 0x46, 0xA4, 0x02, 0x26, 0x0F, 0x13, 0x81, 0x02,
    0x09, 0x31, 0x46, 0xDC, 0x05, 0x26, 0x5F, 0x2A, 0x81, 0x02, 0xC0,
    // Contact 2
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x09, 0x51, 0x75, 0x08, 0x95, 0x01, 0x25, 0x7F, 0x81, 0x02,
    0x05, 0x01, 0x75, 0x10, 0x09, 0x30, 0x46, 0xA4, 0x02, 0x26, 0x0F, 0x13, 0x81, 0x02,
    0x09, 0x31, 0x46, 0xDC, 0x05, 0x26, 0x5F, 0x2A, 0x81, 0x02, 0xC0,
    // Contact 3
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x09, 0x51, 0x75, 0x08, 0x95, 0x01, 0x25, 0x7F, 0x81, 0x02,
    0x05, 0x01, 0x75, 0x10, 0x09, 0x30, 0x46, 0xA4, 0x02, 0x26, 0x0F, 0x13, 0x81, 0x02,
    0x09, 0x31, 0x46, 0xDC, 0x05, 0x26, 0x5F, 0x2A, 0x81, 0x02, 0xC0,
    // Contact 4
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x09, 0x51, 0x75, 0x08, 0x95, 0x01, 0x25, 0x7F, 0x81, 0x02,
    0x05, 0x01, 0x75, 0x10, 0x09, 0x30, 0x46, 0xA4, 0x02, 0x26, 0x0F, 0x13, 0x81, 0x02,
    0x09, 0x31, 0x46, 0xDC, 0x05, 0x26, 0x5F, 0x2A, 0x81, 0x02, 0xC0,
    // Contact 5
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x09, 0x51, 0x75, 0x08, 0x95, 0x01, 0x25, 0x7F, 0x81, 0x02,
    0x05, 0x01, 0x75, 0x10, 0x09, 0x30, 0x46, 0xA4, 0x02, 0x26, 0x0F, 0x13, 0x81, 0x02,
    0x09, 0x31, 0x46, 0xDC, 0x05, 0x26, 0x5F, 0x2A, 0x81, 0x02, 0xC0,
    // Contact 6
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x09, 0x51, 0x75, 0x08, 0x95, 0x01, 0x25, 0x7F, 0x81, 0x02,
    0x05, 0x01, 0x75, 0x10, 0x09, 0x30, 0x46, 0xA4, 0x02, 0x26, 0x0F, 0x13, 0x81, 0x02,
    0x09, 0x31, 0x46, 0xDC, 0x05, 0x26, 0x5F, 0x2A, 0x81, 0x02, 0xC0,
    // Contact 7
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x09, 0x51, 0x75, 0x08, 0x95, 0x01, 0x25, 0x7F, 0x81, 0x02,
    0x05, 0x01, 0x75, 0x10, 0x09, 0x30, 0x46, 0xA4, 0x02, 0x26, 0x0F, 0x13, 0x81, 0x02,
    0x09, 0x31, 0x46, 0xDC, 0x05, 0x26, 0x5F, 0x2A, 0x81, 0x02, 0xC0,
    // Contact 8
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x09, 0x51, 0x75, 0x08, 0x95, 0x01, 0x25, 0x7F, 0x81, 0x02,
    0x05, 0x01, 0x75, 0x10, 0x09, 0x30, 0x46, 0xA4, 0x02, 0x26, 0x0F, 0x13, 0x81, 0x02,
    0x09, 0x31, 0x46, 0xDC, 0x05, 0x26, 0x5F, 0x2A, 0x81, 0x02, 0xC0,
    // Contact 9
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,
    0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
    0x95, 0x06, 0x81, 0x03, 0x09, 0x51, 0x75, 0x08, 0x95, 0x01, 0x25, 0x7F, 0x81, 0x02,
    0x05, 0x01, 0x75, 0x10, 0x09, 0x30, 0x46, 0xA4, 0x02, 0x26, 0x0F, 0x13, 0x81, 0x02,
    0x09, 0x31, 0x46, 0xDC, 0x05, 0x26, 0x5F, 0x2A, 0x81, 0x02, 0xC0,

    0x05, 0x0D,             //   Usage Page (Digitizers)
    0x55, 0x0C,             //   Unit Exponent (-4: 100 us)
    0x66, 0x01, 0x10,       //   Unit (Seconds)
    0x47, 0xFF, 0xFF, 0x00, 0x00, // Physical Maximum (65535)
    0x27, 0xFF, 0xFF, 0x00, 0x00, // Logical Maximum (65535)
    0x75, 0x10,             //   Report Size (16)
    0x95, 0x01,             //   Report Count (1)
    0x09, 0x56,             //   Usage (Scan Time)
    0x81, 0x02,             //   Input (Data,Var,Abs)
    0x55, 0x00,             //   Unit Exponent (0)
    0x65, 0x00,             //   Unit (None)
    0x09, 0x54,             //   Usage (Contact Count)
    0x25, MAX_CONTACTS,     //   Logical Maximum (10)
    0x75, 0x08,             //   Report Size (8)
    0x95, 0x01,             //   Report Count (1)
    0x81, 0x02,             //   Input (Data,Var,Abs)

    // Feature Report ID 2: Contact Count Maximum
    0x85, 0x02,             //   Report ID (2)
    0x09, 0x55,             //   Usage (Contact Count Maximum)
    0x75, 0x08,             //   Report Size (8)
    0x95, 0x01,             //   Report Count (1)
    0xB1, 0x02,             //   Feature (Data,Var,Abs)

    // Feature Report ID 3: Windows Touch Device Certification Blob (256 bytes)
    0x06, 0x00, 0xFF,       //   Usage Page (Vendor Defined 0xFF00)
    0x85, 0x03,             //   Report ID (3)
    0x09, 0xC5,             //   Usage (0xC5)
    0x15, 0x00,             //   Logical Minimum (0)
    0x26, 0xFF, 0x00,       //   Logical Maximum (255)
    0x75, 0x08,             //   Report Size (8)
    0x96, 0x00, 0x01,       //   Report Count (256)
    0xB1, 0x02,             //   Feature (Data,Var,Abs)

    0xC0                    // End Collection
};

// Standard Microsoft Touch Digitizer THQA 256-byte capability blob
static const UCHAR g_ThqaCertBlob[256] = {
    0xFC, 0x28, 0xFE, 0x84, 0x40, 0xCB, 0x9A, 0x87, 0x0D, 0xBE, 0x57, 0x3C, 0xB6, 0x70, 0x09, 0x88,
    0x07, 0x97, 0x2D, 0x2B, 0xE3, 0x38, 0x34, 0xB6, 0x6C, 0xED, 0xB0, 0xF7, 0xE5, 0x9C, 0xF6, 0xC2,
    0x2E, 0x84, 0x1B, 0xE8, 0xB4, 0x51, 0x78, 0x43, 0x1F, 0x28, 0x4B, 0x7C, 0x2D, 0x53, 0xAF, 0xFC,
    0x47, 0x70, 0x1B, 0x59, 0x6F, 0x74, 0x43, 0xC4, 0xF3, 0x47, 0x18, 0x53, 0x1A, 0xA2, 0xA1, 0x71,
    0xC7, 0x95, 0x0E, 0x31, 0x55, 0x21, 0xD3, 0xB5, 0x1E, 0xE9, 0x0C, 0xBA, 0xEC, 0xB8, 0x89, 0x19,
    0x3E, 0xB3, 0xAF, 0x75, 0x81, 0x9D, 0x53, 0xB9, 0x41, 0x57, 0xF4, 0x6D, 0x39, 0x25, 0x29, 0x7C,
    0x87, 0xD9, 0xB4, 0x98, 0x45, 0x7D, 0xA7, 0x26, 0x9C, 0x65, 0x3B, 0x85, 0x68, 0x89, 0xD7, 0x3B,
    0xBD, 0xFF, 0x14, 0x67, 0xF2, 0x2B, 0xF0, 0x2A, 0x41, 0x54, 0xF0, 0xFD, 0x2C, 0x66, 0x7C, 0xF8,
    0xC0, 0x8F, 0x33, 0x13, 0x03, 0xF1, 0xD3, 0xC1, 0x0B, 0x89, 0xD9, 0x1B, 0x62, 0xCD, 0x51, 0xB7,
    0x80, 0xB8, 0xAF, 0x3A, 0x10, 0xC1, 0x8A, 0x5B, 0xE8, 0x8A, 0x56, 0xF0, 0x8C, 0xAA, 0xFA, 0x35,
    0xE9, 0x42, 0xC4, 0x08, 0x55, 0xFF, 0x94, 0x66, 0xCC, 0x8A, 0xC7, 0x0A, 0xE6, 0xBF, 0x95, 0x7A,
    0xC6, 0x7C, 0x4E, 0x11, 0xFA, 0x04, 0x69, 0x67, 0x2E, 0x74, 0x1A, 0x23, 0x19, 0xC8, 0x56, 0xB4,
    0x78, 0x29, 0x5C, 0x5B, 0xC0, 0x24, 0x11, 0x0B, 0xC7, 0x01, 0xE4, 0x81, 0xF7, 0x09, 0xA8, 0x34,
    0xD3, 0x88, 0xC5, 0xD7, 0x81, 0xD5, 0xDF, 0x12, 0xA4, 0x6E, 0x5B, 0x50, 0x25, 0x09, 0xE6, 0x05,
    0xB6, 0x2C, 0x80, 0xB2, 0xFF, 0xF7, 0x88, 0xDC, 0xC6, 0x8F, 0x88, 0xB8, 0xC4, 0xC8, 0x3A, 0x03,
    0x69, 0x0D, 0x06, 0x33, 0x98, 0x2A, 0x3A, 0xC2, 0x28, 0xB0, 0xDD, 0x8B, 0x47, 0x4C, 0x19, 0x00
};

#pragma pack(push, 1)
typedef struct _TOUCH_CONTACT {
    UCHAR   Flags;      // bit0=TipSwitch, bit1=InRange
    UCHAR   ContactId;
    USHORT  X;
    USHORT  Y;
} TOUCH_CONTACT;

typedef struct _TOUCH_INPUT_REPORT {
    UCHAR         ReportId;
    TOUCH_CONTACT Contacts[MAX_CONTACTS];
    USHORT        ScanTime;
    UCHAR         ContactCount;
} TOUCH_INPUT_REPORT;
#pragma pack(pop)

typedef struct _TOUCH_DEVICE_CONTEXT {
    WDFDEVICE       WdfDevice;
    VHFHANDLE       VhfHandle;
    WDFWAITLOCK     SpiLock;

    PUCHAR          Spi1Base;
    ULONG           Spi1Len;
    PUCHAR          PeriCfgBase;
    ULONG           PeriCfgLen;
    PUCHAR          GpioBase;
    ULONG           GpioLen;
    PUCHAR          SpmiBase;
    ULONG           SpmiLen;

    TOUCH_IC_TYPE   IcType;
    ULONG           TouchDataAddr;
    ULONG           CmdAddr;
    ULONG           FrameAddr;
    ULONG           MatOff;
    ULONG           DiagC900;
    ULONG           DiagFtsId;
    ULONG           DiagVtpVs;
    ULONG           DiagVtpEn;
    ULONG           DiagSmc;
    ULONG           DiagPerCg;
    ULONG           DiagTopCk;
    ULONG           DiagPid;
    ULONG           DiagCmdAddr;
    ULONG           DiagAck90;
    ULONG           DiagAck91;
    ULONG           DiagIcLen;
    ULONG           DiagPatchPid;
    ULONG           DiagFrameAddr;
    ULONG           DiagMatOff;
    ULONG           DiagFrameHdr;
    ULONG           DiagBaseAvg;
    ULONG           DiagMaxDiff;
    PUCHAR          DmaBuf;
    PHYSICAL_ADDRESS DmaPa;
    BOOLEAN         UseDma;
    ULONG           DiagDmaOk;
    ULONG           DiagAck9D;
    ULONG           DiagAck9F;
    ULONG           DiagAckC1;
    ULONG           DiagPollHz;
    ULONG           DiagFrameUs;
    ULONG           DiagDmaUs;
    ULONG           DiagFifoRdUs;
    ULONG           DiagFifoWrUs;
    ULONG           DiagFifoTimeout;
    ULONG           DiagFramesOk;
    ULONG           DiagTears;
    BOOLEAN         SpiReady;
    BOOLEAN         ThpBaseReady;
    ULONG           ThpPollMiss;
    ULONG           ThpNoReadyCnt;
    ULONG           ThpQuietCnt;
    ULONG           ThpNegCnt;
    ULONG           LiftHoldoff;
    USHORT          LastLiftX;
    USHORT          LastLiftY;
    ULONG           ThpWarmupCnt;
    ULONG           PrevActiveMask;
    USHORT          PrevX[MAX_CONTACTS];
    USHORT          PrevY[MAX_CONTACTS];
    UCHAR           MissCnt[MAX_CONTACTS];
    ULONG           PendMask;
    USHORT          PendX[MAX_CONTACTS];
    USHORT          PendY[MAX_CONTACTS];
    UCHAR           PendCnt[MAX_CONTACTS];
    USHORT          ThpRaw[THP_NODE_NUM];
    LONG            ThpBase[THP_NODE_NUM];
    LONG            ThpDiff[THP_NODE_NUM];
    ULONG           ThpBgTick;
    USHORT          ThpStuckCnt[THP_NODE_NUM];

    KEVENT          StopEvent;
    PKTHREAD        PollThread;
} TOUCH_DEVICE_CONTEXT, *PTOUCH_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(TOUCH_DEVICE_CONTEXT, GetTouchContext);

static __inline ULONG SpiRead32(volatile UCHAR *Base, ULONG Off) {
    return READ_REGISTER_ULONG((volatile ULONG *)(Base + Off));
}
static __inline VOID SpiWrite32(volatile UCHAR *Base, ULONG Off, ULONG Val) {
    WRITE_REGISTER_ULONG((volatile ULONG *)(Base + Off), Val);
}

static VOID TouchDelayMs(_In_ ULONG Ms) {
    if (Ms == 0) return;
    if (KeGetCurrentIrql() == PASSIVE_LEVEL) {
        LARGE_INTEGER interval;
        interval.QuadPart = -(LONGLONG)Ms * 10000LL;
        KeDelayExecutionThread(KernelMode, FALSE, &interval);
    } else {
        for (ULONG i = 0; i < Ms; i++) {
            KeStallExecutionProcessor(1000);
        }
    }
}

static UCHAR TouchSpmiRead8(_In_ volatile UCHAR *SpmiBase, _In_ UCHAR Slave, _In_ USHORT Reg) {
    if (!SpmiBase) return 0xFF;
    if ((SpiRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0x0CUL) {
        SpiWrite32(SpmiBase, PMIF_VLD_CLR_OFF, 1UL);
    }
    for (ULONG i = 0; i < 3000; i++) {
        if ((SpiRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0) break;
    }
    SpiWrite32(SpmiBase, PMIF_ACC_OFF, 0xC0000000UL | ((ULONG)Slave << 24) | (ULONG)Reg);
    for (ULONG i = 0; i < 6000; i++) {
        if ((SpiRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0x0CUL) {
            UCHAR val = (UCHAR)(SpiRead32(SpmiBase, PMIF_RDATA_OFF) & 0xFFUL);
            SpiWrite32(SpmiBase, PMIF_VLD_CLR_OFF, 1UL);
            for (ULONG j = 0; j < 1000; j++) {
                if ((SpiRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0) break;
            }
            return val;
        }
    }
    SpiWrite32(SpmiBase, PMIF_VLD_CLR_OFF, 1UL);
    return 0xFF;
}

static VOID TouchSpmiWrite8(_In_ volatile UCHAR *SpmiBase, _In_ UCHAR Slave, _In_ USHORT Reg, _In_ UCHAR Val) {
    if (!SpmiBase) return;
    if ((SpiRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0x0CUL) {
        SpiWrite32(SpmiBase, PMIF_VLD_CLR_OFF, 1UL);
    }
    for (ULONG i = 0; i < 3000; i++) {
        if ((SpiRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0) break;
    }
    SpiWrite32(SpmiBase, PMIF_WDATA_OFF, (ULONG)Val);
    SpiWrite32(SpmiBase, PMIF_ACC_OFF, 0xE0000000UL | ((ULONG)Slave << 24) | (ULONG)Reg);
    for (ULONG i = 0; i < 6000; i++) {
        if ((SpiRead32(SpmiBase, PMIF_STA_OFF) & 0x0EUL) == 0) break;
    }
}

static VOID MtkTouchPowerAndPinmuxInit(_In_ PTOUCH_DEVICE_CONTEXT Ctx) {
    // 1. Enable MT6368 VTP 1.8V IOVDD (SPMI Slave 5: vsel=0x1DA5 -> 0x04, enable=0x1C87 -> BIT0)
    if (Ctx->SpmiBase) {
        UCHAR vsel = TouchSpmiRead8(Ctx->SpmiBase, 5, 0x1DA5);
        TouchSpmiWrite8(Ctx->SpmiBase, 5, 0x1DA5, (UCHAR)((vsel & 0xF0U) | 0x04U));
        UCHAR en = TouchSpmiRead8(Ctx->SpmiBase, 5, 0x1C87);
        TouchSpmiWrite8(Ctx->SpmiBase, 5, 0x1C87, (UCHAR)(en | 0x01U));
        Ctx->DiagVtpVs = TouchSpmiRead8(Ctx->SpmiBase, 5, 0x1DA5);
        Ctx->DiagVtpEn = TouchSpmiRead8(Ctx->SpmiBase, 5, 0x1C87);
        TouchDelayMs(5);
    }

    // 2. Configure MT6899 GPIO pinmux, AVDD 3.0V (GPIO 73), and Touch Reset pulse (GPIO 134)
    if (Ctx->GpioBase) {
        volatile UCHAR *g = Ctx->GpioBase;
        // GPIO 9 (IRQ): MODE 0 (bits[7:4] in 0x310), DIR IN
        SpiWrite32(g, 0x318, 0x000000F0UL);
        SpiWrite32(g, 0x008, (1UL << 9));

        // GPIO 50, 51, 52, 53 (SPI1 CLK/CSB/MI/MO): MODE 1 (bits[23:8] in 0x360)
        SpiWrite32(g, 0x368, 0x00FFFF00UL);
        SpiWrite32(g, 0x364, 0x00111100UL);

        // GPIO 73 (AVDD 3.0V enable): MODE 0, DIR OUT, DOUT HIGH -> 15ms
        SpiWrite32(g, 0x398, 0x000000F0UL);
        SpiWrite32(g, 0x024, (1UL << 9));
        SpiWrite32(g, 0x124, (1UL << 9));
        TouchDelayMs(15);

        // GPIO 134 (RESET): MODE 0, DIR OUT, LOW 5ms (held LOW while SPI1 host configures)
        SpiWrite32(g, 0x408, 0x0F000000UL);
        SpiWrite32(g, 0x044, (1UL << 6));
        SpiWrite32(g, 0x148, (1UL << 6));
        TouchDelayMs(5);
    }
}

static ULONG MtkSpiSmcReqInfra(VOID) {
    register ULONGLONG x0 __asm__("x0") = 0xC2000542ULL;
    register ULONGLONG x1 __asm__("x1") = 0ULL;
    register ULONGLONG x2 __asm__("x2") = 1ULL;
    register ULONGLONG x3 __asm__("x3") = 0ULL;
    __asm__ volatile(
        "smc #0"
        : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3)
        :
        : "x4", "x5", "x6", "x7", "memory"
    );
    return (ULONG)x0;
}

static VOID MtkSpiInitHw(_In_ PTOUCH_DEVICE_CONTEXT Ctx) {
    if (!Ctx->Spi1Base) return;

    MtkTouchPowerAndPinmuxInit(Ctx);

    // Enable input buffer (IES) for GPIO 50..53 (SPI1 MISO/MOSI/CLK/CSB) in IOCFG_TM1
    {
        PHYSICAL_ADDRESS iocfgPa;
        iocfgPa.QuadPart = MT6899_IOCFG_TM1_PA;
        PUCHAR iocfg = (PUCHAR)MmMapIoSpaceEx(iocfgPa, 0x100, PAGE_READWRITE | PAGE_NOCACHE);
        if (iocfg) {
            ULONG ies = SpiRead32(iocfg, IOCFG_TM1_IES_OFF);
            SpiWrite32(iocfg, IOCFG_TM1_IES_OFF, ies | IOCFG_SPI1_IES_BITS);
            MmUnmapIoSpace(iocfg, 0x100);
        }
    }

    // Request TF-A BL31 SPI1 infra access (spi-mt65xx.ko: spi_req_infra(1))
    Ctx->DiagSmc = MtkSpiSmcReqInfra();

    // Vote HW_CCF (0x10320000) for spi1_b_sel (BIT7 @ +0x20/+0x1C10) & peraop_spi1_b (BIT13 @ +0x08/+0x1C04)
    {
        PHYSICAL_ADDRESS hwvPa;
        hwvPa.QuadPart = MT6899_HW_CCF_PA;
        PUCHAR hwv = (PUCHAR)MmMapIoSpaceEx(hwvPa, 0x2000, PAGE_READWRITE | PAGE_NOCACHE);
        if (hwv) {
            SpiWrite32(hwv, HWV_TOPCK8_SET_OFF, TOPCK_SPI1_B_PDN_BIT);
            for (ULONG i = 0; i < 5000; i++) {
                if ((SpiRead32(hwv, HWV_TOPCK8_STA_OFF) & TOPCK_SPI1_B_PDN_BIT) != 0) break;
                KeStallExecutionProcessor(1);
            }
            SpiWrite32(hwv, HWV_PERI0_SET_OFF, PERAO_SPI1_B_BIT);
            for (ULONG i = 0; i < 5000; i++) {
                if ((SpiRead32(hwv, HWV_PERI0_STA_OFF) & PERAO_SPI1_B_BIT) != 0) break;
                KeStallExecutionProcessor(1);
            }
            MmUnmapIoSpace(hwv, 0x2000);
        }
    }

    // Ungate TOPCKGEN spi1_b_sel (0x10000080/88 BIT7 + UPD0 BIT28) if currently gated
    {
        PHYSICAL_ADDRESS topPa;
        topPa.QuadPart = MT6899_TOPCKGEN_PA;
        PUCHAR topCk = (PUCHAR)MmMapIoSpaceEx(topPa, 0x100, PAGE_READWRITE | PAGE_NOCACHE);
        if (topCk) {
            if ((SpiRead32(topCk, TOPCK_CLK_CFG8_STA) & TOPCK_SPI1_B_PDN_BIT) != 0) {
                SpiWrite32(topCk, TOPCK_CLK_CFG8_CLR, TOPCK_SPI1_B_PDN_BIT);
                SpiWrite32(topCk, TOPCK_CLK_CFG_UPD0, TOPCK_SPI1_B_UPD_BIT);
            }
            Ctx->DiagTopCk = SpiRead32(topCk, TOPCK_CLK_CFG8_STA);
            MmUnmapIoSpace(topCk, 0x100);
        }
    }

    // Ungate PERICFG_AO peraop_spi1_b (+0x28 CLR, BIT13 = 0x2000)
    if (Ctx->PeriCfgBase) {
        SpiWrite32(Ctx->PeriCfgBase, PERAO_CG0_CLR_OFF, PERAO_SPI1_B_BIT);
        Ctx->DiagPerCg = SpiRead32(Ctx->PeriCfgBase, PERAO_CG0_STA_OFF);
    }

    // Configure MT6899 SPI1 IPM host (live-verified from ColorOS spi1 FIFO dump)
    SpiWrite32(Ctx->Spi1Base, SPI_CMD_OFF, SPI_CMD_BASE | SPI_CMD_RST);
    __asm__ volatile("dsb sy" ::: "memory");
    KeStallExecutionProcessor(10);
    SpiWrite32(Ctx->Spi1Base, SPI_CMD_OFF, SPI_CMD_BASE);
    __asm__ volatile("dsb sy" ::: "memory");
    KeStallExecutionProcessor(10);

    SpiWrite32(Ctx->Spi1Base, SPI_PAD_SEL_OFF, 0);
    ULONG cfg3Ipm = SpiRead32(Ctx->Spi1Base, SPI_CFG3_IPM_OFF);
    SpiWrite32(Ctx->Spi1Base, SPI_CFG3_IPM_OFF, (cfg3Ipm & ~0x3FUL) | 0x09UL);
    SpiWrite32(Ctx->Spi1Base, SPI_CFG2_OFF, 0x00060006UL);
    SpiWrite32(Ctx->Spi1Base, SPI_CFG0_OFF, 0x00CF0000UL);
    SpiWrite32(Ctx->Spi1Base, SPI_CFG3_OFF, 0);
    SpiWrite32(Ctx->Spi1Base, SPI_CFG1_EX_OFF, 0);
    __asm__ volatile("dsb sy" ::: "memory");

    // Release RESET (GPIO 134) HIGH and wait 5ms (brl_power_on SPI mode select window)
    if (Ctx->GpioBase) {
        SpiWrite32(Ctx->GpioBase, 0x144, (1UL << 6));
        TouchDelayMs(5);
    }
    Ctx->SpiReady = TRUE;
}

static BOOLEAN MtkSpiTransferFifo32(
    _In_ PTOUCH_DEVICE_CONTEXT Ctx,
    _In_reads_bytes_(Len) const UCHAR *TxBuf,
    _Out_writes_bytes_opt_(Len) UCHAR *RxBuf,
    _In_ ULONG Len
) {
    if (!Ctx->Spi1Base || Len == 0 || Len > 32) return FALSE;
    volatile UCHAR *base = Ctx->Spi1Base;

    // Clear stale finish status
    (VOID)SpiRead32(base, SPI_STATUS0_OFF);

    // Always full-duplex (SPI_CFG3=0) and drain RX FIFO so writes never stall in half-duplex mode
    SpiWrite32(base, SPI_CFG3_OFF, 0UL);

    // Program packet_len in CFG1[31:16] (low 16 bits = 0) and CFG1_EX = 0
    SpiWrite32(base, SPI_CFG1_OFF, ((Len - 1UL) & 0xFFFFUL) << 16);
    SpiWrite32(base, SPI_CFG1_EX_OFF, 0UL);

    // Assert CSB LOW (IPM BIT7) before loading/starting FIFO transfer
    SpiWrite32(base, SPI_CMD_OFF, SPI_CMD_BASE | SPI_CMD_CS_LOW);
    __asm__ volatile("dsb sy" ::: "memory");

    ULONG dwords = (Len + 3UL) / 4UL;
    for (ULONG i = 0; i < dwords; i++) {
        ULONG val = 0xFFFFFFFFUL;
        if (TxBuf) {
            ULONG rem = Len - (i * 4UL);
            if (rem >= 4UL) {
                RtlCopyMemory(&val, TxBuf + (i * 4UL), 4);
            } else {
                val = 0;
                RtlCopyMemory(&val, TxBuf + (i * 4UL), rem);
            }
        }
        SpiWrite32(base, SPI_TX_DATA_OFF, val);
    }
    __asm__ volatile("dsb sy" ::: "memory");

    SpiWrite32(base, SPI_CMD_OFF, SPI_CMD_BASE | SPI_CMD_CS_LOW | SPI_CMD_ACT);
    __asm__ volatile("dsb sy" ::: "memory");

    // Poll SPI_STATUS1 (+0x20, non-destructive IDLE flag) with 2 ms QPC timeout; never poll read-to-clear STATUS0
    KeStallExecutionProcessor(2);
    LARGE_INTEGER freq;
    LARGE_INTEGER t0 = KeQueryPerformanceCounter(&freq);
    LONGLONG timeoutTicks = (freq.QuadPart > 0) ? (freq.QuadPart / 500LL) : 20000LL;
    if (timeoutTicks < 1000LL) timeoutTicks = 1000LL;
    BOOLEAN ok = FALSE;
    while (TRUE) {
        if ((SpiRead32(base, SPI_STATUS1_OFF) & 0x01UL) != 0) {
            ok = TRUE;
            break;
        }
        LARGE_INTEGER now = KeQueryPerformanceCounter(NULL);
        if ((now.QuadPart - t0.QuadPart) >= timeoutTicks) {
            break;
        }
        __asm__ volatile("yield");
    }
    if (ok) {
        (VOID)SpiRead32(base, SPI_STATUS0_OFF);
    }

    for (ULONG i = 0; i < dwords; i++) {
        ULONG val = SpiRead32(base, SPI_RX_DATA_OFF);
        if (RxBuf && ok) {
            ULONG rem = Len - (i * 4UL);
            if (rem >= 4UL) {
                RtlCopyMemory(RxBuf + (i * 4UL), &val, 4);
            } else {
                RtlCopyMemory(RxBuf + (i * 4UL), &val, rem);
            }
        }
    }

    // Deassert CSB HIGH
    SpiWrite32(base, SPI_CMD_OFF, SPI_CMD_BASE);
    __asm__ volatile("dsb sy" ::: "memory");

    if (!ok) {
        Ctx->DiagFifoTimeout++;
        SpiWrite32(base, SPI_CMD_OFF, SPI_CMD_BASE | SPI_CMD_RST);
        __asm__ volatile("dsb sy" ::: "memory");
        KeStallExecutionProcessor(10);
        SpiWrite32(base, SPI_CMD_OFF, SPI_CMD_BASE);
        __asm__ volatile("dsb sy" ::: "memory");
    }

    return ok;
}

static BOOLEAN MtkSpiTransferDma(
    _In_ PTOUCH_DEVICE_CONTEXT Ctx,
    _In_ ULONG Len
) {
    if (!Ctx->Spi1Base || !Ctx->DmaBuf || Len == 0 || Len > SPI_DMA_HALF_SIZE) return FALSE;
    volatile UCHAR *base = Ctx->Spi1Base;
    ULONGLONG txPa = (ULONGLONG)Ctx->DmaPa.QuadPart;
    ULONGLONG rxPa = txPa + SPI_DMA_HALF_SIZE;

    (VOID)SpiRead32(base, SPI_STATUS0_OFF);
    SpiWrite32(base, SPI_CFG3_OFF, 0UL);
    SpiWrite32(base, SPI_CFG1_OFF, ((Len - 1UL) & 0xFFFFUL) << 16);
    SpiWrite32(base, SPI_CFG1_EX_OFF, (Len - 1UL) >> 16);
    SpiWrite32(base, SPI_TX_SRC_OFF, (ULONG)(txPa & 0xFFFFFFFFULL));
    SpiWrite32(base, SPI_TX_SRC_64_OFF, (ULONG)(txPa >> 32));
    SpiWrite32(base, SPI_RX_DST_OFF, (ULONG)(rxPa & 0xFFFFFFFFULL));
    SpiWrite32(base, SPI_RX_DST_64_OFF, (ULONG)(rxPa >> 32));

    ULONG dmaCmd = SPI_CMD_BASE | SPI_CMD_CS_LOW | SPI_CMD_TX_DMA | SPI_CMD_RX_DMA;
    SpiWrite32(base, SPI_CMD_OFF, dmaCmd);
    __asm__ volatile("dsb sy" ::: "memory");
    SpiWrite32(base, SPI_CMD_OFF, dmaCmd | SPI_CMD_ACT);
    __asm__ volatile("dsb sy" ::: "memory");

    // Poll SPI_STATUS1 (+0x20, non-destructive IDLE flag) with 10 ms QPC timeout; never poll read-to-clear STATUS0
    KeStallExecutionProcessor(5);
    LARGE_INTEGER freq;
    LARGE_INTEGER t0 = KeQueryPerformanceCounter(&freq);
    LONGLONG timeoutTicks = (freq.QuadPart > 0) ? (freq.QuadPart / 100LL) : 100000LL;
    if (timeoutTicks < 1000LL) timeoutTicks = 1000LL;

    BOOLEAN ok = FALSE;
    while (TRUE) {
        if ((SpiRead32(base, SPI_STATUS1_OFF) & 0x01UL) != 0) {
            ok = TRUE;
            break;
        }
        LARGE_INTEGER now = KeQueryPerformanceCounter(NULL);
        if ((now.QuadPart - t0.QuadPart) >= timeoutTicks) {
            break;
        }
        __asm__ volatile("yield");
    }
    if (ok) {
        (VOID)SpiRead32(base, SPI_STATUS0_OFF);
    }

    SpiWrite32(base, SPI_CMD_OFF, SPI_CMD_BASE);
    __asm__ volatile("dsb sy" ::: "memory");

    if (!ok) {
        SpiWrite32(base, SPI_CMD_OFF, SPI_CMD_BASE | SPI_CMD_RST);
        __asm__ volatile("dsb sy" ::: "memory");
        KeStallExecutionProcessor(10);
        SpiWrite32(base, SPI_CMD_OFF, SPI_CMD_BASE);
        __asm__ volatile("dsb sy" ::: "memory");
        return FALSE;
    }
    return TRUE;
}

static BOOLEAN GoodixSpiReadDma(
    _In_ PTOUCH_DEVICE_CONTEXT Ctx,
    _In_ ULONG Addr,
    _Out_writes_bytes_opt_(Len) UCHAR *OutBuf,
    _In_ ULONG Len
) {
    if (!Ctx->DmaBuf || Len == 0 || Len > (SPI_DMA_HALF_SIZE - 8UL)) return FALSE;
    volatile UCHAR *tx = Ctx->DmaBuf;
    tx[0] = BRL_CMD_READ;
    tx[1] = (UCHAR)(Addr >> 24);
    tx[2] = (UCHAR)(Addr >> 16);
    tx[3] = (UCHAR)(Addr >> 8);
    tx[4] = (UCHAR)(Addr);
    tx[5] = 0xFF;
    tx[6] = 0xFF;
    tx[7] = 0xFF;
    // tx[8..SPI_DMA_HALF_SIZE-1] is zeroed once at allocation and never overwritten

    if (!MtkSpiTransferDma(Ctx, 8UL + Len)) {
        return FALSE;
    }
    if (OutBuf) {
        const volatile UCHAR *rx = Ctx->DmaBuf + SPI_DMA_HALF_SIZE + 8UL;
        for (ULONG i = 0; i < Len; i++) {
            OutBuf[i] = rx[i];
        }
    }
    return TRUE;
}

static BOOLEAN GoodixSpiReadChunk(
    _In_ PTOUCH_DEVICE_CONTEXT Ctx,
    _In_ ULONG Addr,
    _Out_writes_bytes_(Len) UCHAR *OutBuf,
    _In_ ULONG Len
) {
    if (Len == 0 || Len > 24) return FALSE;
    UCHAR tx[32];
    UCHAR rx[32];
    RtlFillMemory(tx, 8 + Len, 0xFF);
    RtlZeroMemory(rx, sizeof(rx));

    tx[0] = BRL_CMD_READ;
    tx[1] = (UCHAR)(Addr >> 24);
    tx[2] = (UCHAR)(Addr >> 16);
    tx[3] = (UCHAR)(Addr >> 8);
    tx[4] = (UCHAR)(Addr);
    tx[5] = 0xFF;
    tx[6] = 0xFF;
    tx[7] = 0xFF;
    for (ULONG i = 0; i < Len; i++) {
        tx[8 + i] = 0x00;
    }

    if (!MtkSpiTransferFifo32(Ctx, tx, rx, 8 + Len)) {
        return FALSE;
    }
    RtlCopyMemory(OutBuf, rx + 8, Len);
    return TRUE;
}

static BOOLEAN GoodixSpiRead(
    _In_ PTOUCH_DEVICE_CONTEXT Ctx,
    _In_ ULONG Addr,
    _Out_writes_bytes_(Len) UCHAR *OutBuf,
    _In_ ULONG Len
) {
    ULONG off = 0;
    while (off < Len) {
        ULONG chunk = Len - off;
        if (chunk > 24) chunk = 24;
        if (!GoodixSpiReadChunk(Ctx, Addr + off, OutBuf + off, chunk)) {
            return FALSE;
        }
        off += chunk;
    }
    return TRUE;
}

static BOOLEAN GoodixSpiWrite(
    _In_ PTOUCH_DEVICE_CONTEXT Ctx,
    _In_ ULONG Addr,
    _In_reads_bytes_(Len) const UCHAR *Data,
    _In_ ULONG Len
) {
    if (Len == 0 || Len > 27) return FALSE;
    UCHAR tx[32];
    tx[0] = BRL_CMD_WRITE;
    tx[1] = (UCHAR)(Addr >> 24);
    tx[2] = (UCHAR)(Addr >> 16);
    tx[3] = (UCHAR)(Addr >> 8);
    tx[4] = (UCHAR)(Addr);
    RtlCopyMemory(tx + 5, Data, Len);
    return MtkSpiTransferFifo32(Ctx, tx, NULL, 5 + Len);
}

static BOOLEAN FtsSpiRead(
    _In_ PTOUCH_DEVICE_CONTEXT Ctx,
    _In_ UCHAR Reg,
    _Out_writes_bytes_(Len) UCHAR *OutBuf,
    _In_ ULONG Len
) {
    if (Len == 0 || Len > 25) return FALSE;
    UCHAR tx[32];
    UCHAR rx[32];
    RtlZeroMemory(tx, 7 + Len);
    RtlZeroMemory(rx, sizeof(rx));
    tx[0] = Reg;
    tx[1] = FTS_CMD_READ;
    tx[2] = (UCHAR)(Len >> 8);
    tx[3] = (UCHAR)(Len & 0xFF);

    if (!MtkSpiTransferFifo32(Ctx, tx, rx, 7 + Len)) {
        return FALSE;
    }
    RtlCopyMemory(OutBuf, rx + 7, Len);
    return TRUE;
}

static __attribute__((unused)) BOOLEAN GoodixChecksumOk(_In_reads_bytes_(Len) const UCHAR *Buf, _In_ ULONG Len) {
    if (Len < 3) return FALSE;
    USHORT sum = 0;
    for (ULONG i = 0; i < Len - 2; i++) {
        sum = (USHORT)(sum + Buf[i]);
    }
    USHORT expected = (USHORT)Buf[Len - 2] | ((USHORT)Buf[Len - 1] << 8);
    return (sum == expected);
}

static ULONG GoodixSendCmd(
    _In_ PTOUCH_DEVICE_CONTEXT Ctx,
    _In_ UCHAR Cmd,
    _In_reads_bytes_(DataLen) const UCHAR *Data,
    _In_ ULONG DataLen
) {
    if (DataLen > 8) return 0xFFUL;
    UCHAR buf[16];
    RtlZeroMemory(buf, sizeof(buf));
    ULONG cmdLen = DataLen + 4UL;
    buf[0] = 0x00;
    buf[1] = 0x00;
    buf[2] = (UCHAR)cmdLen;
    buf[3] = Cmd;
    for (ULONG i = 0; i < DataLen; i++) {
        buf[4 + i] = Data[i];
    }
    USHORT sum = 0;
    for (ULONG i = 0; i < cmdLen - 2UL; i++) {
        sum = (USHORT)(sum + buf[2 + i]);
    }
    buf[DataLen + 4] = (UCHAR)(sum & 0xFFU);
    buf[DataLen + 5] = (UCHAR)((sum >> 8) & 0xFFU);

    ULONG lastAck = 0xFFUL;
    for (ULONG retry = 0; retry < 5; retry++) {
        (VOID)GoodixSpiWrite(Ctx, Ctx->CmdAddr, buf, 16);
        for (ULONG poll = 0; poll < 6; poll++) {
            UCHAR rd[16] = {0};
            if (GoodixSpiRead(Ctx, Ctx->CmdAddr, rd, 16)) {
                lastAck = rd[1];
                if (rd[1] == 0x80) {
                    TouchDelayMs(15);
                    return 0x80UL;
                }
            }
            TouchDelayMs(2);
        }
    }
    return lastAck;
}

static VOID SortLongArray(_Inout_updates_(N) LONG *Arr, _In_ ULONG N) {
    for (ULONG i = 1; i < N; i++) {
        LONG key = Arr[i];
        ULONG j = i;
        while (j > 0 && Arr[j - 1] > key) {
            Arr[j] = Arr[j - 1];
            j--;
        }
        Arr[j] = key;
    }
}

// Returns: 0 = frame not ready yet, 1 = valid tear-free frame, 2 = read error / torn / invalid frame
static ULONG GoodixReadThpFrame(
    _In_ PTOUCH_DEVICE_CONTEXT Ctx,
    _Out_writes_bytes_opt_(8) UCHAR *OutHdr
) {
    UCHAR hdrBefore[8] = {0};
    if (!GoodixSpiRead(Ctx, Ctx->FrameAddr, hdrBefore, 8)) {
        return 2;
    }
    if (hdrBefore[0] == 0xFF) {
        return 2;
    }
    if ((hdrBefore[0] & 0x80U) == 0) {
        return 0;
    }

    USHORT frameLen = (USHORT)hdrBefore[3] | ((USHORT)hdrBefore[4] << 8);
    if (frameLen != 0 && (frameLen < (USHORT)(Ctx->MatOff + THP_NODE_NUM * 2UL) || frameLen > 4096)) {
        UCHAR clr = 0x00;
        (VOID)GoodixSpiWrite(Ctx, Ctx->FrameAddr, &clr, 1);
        return 2;
    }

    BOOLEAN tearFree = FALSE;
    LARGE_INTEGER qpf = {0};
    (VOID)KeQueryPerformanceCounter(&qpf);
    ULONG rawTotal = Ctx->MatOff + THP_NODE_NUM * 2UL;
    ULONG totalLen = (rawTotal + 3UL) & ~3UL;
    for (ULONG attempt = 0; attempt < 2; attempt++) {
        BOOLEAN dmaTried = FALSE;
        if (Ctx->UseDma && totalLen <= (SPI_DMA_HALF_SIZE - 8UL)) {
            dmaTried = TRUE;
            LARGE_INTEGER dmaT0 = KeQueryPerformanceCounter(NULL);
            BOOLEAN dmaOk = GoodixSpiReadDma(Ctx, Ctx->FrameAddr, NULL, totalLen);
            LARGE_INTEGER dmaT1 = KeQueryPerformanceCounter(NULL);
            if (qpf.QuadPart > 0 && dmaT1.QuadPart >= dmaT0.QuadPart) {
                Ctx->DiagDmaUs = (ULONG)(((ULONGLONG)(dmaT1.QuadPart - dmaT0.QuadPart) * 1000000ULL) / (ULONGLONG)qpf.QuadPart);
            }
            if (dmaOk) {
                const volatile UCHAR *dmaRx = Ctx->DmaBuf + SPI_DMA_HALF_SIZE + 8UL;
                UCHAR rx0 = dmaRx[0];
                UCHAR rx1 = dmaRx[1];
                UCHAR hdrAfter[4] = {0};
                LARGE_INTEGER rdT0 = KeQueryPerformanceCounter(NULL);
                BOOLEAN postOk = GoodixSpiRead(Ctx, Ctx->FrameAddr, hdrAfter, 4);
                LARGE_INTEGER rdT1 = KeQueryPerformanceCounter(NULL);
                if (qpf.QuadPart > 0 && rdT1.QuadPart >= rdT0.QuadPart) {
                    Ctx->DiagFifoRdUs = (ULONG)(((ULONGLONG)(rdT1.QuadPart - rdT0.QuadPart) * 1000000ULL) / (ULONGLONG)qpf.QuadPart);
                }
                if (postOk &&
                    (rx0 & 0x80U) != 0 && rx0 != 0xFF &&
                    (hdrAfter[0] & 0x80U) != 0 && hdrAfter[0] != 0xFF &&
                    hdrAfter[1] == rx1) {
                    for (ULONG h = 0; h < 8; h++) hdrBefore[h] = dmaRx[h];
                    const volatile UCHAR *src = dmaRx + Ctx->MatOff;
                    for (ULONG i = 0; i < THP_NODE_NUM; i++) {
                        Ctx->ThpRaw[i] = (USHORT)src[i * 2UL] | ((USHORT)src[i * 2UL + 1UL] << 8);
                    }
                    tearFree = TRUE;
                    break;
                }
                if (attempt == 0 && postOk && (hdrAfter[0] & 0x80U) != 0 && hdrAfter[0] != 0xFF) {
                    RtlCopyMemory(hdrBefore, hdrAfter, 4);
                } else {
                    break;
                }
            } else {
                dmaTried = FALSE;
                Ctx->UseDma = FALSE;
                Ctx->DiagDmaOk = 0;
            }
        }
        if (!dmaTried) {
            BOOLEAN matOk = GoodixSpiRead(Ctx, Ctx->FrameAddr + Ctx->MatOff, (PUCHAR)Ctx->ThpRaw, THP_NODE_NUM * 2UL);
            UCHAR hdrAfter[4] = {0};
            BOOLEAN postOk = GoodixSpiRead(Ctx, Ctx->FrameAddr, hdrAfter, 4);
            if (matOk && postOk &&
                (hdrAfter[0] & 0x80U) != 0 && hdrAfter[0] != 0xFF &&
                hdrAfter[1] == hdrBefore[1]) {
                tearFree = TRUE;
                break;
            }
            if (attempt == 0 && postOk && (hdrAfter[0] & 0x80U) != 0 && hdrAfter[0] != 0xFF) {
                RtlCopyMemory(hdrBefore, hdrAfter, 4);
            } else {
                break;
            }
        }
    }

    UCHAR clr = 0x00;
    LARGE_INTEGER wrT0 = KeQueryPerformanceCounter(NULL);
    (VOID)GoodixSpiWrite(Ctx, Ctx->FrameAddr, &clr, 1);
    LARGE_INTEGER wrT1 = KeQueryPerformanceCounter(NULL);
    if (qpf.QuadPart > 0 && wrT1.QuadPart >= wrT0.QuadPart) {
        Ctx->DiagFifoWrUs = (ULONG)(((ULONGLONG)(wrT1.QuadPart - wrT0.QuadPart) * 1000000ULL) / (ULONGLONG)qpf.QuadPart);
    }

    if (!tearFree) {
        Ctx->DiagTears++;
        return 2;
    }

    for (ULONG i = 0; i < THP_NODE_NUM; i++) {
        if (Ctx->ThpRaw[i] < 3000 || Ctx->ThpRaw[i] > 25000) {
            return 2;
        }
    }

    if (OutHdr) {
        RtlCopyMemory(OutHdr, hdrBefore, 8);
    }
    return 1;
}

static VOID GoodixComputeCleanDiff(_In_ PTOUCH_DEVICE_CONTEXT Ctx) {
    for (ULONG i = 0; i < THP_NODE_NUM; i++) {
        Ctx->ThpDiff[i] = Ctx->ThpBase[i] - (LONG)Ctx->ThpRaw[i];
    }

    // Per-TX-row common-mode cancellation (eliminates OLED EMI row jumps)
    for (ULONG t = 0; t < THP_TX_NUM; t++) {
        LONG tmp[THP_RX_NUM];
        ULONG baseIdx = t * THP_RX_NUM;
        for (ULONG r = 0; r < THP_RX_NUM; r++) {
            tmp[r] = Ctx->ThpDiff[baseIdx + r];
        }
        SortLongArray(tmp, THP_RX_NUM);
        LONG sumMid = 0;
        for (ULONG k = 10; k < 26; k++) {
            sumMid += tmp[k];
        }
        LONG rowOfs = sumMid / 16;
        for (ULONG r = 0; r < THP_RX_NUM; r++) {
            Ctx->ThpDiff[baseIdx + r] -= rowOfs;
        }
    }

    // Per-RX-col common-mode cancellation
    for (ULONG r = 0; r < THP_RX_NUM; r++) {
        LONG ctmp[THP_TX_NUM];
        for (ULONG t = 0; t < THP_TX_NUM; t++) {
            ctmp[t] = Ctx->ThpDiff[t * THP_RX_NUM + r];
        }
        SortLongArray(ctmp, THP_TX_NUM);
        LONG sumMid = 0;
        for (ULONG k = 4; k < 12; k++) {
            sumMid += ctmp[k];
        }
        LONG colOfs = sumMid / 8;
        for (ULONG t = 0; t < THP_TX_NUM; t++) {
            Ctx->ThpDiff[t * THP_RX_NUM + r] -= colOfs;
        }
    }
}

static VOID TouchProbeIc(_In_ PTOUCH_DEVICE_CONTEXT Ctx) {
    // 1. Try Goodix Berlin (brl_select_spi_mode: write 0x01 to 0xC900 right after 5ms reset, then wait 80ms & retry if needed)
    UCHAR mode = 0x01;
    UCHAR rdBack = 0xFF;
    BOOLEAN goodixAlive = FALSE;
    for (ULONG retry = 0; retry < 3; retry++) {
        (VOID)GoodixSpiWrite(Ctx, BRL_SPI_MODE_ADDR, &mode, 1);
        TouchDelayMs(2);
        if (GoodixSpiRead(Ctx, BRL_SPI_MODE_ADDR, &rdBack, 1) && rdBack == 0x01) {
            goodixAlive = TRUE;
            break;
        }
    }
    TouchDelayMs(80);
    if (!goodixAlive) {
        for (ULONG retry = 0; retry < 3; retry++) {
            (VOID)GoodixSpiWrite(Ctx, BRL_SPI_MODE_ADDR, &mode, 1);
            TouchDelayMs(2);
            if (GoodixSpiRead(Ctx, BRL_SPI_MODE_ADDR, &rdBack, 1) && rdBack == 0x01) {
                goodixAlive = TRUE;
                break;
            }
        }
    }
    Ctx->DiagC900 = rdBack;

    if (goodixAlive) {
        Ctx->IcType = TOUCH_IC_GOODIX;
        for (ULONG w = 0; w < 100; w++) {
            UCHAR lh[2] = {0, 0};
            if (GoodixSpiRead(Ctx, BRL_IC_INFO_ADDR_V2, lh, 2)) {
                USHORT l = (USHORT)lh[0] | ((USHORT)lh[1] << 8);
                if (l >= 160 && l <= 1024) break;
            }
            TouchDelayMs(10);
        }
        {
            UCHAR pid[4] = {0};
            if (GoodixSpiRead(Ctx, 0x00010014UL, pid, 4)) {
                Ctx->DiagPid = (ULONG)pid[0] | ((ULONG)pid[1] << 8) | ((ULONG)pid[2] << 16) | ((ULONG)pid[3] << 24);
            }
            UCHAR patchPid[4] = {0};
            if (GoodixSpiRead(Ctx, 0x00010022UL, patchPid, 4)) {
                Ctx->DiagPatchPid = (ULONG)patchPid[0] | ((ULONG)patchPid[1] << 8) | ((ULONG)patchPid[2] << 16) | ((ULONG)patchPid[3] << 24);
            }
        }
        const ULONG infoAddrs[2] = { BRL_IC_INFO_ADDR_V2, BRL_IC_INFO_ADDR_V1 };
        for (ULONG a = 0; a < 2; a++) {
            UCHAR hdr[2] = {0, 0};
            if (!GoodixSpiRead(Ctx, infoAddrs[a], hdr, 2)) continue;
            USHORT len = (USHORT)hdr[0] | ((USHORT)hdr[1] << 8);
            if (len < 160 || len > 1024) continue;
            Ctx->DiagIcLen = len;

            PUCHAR buf = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, len, MT6899_TOUCH_TAG);
            if (!buf) continue;
            if (GoodixSpiRead(Ctx, infoAddrs[a], buf, len)) {
                ULONG pos = 32;
                BOOLEAN ok = TRUE;
                static const ULONG maxCnt[5] = { 5, 10, 10, 10, 8 };
                for (ULONG k = 0; k < 5; k++) {
                    if (pos >= len) { ok = FALSE; break; }
                    UCHAR cnt = buf[pos++];
                    if (cnt > maxCnt[k]) { ok = FALSE; break; }
                    pos += (ULONG)cnt * 2UL;
                }
                if (ok && pos + 48 <= len) {
                    ULONG ca = (ULONG)buf[pos + 0] |
                               ((ULONG)buf[pos + 1] << 8) |
                               ((ULONG)buf[pos + 2] << 16) |
                               ((ULONG)buf[pos + 3] << 24);
                    if (ca >= 0x00010000UL && ca <= 0x00030000UL) {
                        Ctx->CmdAddr = ca;
                    }
                    ULONG fa = (ULONG)buf[pos + 24] |
                               ((ULONG)buf[pos + 25] << 8) |
                               ((ULONG)buf[pos + 26] << 16) |
                               ((ULONG)buf[pos + 27] << 24);
                    if (fa >= 0x00010000UL && fa <= 0x00030000UL) {
                        Ctx->FrameAddr = fa;
                    }
                    USHORT headLen = (USHORT)buf[pos + 28] | ((USHORT)buf[pos + 29] << 8);
                    USHORT attrLen = (USHORT)buf[pos + 30] | ((USHORT)buf[pos + 31] << 8);
                    USHORT logLen  = (USHORT)buf[pos + 32] | ((USHORT)buf[pos + 33] << 8);
                    ULONG moff = (ULONG)headLen + (ULONG)attrLen + (ULONG)logLen + 20UL;
                    if (moff >= 0x40UL && moff <= 0x200UL) {
                        Ctx->MatOff = moff;
                    }
                    ULONG td = (ULONG)buf[pos + 44] |
                               ((ULONG)buf[pos + 45] << 8) |
                               ((ULONG)buf[pos + 46] << 16) |
                               ((ULONG)buf[pos + 47] << 24);
                    if (td >= 0x00010000UL && td <= 0x00030000UL) {
                        Ctx->TouchDataAddr = td;
                        ExFreePoolWithTag(buf, MT6899_TOUCH_TAG);
                        break;
                    }
                }
            }
            ExFreePoolWithTag(buf, MT6899_TOUCH_TAG);
        }
        Ctx->DiagCmdAddr = Ctx->CmdAddr;
        Ctx->DiagFrameAddr = Ctx->FrameAddr;
        Ctx->DiagMatOff = Ctx->MatOff;
        if (Ctx->DmaBuf) {
            UCHAR refBuf[64] = {0};
            UCHAR dmaBuf[64] = {0};
            ULONG probeFrameLen = ((Ctx->MatOff + THP_NODE_NUM * 2UL) + 3UL) & ~3UL;
            if (probeFrameLen <= (SPI_DMA_HALF_SIZE - 8UL) &&
                GoodixSpiRead(Ctx, BRL_IC_INFO_ADDR_V2, refBuf, sizeof(refBuf)) &&
                GoodixSpiReadDma(Ctx, BRL_IC_INFO_ADDR_V2, dmaBuf, sizeof(dmaBuf)) &&
                RtlCompareMemory(refBuf, dmaBuf, sizeof(refBuf)) == sizeof(refBuf) &&
                GoodixSpiReadDma(Ctx, Ctx->FrameAddr, NULL, probeFrameLen)) {
                Ctx->UseDma = TRUE;
                Ctx->DiagDmaOk = 1;
            } else {
                Ctx->UseDma = FALSE;
                Ctx->DiagDmaOk = 0;
            }
        }
        {
            UCHAR thpOn[2] = { 0x01, 0x01 };
            Ctx->DiagAck90 = GoodixSendCmd(Ctx, 0x90, thpOn, 2);
            UCHAR coordOff[1] = { 0x00 };
            Ctx->DiagAck91 = GoodixSendCmd(Ctx, 0x91, coordOff, 1);
            UCHAR rate240[1] = { 0x01 };
            Ctx->DiagAck9D = GoodixSendCmd(Ctx, 0x9D, rate240, 1);
            UCHAR idleOff[1] = { 0x00 };
            Ctx->DiagAck9F = GoodixSendCmd(Ctx, 0x9F, idleOff, 1);
            UCHAR rptHi[2] = { 0x01, 0x00 };
            Ctx->DiagAckC1 = GoodixSendCmd(Ctx, 0xC1, rptHi, 2);
            UCHAR clr0 = 0x00;
            (VOID)GoodixSpiWrite(Ctx, Ctx->FrameAddr, &clr0, 1);

            RtlZeroMemory(Ctx->ThpDiff, sizeof(Ctx->ThpDiff));
            ULONG seen = 0;
            ULONG kept = 0;
            for (ULONG w = 0; w < 40 && kept < 8; w++) {
                TouchDelayMs(8);
                UCHAR fh[8] = {0};
                if (GoodixReadThpFrame(Ctx, fh) != 1) continue;
                Ctx->DiagFrameHdr = ((ULONG)fh[0] << 8) | (ULONG)fh[1];
                seen++;
                if (seen > 12) {
                    for (ULONG i = 0; i < THP_NODE_NUM; i++) {
                        Ctx->ThpDiff[i] += (LONG)Ctx->ThpRaw[i];
                    }
                    kept++;
                }
            }
            if (kept > 0) {
                ULONGLONG sumAvg = 0;
                for (ULONG i = 0; i < THP_NODE_NUM; i++) {
                    Ctx->ThpBase[i] = Ctx->ThpDiff[i] / (LONG)kept;
                    sumAvg += (ULONGLONG)(Ctx->ThpBase[i] > 0 ? Ctx->ThpBase[i] : 0);
                }
                Ctx->DiagBaseAvg = (ULONG)(sumAvg / THP_NODE_NUM);
                Ctx->ThpBaseReady = TRUE;
            }
        }
        return;
    }

    // 2. Fallback: probe FocalTech FT3683G (chip ID reg 0xA3)
    UCHAR idBuf[2] = {0, 0};
    if (FtsSpiRead(Ctx, FTS_REG_CHIP_ID, idBuf, 2)) {
        Ctx->DiagFtsId = (ULONG)idBuf[0] | ((ULONG)idBuf[1] << 8);
        if (idBuf[0] != 0x00 && idBuf[0] != 0xFF) {
            Ctx->IcType = TOUCH_IC_FOCALTECH;
            return;
        }
    }

    Ctx->IcType = TOUCH_IC_GOODIX;
}

static USHORT ScaleCoordX(USHORT RawX) {
    ULONG x;
    if (RawX < SCREEN_WIDTH) {
        x = RawX;
    } else if (RawX <= SCREEN_WIDTH * 10UL) {
        x = RawX / 10UL;
    } else if (RawX <= SCREEN_WIDTH * 16UL) {
        x = RawX / 16UL;
    } else {
        x = RawX / 100UL;
    }
    x *= COORD_SCALE;
    if (x >= HID_WIDTH) x = HID_WIDTH - 1;
    return (USHORT)x;
}

static USHORT ScaleCoordY(USHORT RawY) {
    ULONG y;
    if (RawY < SCREEN_HEIGHT) {
        y = RawY;
    } else if (RawY <= SCREEN_HEIGHT * 10UL) {
        y = RawY / 10UL;
    } else if (RawY <= SCREEN_HEIGHT * 16UL) {
        y = RawY / 16UL;
    } else {
        y = RawY / 100UL;
    }
    y *= COORD_SCALE;
    if (y >= HID_HEIGHT) y = HID_HEIGHT - 1;
    return (USHORT)y;
}

static USHORT MapThpAxisToHid(_In_ ULONG NodeQ8, _In_ ULONG NumNodes, _In_ ULONG HidSpan) {
    const ULONG EDGE_IN = 51UL; // 0.20 * 256
    const ULONG ONE = 256UL;
    const ULONG HI_EDGE = (NumNodes - 2UL) * 256UL;
    const ULONG HI_OUT = (NumNodes - 1UL) * 256UL - EDGE_IN;

    if (NodeQ8 <= EDGE_IN) {
        return 0;
    }
    if (NodeQ8 >= HI_OUT) {
        return (USHORT)(HidSpan - 1UL);
    }
    if (NodeQ8 < ONE) {
        ULONGLONG edgeSpan = (384ULL * (ULONGLONG)HidSpan) / ((ULONGLONG)NumNodes * 256ULL);
        ULONGLONG pos = ((ULONGLONG)(NodeQ8 - EDGE_IN) * edgeSpan + ((ONE - EDGE_IN) / 2UL)) / (ULONGLONG)(ONE - EDGE_IN);
        if (pos >= HidSpan) pos = HidSpan - 1UL;
        return (USHORT)pos;
    }
    if (NodeQ8 > HI_EDGE) {
        ULONGLONG startPos = ((ULONGLONG)(HI_EDGE + 128UL) * (ULONGLONG)HidSpan) / ((ULONGLONG)NumNodes * 256ULL);
        ULONGLONG remSpan = (ULONGLONG)(HidSpan - 1UL) - startPos;
        ULONGLONG pos = startPos + ((ULONGLONG)(NodeQ8 - HI_EDGE) * remSpan + ((HI_OUT - HI_EDGE) / 2UL)) / (ULONGLONG)(HI_OUT - HI_EDGE);
        if (pos >= HidSpan) pos = HidSpan - 1UL;
        return (USHORT)pos;
    }
    ULONGLONG pos = ((ULONGLONG)(NodeQ8 + 128UL) * (ULONGLONG)HidSpan + (ULONGLONG)(NumNodes * 128UL)) / ((ULONGLONG)NumNodes * 256ULL);
    if (pos >= HidSpan) pos = HidSpan - 1UL;
    return (USHORT)pos;
}

static USHORT GetScanTime100Us(VOID) {
    LARGE_INTEGER freq;
    LARGE_INTEGER cnt = KeQueryPerformanceCounter(&freq);
    if (freq.QuadPart == 0) return 0;
    ULONGLONG ticks100us = ((ULONGLONG)cnt.QuadPart * 10000ULL) / (ULONGLONG)freq.QuadPart;
    return (USHORT)(ticks100us & 0xFFFFULL);
}

static VOID SubmitTouchReport(
    _In_ PTOUCH_DEVICE_CONTEXT Ctx,
    _In_ const TOUCH_CONTACT *Contacts,
    _In_ UCHAR Count
) {
    if (!Ctx->VhfHandle || Count == 0) return;

    TOUCH_INPUT_REPORT rpt;
    RtlZeroMemory(&rpt, sizeof(rpt));
    rpt.ReportId = 1;
    for (UCHAR i = 0; i < Count && i < MAX_CONTACTS; i++) {
        rpt.Contacts[i] = Contacts[i];
    }
    rpt.ScanTime = GetScanTime100Us();
    rpt.ContactCount = (Count > MAX_CONTACTS) ? MAX_CONTACTS : Count;

    HID_XFER_PACKET pkt;
    pkt.reportBuffer = (PUCHAR)&rpt;
    pkt.reportBufferLen = sizeof(rpt);
    pkt.reportId = 1;
    (VOID)VhfReadReportSubmit(Ctx->VhfHandle, &pkt);
}

static VOID TouchPollWorker(_In_ PVOID StartContext) {
    PTOUCH_DEVICE_CONTEXT ctx = (PTOUCH_DEVICE_CONTEXT)StartContext;
    KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY);
    LARGE_INTEGER interval;
    ULONG idleTicks = 0;
    LARGE_INTEGER qpf = {0};
    LARGE_INTEGER winStart = KeQueryPerformanceCounter(&qpf);
    ULONGLONG winFrames = 0;
    ULONGLONG winReadTicks = 0;

    while (TRUE) {
        interval.QuadPart = (ctx->PrevActiveMask != 0 || ctx->PendMask != 0 || idleTicks < 500) ? -10000LL : -20000LL;
        NTSTATUS waitSt = KeWaitForSingleObject(&ctx->StopEvent, Executive, KernelMode, FALSE, &interval);
        if (waitSt == STATUS_SUCCESS) {
            break;
        }

        BOOLEAN hasTouchEvent = FALSE;
        ULONG curMask = 0;
        USHORT curX[MAX_CONTACTS] = {0};
        USHORT curY[MAX_CONTACTS] = {0};
        BOOLEAN writeStats = FALSE;
        ULONG statPollHz = 0;
        ULONG statFrameUs = 0;
        ULONG statDmaOk = 0;
        ULONG statDmaUs = 0;
        ULONG statFifoRdUs = 0;
        ULONG statFifoWrUs = 0;
        ULONG statFifoTimeout = 0;
        ULONG statFramesOk = 0;
        ULONG statTears = 0;
        ULONG statBaseAvg = 0;

        WdfWaitLockAcquire(ctx->SpiLock, NULL);
        if (!ctx->SpiReady) {
            MtkSpiInitHw(ctx);
            TouchProbeIc(ctx);
        }

        if (ctx->IcType == TOUCH_IC_FOCALTECH) {
            UCHAR ftsBuf[24] = {0};
            if (FtsSpiRead(ctx, FTS_REG_TOUCH_DATA, ftsBuf, sizeof(ftsBuf))) {
                UCHAR cnt = ftsBuf[1] & 0x0FU;
                if (cnt <= 3) {
                    hasTouchEvent = TRUE;
                    for (UCHAR i = 0; i < cnt; i++) {
                        const UCHAR *p = &ftsBuf[2 + (i * 6)];
                        UCHAR evt = (p[0] >> 6) & 0x03U;
                        UCHAR id = (p[2] >> 4) & 0x0FU;
                        if (id < MAX_CONTACTS && (evt == 0 || evt == 2)) {
                            USHORT rx = ((USHORT)(p[0] & 0x0FU) << 8) | (USHORT)p[1];
                            USHORT ry = ((USHORT)(p[2] & 0x0FU) << 8) | (USHORT)p[3];
                            curMask |= (1UL << id);
                            curX[id] = ScaleCoordX(rx);
                            curY[id] = ScaleCoordY(ry);
                        }
                    }
                }
            }
        } else {
            UCHAR hdr[8] = {0};
            LARGE_INTEGER rdT0 = KeQueryPerformanceCounter(NULL);
            ULONG rdSt = GoodixReadThpFrame(ctx, hdr);
            LARGE_INTEGER rdT1 = KeQueryPerformanceCounter(NULL);
            if (rdSt == 0) {
                ctx->ThpNoReadyCnt++;
                if (ctx->ThpNoReadyCnt == 80) {
                    UCHAR clr = 0x00;
                    (VOID)GoodixSpiWrite(ctx, ctx->FrameAddr, &clr, 1);
                }
                if (ctx->ThpNoReadyCnt >= 120) {
                    ctx->PendMask = 0;
                    RtlZeroMemory(ctx->PendCnt, sizeof(ctx->PendCnt));
                    RtlZeroMemory(ctx->MissCnt, sizeof(ctx->MissCnt));
                    if (ctx->PrevActiveMask != 0) {
                        hasTouchEvent = TRUE;
                        curMask = 0;
                    }
                    ctx->ThpNoReadyCnt = 0;
                }
            } else if (rdSt == 2) {
                ctx->ThpPollMiss++;
                if (ctx->ThpPollMiss >= 25) {
                    UCHAR clr = 0x00;
                    (VOID)GoodixSpiWrite(ctx, ctx->FrameAddr, &clr, 1);
                    ctx->PendMask = 0;
                    RtlZeroMemory(ctx->PendCnt, sizeof(ctx->PendCnt));
                    RtlZeroMemory(ctx->MissCnt, sizeof(ctx->MissCnt));
                    if (ctx->PrevActiveMask != 0) {
                        hasTouchEvent = TRUE;
                        curMask = 0;
                    }
                    ctx->ThpPollMiss = 0;
                }
            } else {
                ctx->ThpPollMiss = 0;
                ctx->ThpNoReadyCnt = 0;
                ctx->DiagFramesOk++;
                winFrames++;
                if (rdT1.QuadPart > rdT0.QuadPart) {
                    winReadTicks += (ULONGLONG)(rdT1.QuadPart - rdT0.QuadPart);
                }
                if (ctx->LiftHoldoff > 0) {
                    ctx->LiftHoldoff--;
                }
                ctx->DiagFrameHdr = ((ULONG)hdr[0] << 8) | (ULONG)hdr[1];

                if (!ctx->ThpBaseReady) {
                    ctx->ThpWarmupCnt++;
                    if (ctx->ThpWarmupCnt >= 12) {
                        ULONGLONG sumAvg = 0;
                        for (ULONG i = 0; i < THP_NODE_NUM; i++) {
                            ctx->ThpBase[i] = (LONG)ctx->ThpRaw[i];
                            sumAvg += (ULONGLONG)ctx->ThpRaw[i];
                        }
                        ctx->DiagBaseAvg = (ULONG)(sumAvg / THP_NODE_NUM);
                        ctx->ThpBaseReady = TRUE;
                    }
                } else {
                    GoodixComputeCleanDiff(ctx);

                    LONG bestVal = 0;
                    LONG minVal = 0;
                    ULONG over200 = 0;
                    for (ULONG i = 0; i < THP_NODE_NUM; i++) {
                        LONG d = ctx->ThpDiff[i];
                        if (d >= 200) over200++;
                        if (d > bestVal) bestVal = d;
                        if (d < minVal) minVal = d;
                    }
                    ctx->DiagMaxDiff = (bestVal > 0) ? (ULONG)bestVal : 0UL;

                    if (over200 > 140) {
                        // Corrupted or full-palm flood frame: discard without reporting or corrupting baseline
                    } else {
                        USHORT candX[MAX_CONTACTS];
                        USHORT candY[MAX_CONTACTS];
                        ULONG  candTx[MAX_CONTACTS];
                        ULONG  candRx[MAX_CONTACTS];
                        LONG   candVal[MAX_CONTACTS];
                        ULONG  candCnt = 0;

                        if (bestVal >= 150) {
                            for (ULONG t = 0; t < THP_TX_NUM; t++) {
                                for (ULONG r = 0; r < THP_RX_NUM; r++) {
                                    LONG v = ctx->ThpDiff[t * THP_RX_NUM + r];
                                    if (v < 150) continue;

                                    BOOLEAN isPeak = TRUE;
                                    ULONG neighCnt = 0;
                                    LONG sum3x3 = 0;
                                    LONG min3x3 = 0;
                                    for (LONG dt = -1; dt <= 1; dt++) {
                                        LONG nt = (LONG)t + dt;
                                        if (nt < 0 || nt >= (LONG)THP_TX_NUM) continue;
                                        for (LONG dr = -1; dr <= 1; dr++) {
                                            LONG nr = (LONG)r + dr;
                                            if (nr < 0 || nr >= (LONG)THP_RX_NUM) continue;
                                            LONG nv = ctx->ThpDiff[(ULONG)nt * THP_RX_NUM + (ULONG)nr];
                                            if (nv >= 100) neighCnt++;
                                            if (nv >= 50) sum3x3 += nv;
                                            if (nv < min3x3) min3x3 = nv;
                                            if ((dt != 0 || dr != 0) &&
                                                (nv > v || (nv == v && (dt < 0 || (dt == 0 && dr < 0))))) {
                                                isPeak = FALSE;
                                            }
                                        }
                                    }
                                    if (!isPeak || min3x3 < -180) continue;

                                    ULONGLONG sumW = 0, sumTx = 0, sumRx = 0;
                                    ULONG t0 = (t > 0) ? (t - 1) : 0;
                                    ULONG t1 = (t + 1 < THP_TX_NUM) ? (t + 1) : (THP_TX_NUM - 1);
                                    ULONG r0 = (r > 0) ? (r - 1) : 0;
                                    ULONG r1 = (r + 1 < THP_RX_NUM) ? (r + 1) : (THP_RX_NUM - 1);
                                    LONG cFloor = v / 8;
                                    if (cFloor < 45) cFloor = 45;
                                    for (ULONG wt = t0; wt <= t1; wt++) {
                                        for (ULONG wr = r0; wr <= r1; wr++) {
                                            LONG w = ctx->ThpDiff[wt * THP_RX_NUM + wr];
                                            if (w > cFloor && w >= 60) {
                                                ULONGLONG uw = (ULONGLONG)(w - cFloor);
                                                sumW += uw;
                                                sumTx += uw * (ULONGLONG)wt;
                                                sumRx += uw * (ULONGLONG)wr;
                                            }
                                        }
                                    }
                                    if (sumW == 0) continue;

                                    ULONG txQ8 = (ULONG)((sumTx * 256ULL + sumW / 2ULL) / sumW);
                                    ULONG rxQ8 = (ULONG)((sumRx * 256ULL + sumW / 2ULL) / sumW);
                                    USHORT sx = MapThpAxisToHid(txQ8, THP_TX_NUM, HID_WIDTH);
                                    USHORT sy = MapThpAxisToHid(rxQ8, THP_RX_NUM, HID_HEIGHT);

                                    BOOLEAN nearActive = FALSE;
                                    for (ULONG id = 0; id < MAX_CONTACTS; id++) {
                                        if (!(ctx->PrevActiveMask & (1UL << id))) continue;
                                        LONG dx = (LONG)sx - (LONG)ctx->PrevX[id];
                                        LONG dy = (LONG)sy - (LONG)ctx->PrevY[id];
                                        if ((ULONG)(dx * dx + dy * dy) < (1440UL * 1440UL)) {
                                            nearActive = TRUE;
                                            break;
                                        }
                                    }

                                    BOOLEAN isEdge = (t == 0 || t == THP_TX_NUM - 1 || r == 0 || r == THP_RX_NUM - 1);
                                    LONG peakThd   = nearActive ? (isEdge ? 140 : 145) : (isEdge ? 185 : 195);
                                    LONG sumThd    = nearActive ? (isEdge ? 180 : 220) : (isEdge ? 240 : 290);
                                    ULONG minNeigh = (nearActive || v >= 220) ? 1UL : 2UL;
                                    if (v < peakThd || neighCnt < minNeigh || sum3x3 < sumThd) continue;

                                    BOOLEAN merged = FALSE;
                                    for (ULONG k = 0; k < candCnt; k++) {
                                        ULONG dtx = (t > candTx[k]) ? (t - candTx[k]) : (candTx[k] - t);
                                        ULONG drx = (r > candRx[k]) ? (r - candRx[k]) : (candRx[k] - r);
                                        if (dtx < 2 && drx < 2) {
                                            merged = TRUE;
                                            break;
                                        }
                                    }
                                    if (merged) continue;

                                    if (candCnt < MAX_CONTACTS) {
                                        candTx[candCnt] = t;
                                        candRx[candCnt] = r;
                                        candX[candCnt] = (USHORT)sx;
                                        candY[candCnt] = (USHORT)sy;
                                        candVal[candCnt] = v;
                                        candCnt++;
                                    } else {
                                        ULONG minIdx = 0;
                                        for (ULONG k = 1; k < MAX_CONTACTS; k++) {
                                            if (candVal[k] < candVal[minIdx]) minIdx = k;
                                        }
                                        if (v > candVal[minIdx]) {
                                            candTx[minIdx] = t;
                                            candRx[minIdx] = r;
                                            candX[minIdx] = (USHORT)sx;
                                            candY[minIdx] = (USHORT)sy;
                                            candVal[minIdx] = v;
                                        }
                                    }
                                }
                            }
                        }

                        // Pass 1: Track existing active Contact IDs via nearest-neighbor match (< 360 px = 1440 Q2)
                        BOOLEAN matched[MAX_CONTACTS] = {0};
                        ULONG usedIds = 0;
                        for (ULONG c = 0; c < candCnt; c++) {
                            ULONG bestId = MAX_CONTACTS;
                            ULONG bestD2 = 1440UL * 1440UL;
                            for (ULONG id = 0; id < MAX_CONTACTS; id++) {
                                ULONG bit = 1UL << id;
                                if (!(ctx->PrevActiveMask & bit) || (usedIds & bit)) continue;
                                LONG dx = (LONG)candX[c] - (LONG)ctx->PrevX[id];
                                LONG dy = (LONG)candY[c] - (LONG)ctx->PrevY[id];
                                ULONG d2 = (ULONG)(dx * dx + dy * dy);
                                if (d2 < bestD2) {
                                    bestD2 = d2;
                                    bestId = id;
                                }
                            }
                            if (bestId < MAX_CONTACTS) {
                                usedIds |= (1UL << bestId);
                                curMask |= (1UL << bestId);
                                if (bestD2 <= 64UL) {
                                    curX[bestId] = (USHORT)(((ULONG)ctx->PrevX[bestId] * 12UL + (ULONG)candX[c] * 4UL + 8UL) >> 4);
                                    curY[bestId] = (USHORT)(((ULONG)ctx->PrevY[bestId] * 12UL + (ULONG)candY[c] * 4UL + 8UL) >> 4);
                                } else if (bestD2 <= 256UL) {
                                    curX[bestId] = (USHORT)(((ULONG)ctx->PrevX[bestId] * 7UL + (ULONG)candX[c] * 9UL + 8UL) >> 4);
                                    curY[bestId] = (USHORT)(((ULONG)ctx->PrevY[bestId] * 7UL + (ULONG)candY[c] * 9UL + 8UL) >> 4);
                                } else if (bestD2 <= 1024UL) {
                                    curX[bestId] = (USHORT)(((ULONG)ctx->PrevX[bestId] * 3UL + (ULONG)candX[c] * 13UL + 8UL) >> 4);
                                    curY[bestId] = (USHORT)(((ULONG)ctx->PrevY[bestId] * 3UL + (ULONG)candY[c] * 13UL + 8UL) >> 4);
                                } else {
                                    curX[bestId] = candX[c];
                                    curY[bestId] = candY[c];
                                }
                                matched[c] = TRUE;
                            }
                        }

                        // Pass 2: Fast tap promotion + 2-frame debounce for light touches + tight lift holdoff guard
                        ULONG nextPendMask = 0;
                        USHORT nextPendX[MAX_CONTACTS] = {0};
                        USHORT nextPendY[MAX_CONTACTS] = {0};
                        UCHAR nextPendCnt[MAX_CONTACTS] = {0};
                        for (ULONG c = 0; c < candCnt; c++) {
                            if (matched[c]) continue;
                            ULONG bestP = MAX_CONTACTS;
                            ULONG bestPD2 = 800UL * 800UL;
                            for (ULONG p = 0; p < MAX_CONTACTS; p++) {
                                if (!(ctx->PendMask & (1UL << p))) continue;
                                LONG dx = (LONG)candX[c] - (LONG)ctx->PendX[p];
                                LONG dy = (LONG)candY[c] - (LONG)ctx->PendY[p];
                                ULONG pd2 = (ULONG)(dx * dx + dy * dy);
                                if (pd2 < bestPD2) {
                                    bestPD2 = pd2;
                                    bestP = p;
                                }
                            }
                            UCHAR newCnt = (bestP < MAX_CONTACTS) ? (UCHAR)(ctx->PendCnt[bestP] + 1U) : 1U;
                            BOOLEAN holdoffBlocked = FALSE;
                            if (ctx->LiftHoldoff > 0) {
                                LONG hdx = (LONG)candX[c] - (LONG)ctx->LastLiftX;
                                LONG hdy = (LONG)candY[c] - (LONG)ctx->LastLiftY;
                                if ((ULONG)(hdx * hdx + hdy * hdy) < (140UL * 140UL)) {
                                    holdoffBlocked = TRUE;
                                }
                            }
                            BOOLEAN promoted = FALSE;
                            if ((candVal[c] >= 210 || newCnt >= 2) && !holdoffBlocked) {
                                for (ULONG id = 0; id < MAX_CONTACTS; id++) {
                                    ULONG bit = 1UL << id;
                                    if (!(curMask & bit)) {
                                        curMask |= bit;
                                        curX[id] = candX[c];
                                        curY[id] = candY[c];
                                        promoted = TRUE;
                                        break;
                                    }
                                }
                            }
                            if (!promoted) {
                                for (ULONG p = 0; p < MAX_CONTACTS; p++) {
                                    if (!(nextPendMask & (1UL << p))) {
                                        nextPendMask |= (1UL << p);
                                        nextPendX[p] = candX[c];
                                        nextPendY[p] = candY[c];
                                        nextPendCnt[p] = holdoffBlocked ? 1U : newCnt;
                                        break;
                                    }
                                }
                            }
                        }
                        ctx->PendMask = nextPendMask;
                        RtlCopyMemory(ctx->PendX, nextPendX, sizeof(nextPendX));
                        RtlCopyMemory(ctx->PendY, nextPendY, sizeof(nextPendY));
                        RtlCopyMemory(ctx->PendCnt, nextPendCnt, sizeof(nextPendCnt));

                        // Conditional 1-frame grace lift hysteresis: hold only if local 3x3 diff is still >= 100
                        for (ULONG id = 0; id < MAX_CONTACTS; id++) {
                            ULONG bit = 1UL << id;
                            if (curMask & bit) {
                                ctx->MissCnt[id] = 0;
                            } else if (ctx->PrevActiveMask & bit) {
                                ULONG approxTx = ((ULONG)ctx->PrevX[id] * THP_TX_NUM) / HID_WIDTH;
                                ULONG approxRx = ((ULONG)ctx->PrevY[id] * THP_RX_NUM) / HID_HEIGHT;
                                if (approxTx >= THP_TX_NUM) approxTx = THP_TX_NUM - 1UL;
                                if (approxRx >= THP_RX_NUM) approxRx = THP_RX_NUM - 1UL;
                                LONG localMax = 0;
                                ULONG lt0 = (approxTx > 0) ? (approxTx - 1UL) : 0;
                                ULONG lt1 = (approxTx + 1UL < THP_TX_NUM) ? (approxTx + 1UL) : (THP_TX_NUM - 1UL);
                                ULONG lr0 = (approxRx > 0) ? (approxRx - 1UL) : 0;
                                ULONG lr1 = (approxRx + 1UL < THP_RX_NUM) ? (approxRx + 1UL) : (THP_RX_NUM - 1UL);
                                for (ULONG lt = lt0; lt <= lt1; lt++) {
                                    for (ULONG lr = lr0; lr <= lr1; lr++) {
                                        LONG ld = ctx->ThpDiff[lt * THP_RX_NUM + lr];
                                        if (ld > localMax) localMax = ld;
                                    }
                                }
                                ctx->MissCnt[id]++;
                                if (localMax >= 100 && ctx->MissCnt[id] < 2) {
                                    curMask |= bit;
                                    curX[id] = ctx->PrevX[id];
                                    curY[id] = ctx->PrevY[id];
                                }
                            } else {
                                ctx->MissCnt[id] = 0;
                            }
                        }

                        if (ctx->PrevActiveMask != 0 && curMask == 0) {
                            for (ULONG id = 0; id < MAX_CONTACTS; id++) {
                                if (ctx->PrevActiveMask & (1UL << id)) {
                                    ctx->LastLiftX = ctx->PrevX[id];
                                    ctx->LastLiftY = ctx->PrevY[id];
                                    break;
                                }
                            }
                            ctx->LiftHoldoff = 1;
                        }

                        hasTouchEvent = TRUE;
                        BOOLEAN frameQuiet = (candCnt == 0 && curMask == 0 && ctx->PrevActiveMask == 0 &&
                                              ctx->PendMask == 0 && bestVal < 120 && minVal > -160);
                        if (frameQuiet) {
                            ctx->ThpQuietCnt++;
                            if (ctx->ThpQuietCnt >= 20) {
                                ULONGLONG sumAvg = 0;
                                for (ULONG i = 0; i < THP_NODE_NUM; i++) {
                                    LONG cleanRaw = ctx->ThpBase[i] - ctx->ThpDiff[i];
                                    ctx->ThpBase[i] = (ctx->ThpBase[i] * 63 + cleanRaw + 32) >> 6;
                                    sumAvg += (ULONGLONG)(ctx->ThpBase[i] > 0 ? ctx->ThpBase[i] : 0);
                                }
                                ctx->DiagBaseAvg = (ULONG)(sumAvg / THP_NODE_NUM);
                            }
                        } else {
                            ctx->ThpQuietCnt = 0;
                        }

                        if (candCnt == 0 && curMask == 0 && ctx->PrevActiveMask == 0 &&
                            bestVal < 120 && minVal < -250) {
                            ctx->ThpNegCnt++;
                            if (ctx->ThpNegCnt >= 60) {
                                ULONGLONG sumAvg = 0;
                                for (ULONG i = 0; i < THP_NODE_NUM; i++) {
                                    if (ctx->ThpDiff[i] < -120) {
                                        LONG cleanRaw = ctx->ThpBase[i] - ctx->ThpDiff[i];
                                        ctx->ThpBase[i] = (ctx->ThpBase[i] * 15 + cleanRaw + 8) >> 4;
                                    }
                                    sumAvg += (ULONGLONG)(ctx->ThpBase[i] > 0 ? ctx->ThpBase[i] : 0);
                                }
                                ctx->DiagBaseAvg = (ULONG)(sumAvg / THP_NODE_NUM);
                            }
                        } else {
                            ctx->ThpNegCnt = 0;
                        }

                        ctx->ThpBgTick++;
                        BOOLEAN bgStep = ((ctx->ThpBgTick & 7UL) == 0UL);
                        ULONGLONG bgSumAvg = 0;
                        BOOLEAN baseUpdated = FALSE;
                        for (ULONG t = 0; t < THP_TX_NUM; t++) {
                            BOOLEAN edgeT = (t == 0 || t == THP_TX_NUM - 1);
                            for (ULONG r = 0; r < THP_RX_NUM; r++) {
                                ULONG idx = t * THP_RX_NUM + r;
                                LONG d = ctx->ThpDiff[idx];
                                BOOLEAN isEdgeNode = (edgeT || r == 0 || r == THP_RX_NUM - 1);

                                if (d >= 90 || d <= -120) {
                                    if (ctx->ThpStuckCnt[idx] < 4000U) {
                                        ctx->ThpStuckCnt[idx] = (USHORT)(ctx->ThpStuckCnt[idx] + 2U);
                                    }
                                } else if (ctx->ThpStuckCnt[idx] > 0U) {
                                    ctx->ThpStuckCnt[idx]--;
                                }

                                USHORT stuckLimit = isEdgeNode ? 500U : 1600U;
                                if (ctx->ThpStuckCnt[idx] >= stuckLimit) {
                                    LONG cleanRaw = ctx->ThpBase[idx] - d;
                                    ctx->ThpBase[idx] = (ctx->ThpBase[idx] * 7 + cleanRaw + 4) >> 3;
                                    baseUpdated = TRUE;
                                    if (d > -40 && d < 40) {
                                        ctx->ThpStuckCnt[idx] = 0U;
                                    }
                                } else if (bgStep && ctx->ThpStuckCnt[idx] == 0U && d > -100 && d < 100) {
                                    LONG cleanRaw = ctx->ThpBase[idx] - d;
                                    ctx->ThpBase[idx] = (ctx->ThpBase[idx] * 63 + cleanRaw + 32) >> 6;
                                    baseUpdated = TRUE;
                                }
                                bgSumAvg += (ULONGLONG)(ctx->ThpBase[idx] > 0 ? ctx->ThpBase[idx] : 0);
                            }
                        }
                        if (baseUpdated) {
                            ctx->DiagBaseAvg = (ULONG)(bgSumAvg / THP_NODE_NUM);
                        }
                    }
                }
            }
        }
        if (qpf.QuadPart > 0) {
            LARGE_INTEGER now = KeQueryPerformanceCounter(NULL);
            LONGLONG elapsed = now.QuadPart - winStart.QuadPart;
            if (elapsed >= qpf.QuadPart * 2LL) {
                ctx->DiagPollHz = (ULONG)((winFrames * (ULONGLONG)qpf.QuadPart) / (ULONGLONG)elapsed);
                ctx->DiagFrameUs = (winFrames > 0)
                    ? (ULONG)((winReadTicks * 1000000ULL) / ((ULONGLONG)qpf.QuadPart * winFrames))
                    : 0UL;
                statPollHz = ctx->DiagPollHz;
                statFrameUs = ctx->DiagFrameUs;
                statDmaOk = ctx->DiagDmaOk;
                statDmaUs = ctx->DiagDmaUs;
                statFifoRdUs = ctx->DiagFifoRdUs;
                statFifoWrUs = ctx->DiagFifoWrUs;
                statFifoTimeout = ctx->DiagFifoTimeout;
                statFramesOk = ctx->DiagFramesOk;
                statTears = ctx->DiagTears;
                statBaseAvg = ctx->DiagBaseAvg;
                writeStats = TRUE;
                winStart = now;
                winFrames = 0;
                winReadTicks = 0;
            }
        }
        WdfWaitLockRelease(ctx->SpiLock);

        if (writeStats) {
            WDFKEY hKey = NULL;
            if (NT_SUCCESS(WdfDeviceOpenRegistryKey(ctx->WdfDevice, PLUGPLAY_REGKEY_DRIVER, KEY_SET_VALUE, WDF_NO_OBJECT_ATTRIBUTES, &hKey))) {
                DECLARE_CONST_UNICODE_STRING(uHz,   L"DiagPollHz");
                DECLARE_CONST_UNICODE_STRING(uUs,   L"DiagFrameUs");
                DECLARE_CONST_UNICODE_STRING(uDma,  L"DiagDmaOk");
                DECLARE_CONST_UNICODE_STRING(uDmaU, L"DiagDmaUs");
                DECLARE_CONST_UNICODE_STRING(uRdU,  L"DiagFifoRdUs");
                DECLARE_CONST_UNICODE_STRING(uWrU,  L"DiagFifoWrUs");
                DECLARE_CONST_UNICODE_STRING(uFTo,  L"DiagFifoTimeout");
                DECLARE_CONST_UNICODE_STRING(uFok,  L"DiagFramesOk");
                DECLARE_CONST_UNICODE_STRING(uTear, L"DiagTears");
                DECLARE_CONST_UNICODE_STRING(uBAvg, L"DiagBaseAvg");
                WdfRegistryAssignULong(hKey, &uHz,   statPollHz);
                WdfRegistryAssignULong(hKey, &uUs,   statFrameUs);
                WdfRegistryAssignULong(hKey, &uDma,  statDmaOk);
                WdfRegistryAssignULong(hKey, &uDmaU, statDmaUs);
                WdfRegistryAssignULong(hKey, &uRdU,  statFifoRdUs);
                WdfRegistryAssignULong(hKey, &uWrU,  statFifoWrUs);
                WdfRegistryAssignULong(hKey, &uFTo,  statFifoTimeout);
                WdfRegistryAssignULong(hKey, &uFok,  statFramesOk);
                WdfRegistryAssignULong(hKey, &uTear, statTears);
                WdfRegistryAssignULong(hKey, &uBAvg, statBaseAvg);
                WdfRegistryClose(hKey);
            }
        }

        if (hasTouchEvent || ctx->PrevActiveMask != 0) {
            ULONG emitMask = curMask | ctx->PrevActiveMask;
            if (emitMask != 0) {
                TOUCH_CONTACT outContacts[MAX_CONTACTS];
                UCHAR outCount = 0;
                for (UCHAR id = 0; id < MAX_CONTACTS; id++) {
                    ULONG bit = 1UL << id;
                    if (curMask & bit) {
                        outContacts[outCount].Flags = 0x03; // TipSwitch + InRange
                        outContacts[outCount].ContactId = id;
                        outContacts[outCount].X = curX[id];
                        outContacts[outCount].Y = curY[id];
                        ctx->PrevX[id] = curX[id];
                        ctx->PrevY[id] = curY[id];
                        outCount++;
                    } else if ((ctx->PrevActiveMask & bit) && hasTouchEvent) {
                        outContacts[outCount].Flags = 0x00; // Finger lifted
                        outContacts[outCount].ContactId = id;
                        outContacts[outCount].X = ctx->PrevX[id];
                        outContacts[outCount].Y = ctx->PrevY[id];
                        outCount++;
                    }
                }
                if (outCount > 0) {
                    SubmitTouchReport(ctx, outContacts, outCount);
                }
            }
            if (hasTouchEvent) {
                ctx->PrevActiveMask = curMask;
            }
        }

        if (curMask != 0 || ctx->PrevActiveMask != 0 || ctx->PendMask != 0) {
            idleTicks = 0;
        } else if (idleTicks < 500) {
            idleTicks++;
        }
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID TouchEvtVhfGetFeature(
    _In_ PVOID VhfClientContext,
    _In_ VHFOPERATIONHANDLE VhfOperationHandle,
    _In_opt_ PVOID VhfOperationContext,
    _In_ PHID_XFER_PACKET HidTransferPacket
) {
    UNREFERENCED_PARAMETER(VhfClientContext);
    UNREFERENCED_PARAMETER(VhfOperationContext);

    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    if (HidTransferPacket->reportId == 2 && HidTransferPacket->reportBufferLen >= 2) {
        HidTransferPacket->reportBuffer[0] = 2;
        HidTransferPacket->reportBuffer[1] = MAX_CONTACTS;
        status = STATUS_SUCCESS;
    } else if (HidTransferPacket->reportId == 3 && HidTransferPacket->reportBufferLen >= 257) {
        HidTransferPacket->reportBuffer[0] = 3;
        RtlCopyMemory(HidTransferPacket->reportBuffer + 1, g_ThqaCertBlob, 256);
        status = STATUS_SUCCESS;
    }
    VhfAsyncOperationComplete(VhfOperationHandle, status);
}

static NTSTATUS TouchEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    PTOUCH_DEVICE_CONTEXT ctx = GetTouchContext(Device);
    UNREFERENCED_PARAMETER(ResourcesRaw);

    ULONG memIdx = 0;
    ULONG count = WdfCmResourceListGetCount(ResourcesTranslated);
    for (ULONG i = 0; i < count; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR desc = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (desc->Type == CmResourceTypeMemory) {
            PVOID mapped = MmMapIoSpaceEx(desc->u.Memory.Start, desc->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
            if (mapped) {
                if (memIdx == 0) {
                    ctx->Spi1Base = (PUCHAR)mapped;
                    ctx->Spi1Len = desc->u.Memory.Length;
                } else if (memIdx == 1) {
                    ctx->PeriCfgBase = (PUCHAR)mapped;
                    ctx->PeriCfgLen = desc->u.Memory.Length;
                } else if (memIdx == 2) {
                    ctx->GpioBase = (PUCHAR)mapped;
                    ctx->GpioLen = desc->u.Memory.Length;
                } else {
                    MmUnmapIoSpace(mapped, desc->u.Memory.Length);
                }
                memIdx++;
            }
        }
    }

    {
        PHYSICAL_ADDRESS spmiPa;
        spmiPa.QuadPart = MT6899_SPMI_BASE_PA;
        ctx->SpmiBase = (PUCHAR)MmMapIoSpaceEx(spmiPa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
        if (ctx->SpmiBase) {
            ctx->SpmiLen = 0x1000;
        }
    }

    {
        PHYSICAL_ADDRESS lowAddr, highAddr, boundAddr;
        lowAddr.QuadPart = 0;
        highAddr.QuadPart = 0xFFFFFFFFULL;
        boundAddr.QuadPart = 0;
        ctx->DmaBuf = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(
            SPI_DMA_BUF_SIZE,
            lowAddr,
            highAddr,
            boundAddr,
            MmNonCached
        );
        if (ctx->DmaBuf) {
            RtlZeroMemory(ctx->DmaBuf, SPI_DMA_BUF_SIZE);
            ctx->DmaPa = MmGetPhysicalAddress(ctx->DmaBuf);
        }
    }

    WdfWaitLockAcquire(ctx->SpiLock, NULL);
    MtkSpiInitHw(ctx);
    TouchProbeIc(ctx);
    WdfWaitLockRelease(ctx->SpiLock);

    {
        WDFKEY hKey = NULL;
        if (NT_SUCCESS(WdfDeviceOpenRegistryKey(Device, PLUGPLAY_REGKEY_DRIVER, KEY_SET_VALUE, WDF_NO_OBJECT_ATTRIBUTES, &hKey))) {
            DECLARE_CONST_UNICODE_STRING(uChip, L"DiagChip");
            DECLARE_CONST_UNICODE_STRING(uAddr, L"DiagTouchAddr");
            DECLARE_CONST_UNICODE_STRING(uC900, L"DiagC900");
            DECLARE_CONST_UNICODE_STRING(uFts,  L"DiagFtsId");
            DECLARE_CONST_UNICODE_STRING(uVtpV, L"DiagVtpVs");
            DECLARE_CONST_UNICODE_STRING(uVtpE, L"DiagVtpEn");
            DECLARE_CONST_UNICODE_STRING(uSmc,  L"DiagSmc");
            DECLARE_CONST_UNICODE_STRING(uPer,  L"DiagPerCg");
            DECLARE_CONST_UNICODE_STRING(uTop,  L"DiagTopCk");
            DECLARE_CONST_UNICODE_STRING(uPid,  L"DiagPid");
            DECLARE_CONST_UNICODE_STRING(uCmd,  L"DiagCmdAddr");
            DECLARE_CONST_UNICODE_STRING(uA90,  L"DiagAck90");
            DECLARE_CONST_UNICODE_STRING(uA91,  L"DiagAck91");
            DECLARE_CONST_UNICODE_STRING(uIcL,  L"DiagIcLen");
            DECLARE_CONST_UNICODE_STRING(uPPid, L"DiagPatchPid");
            DECLARE_CONST_UNICODE_STRING(uFrm,  L"DiagFrameAddr");
            DECLARE_CONST_UNICODE_STRING(uMoff, L"DiagMatOff");
            DECLARE_CONST_UNICODE_STRING(uFHdr, L"DiagFrameHdr");
            DECLARE_CONST_UNICODE_STRING(uBAvg, L"DiagBaseAvg");
            DECLARE_CONST_UNICODE_STRING(uDma,  L"DiagDmaOk");
            DECLARE_CONST_UNICODE_STRING(uA9D,  L"DiagAck9D");
            DECLARE_CONST_UNICODE_STRING(uA9F,  L"DiagAck9F");
            DECLARE_CONST_UNICODE_STRING(uAC1,  L"DiagAckC1");
            WdfRegistryAssignULong(hKey, &uChip, (ULONG)ctx->IcType);
            WdfRegistryAssignULong(hKey, &uAddr, ctx->TouchDataAddr);
            WdfRegistryAssignULong(hKey, &uC900, ctx->DiagC900);
            WdfRegistryAssignULong(hKey, &uFts,  ctx->DiagFtsId);
            WdfRegistryAssignULong(hKey, &uVtpV, ctx->DiagVtpVs);
            WdfRegistryAssignULong(hKey, &uVtpE, ctx->DiagVtpEn);
            WdfRegistryAssignULong(hKey, &uSmc,  ctx->DiagSmc);
            WdfRegistryAssignULong(hKey, &uPer,  ctx->DiagPerCg);
            WdfRegistryAssignULong(hKey, &uTop,  ctx->DiagTopCk);
            WdfRegistryAssignULong(hKey, &uPid,  ctx->DiagPid);
            WdfRegistryAssignULong(hKey, &uCmd,  ctx->DiagCmdAddr);
            WdfRegistryAssignULong(hKey, &uA90,  ctx->DiagAck90);
            WdfRegistryAssignULong(hKey, &uA91,  ctx->DiagAck91);
            WdfRegistryAssignULong(hKey, &uIcL,  ctx->DiagIcLen);
            WdfRegistryAssignULong(hKey, &uPPid, ctx->DiagPatchPid);
            WdfRegistryAssignULong(hKey, &uFrm,  ctx->DiagFrameAddr);
            WdfRegistryAssignULong(hKey, &uMoff, ctx->DiagMatOff);
            WdfRegistryAssignULong(hKey, &uFHdr, ctx->DiagFrameHdr);
            WdfRegistryAssignULong(hKey, &uBAvg, ctx->DiagBaseAvg);
            WdfRegistryAssignULong(hKey, &uDma,  ctx->DiagDmaOk);
            WdfRegistryAssignULong(hKey, &uA9D,  ctx->DiagAck9D);
            WdfRegistryAssignULong(hKey, &uA9F,  ctx->DiagAck9F);
            WdfRegistryAssignULong(hKey, &uAC1,  ctx->DiagAckC1);
            WdfRegistryClose(hKey);
        }
    }

    VHF_CONFIG vhfConfig;
    VHF_CONFIG_INIT(
        &vhfConfig,
        WdfDeviceWdmGetDeviceObject(Device),
        (USHORT)sizeof(g_TouchHidReportDesc),
        (PUCHAR)g_TouchHidReportDesc
    );
    vhfConfig.VhfClientContext = ctx;
    vhfConfig.EvtVhfAsyncOperationGetFeature = TouchEvtVhfGetFeature;
    vhfConfig.VendorID = 0x27C6;   // Goodix VID
    vhfConfig.ProductID = 0x9916;  // GT9916
    vhfConfig.VersionNumber = 0x0100;

    NTSTATUS status = VhfCreate(&vhfConfig, &ctx->VhfHandle);
    if (!NT_SUCCESS(status)) {
        return status;
    }
    status = VhfStart(ctx->VhfHandle);
    if (!NT_SUCCESS(status)) {
        VhfDelete(ctx->VhfHandle, TRUE);
        ctx->VhfHandle = NULL;
        return status;
    }

    ExSetTimerResolution(5000, TRUE);

    HANDLE hThread = NULL;
    status = PsCreateSystemThread(&hThread, THREAD_ALL_ACCESS, NULL, NULL, NULL, TouchPollWorker, ctx);
    if (NT_SUCCESS(status)) {
        ObReferenceObjectByHandle(hThread, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, (PVOID *)&ctx->PollThread, NULL);
        ZwClose(hThread);
    }

    return STATUS_SUCCESS;
}

static NTSTATUS TouchEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    PTOUCH_DEVICE_CONTEXT ctx = GetTouchContext(Device);
    UNREFERENCED_PARAMETER(ResourcesTranslated);

    KeSetEvent(&ctx->StopEvent, IO_NO_INCREMENT, FALSE);
    if (ctx->PollThread) {
        KeWaitForSingleObject(ctx->PollThread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(ctx->PollThread);
        ctx->PollThread = NULL;
    }

    if (ctx->DmaBuf) {
        MmFreeContiguousMemorySpecifyCache(ctx->DmaBuf, SPI_DMA_BUF_SIZE, MmNonCached);
        ctx->DmaBuf = NULL;
    }

    ExSetTimerResolution(0, FALSE);

    if (ctx->VhfHandle) {
        VhfDelete(ctx->VhfHandle, TRUE);
        ctx->VhfHandle = NULL;
    }

    if (ctx->Spi1Base)    { MmUnmapIoSpace(ctx->Spi1Base,    ctx->Spi1Len);    ctx->Spi1Base = NULL; }
    if (ctx->PeriCfgBase) { MmUnmapIoSpace(ctx->PeriCfgBase, ctx->PeriCfgLen); ctx->PeriCfgBase = NULL; }
    if (ctx->GpioBase)    { MmUnmapIoSpace(ctx->GpioBase,    ctx->GpioLen);    ctx->GpioBase = NULL; }
    if (ctx->SpmiBase)    { MmUnmapIoSpace(ctx->SpmiBase,    ctx->SpmiLen);    ctx->SpmiBase = NULL; }
    return STATUS_SUCCESS;
}

static NTSTATUS TouchEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit
) {
    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS pnpCallbacks;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCallbacks);
    pnpCallbacks.EvtDevicePrepareHardware = TouchEvtPrepareHardware;
    pnpCallbacks.EvtDeviceReleaseHardware = TouchEvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCallbacks);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, TOUCH_DEVICE_CONTEXT);

    WDFDEVICE device;
    NTSTATUS status = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    PTOUCH_DEVICE_CONTEXT ctx = GetTouchContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;
    ctx->TouchDataAddr = BRL_DEFAULT_TOUCH_ADDR;
    ctx->CmdAddr = 0x00010174UL;
    ctx->FrameAddr = BRL_DEFAULT_FRAME_ADDR;
    ctx->MatOff = THP_DEFAULT_MAT_OFF;
    KeInitializeEvent(&ctx->StopEvent, NotificationEvent, FALSE);

    status = WdfWaitLockCreate(WDF_NO_OBJECT_ATTRIBUTES, &ctx->SpiLock);
    return status;
}

NTSTATUS DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath
) {
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, TouchEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
