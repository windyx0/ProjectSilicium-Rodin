#include <ntddk.h>
#include <stdarg.h>
#include <ntstrsafe.h>
#include <wdf.h>
#include <vhf.h>
#include "mt6899_hw.h"

#define MT6899_SENS_TAG 'snSM'

// Verified from fdt.dts, scp.ko, sensorhub.ko, mtk-mbox.ko, mtk_rpmsg_mbox.ko:
// _CRS Mem0 = SCP_CFGREG (0x1CB24000, 0x1000)
// _CRS Mem1 = SCP_MBOX0..4 (0x1CBFB000, 0x5000): MBOX1 is at +0x1000
#define SCP_SRAM_PHYS           0x1C400000ULL
#define SCP_SRAM_MAP_LEN        0x1000UL
#define SCP_CLKREG_PHYS         0x1CB21000ULL
#define SCP_CLKREG_LEN          0x1000UL
#define VLP_CKSYS_PHYS          0x1C013000ULL
#define VLP_CKSYS_LEN           0x1000UL
#define VLP_CLK_CFG_UPD         0x04UL
#define VLP_CLK_CFG_0           0x10UL
#define VLP_CLK_CFG_0_CLR       0x18UL
#define VLPCFG_BUS_PHYS         0x1C00C000ULL
#define VLPCFG_BUS_LEN          0x1000UL
#define VLPCFG_RES0             0x92CUL
#define VLPCFG_RES1             0x930UL

#define INFRACFG_AO_PHYS        0x10001000ULL
#define INFRACFG_AO_MAP_LEN     0x1000UL
#define INFRA_SCP_AWAKE_STA     0xB10UL
#define INFRA_SCP_AWAKE_SET     0xB14UL
#define INFRA_SCP_AWAKE_CLR     0xB18UL

// mblock-33-reserve-memory-scp_share (0x8F000000) + secure_dump (0x498000) + id1 (0xCA700)
#define SCP_SENS_SHM_MAP_PHYS   0x8F562000ULL
#define SCP_SENS_SHM_MAP_LEN    0x101000UL
#define SCP_SENS_SHM_PHYS       0x8F562700UL
#define SCP_SENS_SHM_OFF        0x700UL
#define SCP_SENS_SHM_SIZE       0x100000UL
#define SCP_SENS_RING_ITEMS     2048UL

#define SCP_SMC_RESOURCE_REQ         0xC2000232ULL
#define SCP_DVFS_OP_RES_REQ          1ULL
#define SCP_DVFS_OP_ULPOSC2_ON       2ULL
#define SCP_DVFS_OP_ULPOSC2_OFF      3ULL
#define SCP_DVFS_OP_ULPOSC_CALI_DONE 5ULL
#define SCP_SMC_CTRL                 0xC2000528ULL
#define SCP_SMC_OP_DUMP_START        0ULL
#define SCP_SMC_OP_DUMP_POLL         1ULL
#define SCP_SMC_OP_RESET_ASSERT      2ULL
#define SCP_SMC_OP_RESET_REL         3ULL
#define SCP_SMC_OP_FULL_RST_L2       4ULL
#define SCP_SMC_OP_FULL_RST_DRAM     5ULL
#define SCP_SMC_OP_WDT_RESET         6ULL
#define SCP_SMC_OP_HALT_SET          7ULL
#define SCP_SMC_OP_WDT_CLR           8ULL
#define SCP_SMC_OP_CLR_SPM           9ULL
#define SCP_SMC_OP_AWAKE_START       10ULL
#define SCP_SMC_OP_AWAKE_DONE        11ULL
#define SCP_SMC_OP_PREP_RESET        12ULL
#define SCP_SMC_OP_NOTIFY_READY      13ULL
#define SCP_SMC_OP_AWAKE_CTRL        14ULL

#define SCP_CFGREG_CORE0_PHYS    0x1CB30000ULL
#define SCP_CFGREG_CORE0_LEN     0x1000UL
#define SCP_CFGREG_AP_PHYS       0x1CB54000ULL
#define SCP_CFGREG_AP_LEN        0x1000UL
#define SCP_CFGREG_AP_CLR_SPM    0x18UL
#define SCP_CORE0_RSTN           0x00UL
#define SCP_CORE0_RSTN_CLR       0x04UL
#define SCP_CORE0_WDT_IRQ        0x30UL
#define SCP_CORE0_HALT_STA       0x54UL
#define SCP_CORE0_SLEEP_STA      0x70UL
#define SCP_CORE0_PC             0x80UL
#define SCP_CORE0_LR             0x84UL
#define SCP_CORE0_SP             0x88UL
#define SCP_CORE0_PC_LATCH       0xD0UL
#define SCP_CORE0_H1_PC          0x160UL
#define SCP_CORE0_H1_PC_LATCH    0x170UL

#define MBOX1_DATA_BASE         0x1000UL
#define MBOX1_SET_OFF           0x1100UL
#define MBOX1_CLR_OFF           0x110CUL

#define MBOX1_CTRL_TX_OFF       0x1018UL
#define MBOX1_CTRL_TX_BIT       (1UL << 3)
#define MBOX1_NOTIFY_TX_OFF     0x1058UL
#define MBOX1_NOTIFY_TX_BIT     (1UL << 11)
#define MBOX1_SCP_READY_RX_OFF  0x1078UL
#define MBOX1_SCP_READY_RX_BIT  (1UL << 15)
#define MBOX1_CTRL_ACK_OFF      0x1090UL
#define MBOX1_CTRL_ACK_BIT      (1UL << 18)
#define MBOX1_NOTIFY_RX_OFF     0x1098UL
#define MBOX1_NOTIFY_RX_BIT     (1UL << 19)

#define MBOX2_SET_OFF           0x2100UL
#define MBOX2_CLR_OFF           0x210CUL
#define MBOX2_DVFS_TX_OFF       0x2008UL
#define MBOX2_DVFS_TX_BIT       (1UL << 1)
#define MBOX2_DVFS_ACK_OFF      0x2080UL
#define MBOX2_DVFS_ACK_BIT      (1UL << 16)

#define SHUB_SENSOR_ACCEL       1
#define SHUB_SENSOR_LIGHT       5
#define SHUB_CMD_DISABLE        0
#define SHUB_CMD_ENABLE_BATCH   1
#define SHUB_CMD_SHM_CFG        11
#define SHUB_NOTIFY_DATA        0
#define SHUB_NOTIFY_READY       4
#define SHUB_ACTION_DATA        0

// 1-based Named Array selector indices (hid.dll treats 0 as unset)
#define SENS_CONN_INTEGRATED    1
#define SENS_CONN_ATTACHED      2
#define SENS_CONN_EXTERNAL      3

#define SENS_RPT_NO_EVENTS      1
#define SENS_RPT_ALL_EVENTS     2
#define SENS_RPT_THRESHOLD      3
#define SENS_RPT_WAKE_NO        4
#define SENS_RPT_WAKE_ALL       5
#define SENS_RPT_WAKE_THRESHOLD 6

#define SENS_PWR_UNDEFINED      1
#define SENS_PWR_D0_FULL        2
#define SENS_PWR_D1_LOW         3
#define SENS_PWR_D2_STANDBY     4
#define SENS_PWR_D3_SLEEP       5
#define SENS_PWR_D4_OFF         6

#define SENS_STATE_UNDEFINED    1
#define SENS_STATE_READY        2
#define SENS_STATE_NOT_AVAIL    3
#define SENS_STATE_NO_DATA      4
#define SENS_STATE_INIT         5
#define SENS_STATE_DENIED       6
#define SENS_STATE_ERROR        7

#define SENS_EVT_UNKNOWN        1
#define SENS_EVT_STATE_CHANGED  2
#define SENS_EVT_PROP_CHANGED   3
#define SENS_EVT_DATA_UPDATED   4
#define SENS_EVT_POLL_RESPONSE  5
#define SENS_EVT_CHANGE_SENS    6

#define IOCTL_MT6899_SENS_GET_ALL CTL_CODE(FILE_DEVICE_UNKNOWN, 0x860, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _SENS_TELEMETRY {
    BOOLEAN ScpReady;
    SHORT   AccelMg[3];     // Report ID 1 (milli-G)
    SHORT   GyroMdps[3];    // Report ID 2
    SHORT   MagMgauss[3];   // Report ID 3
    ULONG   AlsLux;         // Report ID 4
    UCHAR   ProximityNear;  // Report ID 5
    UCHAR   Reserved[3];
    ULONG   SampleSeq;
} SENS_TELEMETRY, *PSENS_TELEMETRY;

// Dallas/Maxim CRC-8 lookup table from sensorhub.ko (.rodata.cst32)
static const UCHAR g_TinyCrc8Tbl[32] = {
    0x00, 0x5E, 0xBC, 0xE2, 0x61, 0x3F, 0xDD, 0x83,
    0xC2, 0x9C, 0x7E, 0x20, 0xA3, 0xFD, 0x1F, 0x41,
    0x00, 0x9D, 0x23, 0xBE, 0x46, 0xDB, 0x65, 0xF8,
    0x8C, 0x11, 0xAF, 0x32, 0xCA, 0x57, 0xE9, 0x74
};

static UCHAR TinyCrc8(_In_reads_bytes_(Len) const UCHAR *Buf, _In_ ULONG Len) {
    UCHAR crc = 0;
    for (ULONG i = 0; i < Len; i++) {
        crc ^= Buf[i];
        crc = (UCHAR)(g_TinyCrc8Tbl[crc & 0x0FU] ^ g_TinyCrc8Tbl[16U + ((crc >> 4) & 0x0FU)]);
    }
    return crc;
}

#pragma pack(push, 1)
typedef struct _SHUB_NOTIFY {
    UCHAR Seq;
    UCHAR SensorType;
    UCHAR Command;
    UCHAR Length;
    UCHAR Crc8;
    UCHAR Pad[3];
    ULONG Value[5];
} SHUB_NOTIFY;

typedef struct _SHUB_CTRL {
    UCHAR Seq;
    UCHAR SensorType;
    UCHAR Command;
    UCHAR Length;
    UCHAR Crc8;
    UCHAR Pad[3];
    UCHAR Data[56];
} SHUB_CTRL;

typedef struct _SHUB_ACK {
    UCHAR Seq;
    UCHAR SensorType;
    UCHAR Command;
    CHAR  RetVal;
    UCHAR Crc8;
    UCHAR Pad[3];
} SHUB_ACK;

typedef struct _SHUB_SHM_HDR {
    volatile ULONG Rpos;
    volatile ULONG Wpos;
    volatile ULONG BufSize;
    volatile ULONG ItemSize;
} SHUB_SHM_HDR;

typedef struct _SHUB_SHM_UNIT {
    UCHAR    SensorType;
    UCHAR    Action;
    UCHAR    Accuracy;
    UCHAR    Rsv;
    LONGLONG Timestamp;
    LONG     Value[6];
} SHUB_SHM_UNIT;

typedef struct _SENS_FEATURE_RPT {
    UCHAR  ReportId;
    UCHAR  ConnectionType;
    UCHAR  ReportingState;
    UCHAR  PowerState;
    UCHAR  SensorState;
    ULONG  ReportIntervalMs;
    ULONG  MinReportIntervalMs;
    USHORT ChangeSensitivity;
    SHORT  MaxAccel;
    SHORT  MinAccel;
} SENS_FEATURE_RPT;

typedef struct _SENS_ACCEL_INPUT_RPT {
    UCHAR ReportId;
    UCHAR SensorState;
    UCHAR EventType;
    SHORT X;
    SHORT Y;
    SHORT Z;
} SENS_ACCEL_INPUT_RPT;

typedef struct _SENS_ALS_FEATURE_RPT {
    UCHAR  ReportId;             // 2
    UCHAR  ConnectionType;       // 1..3 (1 = PC Integrated)
    UCHAR  ReportingState;       // 1..6
    UCHAR  PowerState;           // 1..6
    UCHAR  SensorState;          // 1..7
    ULONG  ReportIntervalMs;
    ULONG  MinReportIntervalMs;
    USHORT ChangeSensitivityPct; // UnitExp -2 (0.01% units, 0..10000 = 0..100.00%)
    ULONG  MaxLux;               // 0..100000 lux
    ULONG  MinLux;               // 0..100000 lux
} SENS_ALS_FEATURE_RPT;

typedef struct _SENS_ALS_INPUT_RPT {
    UCHAR ReportId;              // 2
    UCHAR SensorState;           // 1..7
    UCHAR EventType;             // 1..6
    ULONG IlluminanceLux;        // 0..100000 lux
} SENS_ALS_INPUT_RPT;
#pragma pack(pop)

C_ASSERT(sizeof(SHUB_NOTIFY) == 28);
C_ASSERT(sizeof(SHUB_CTRL) == 64);
C_ASSERT(sizeof(SHUB_ACK) == 8);
C_ASSERT(sizeof(SHUB_SHM_HDR) == 16);
C_ASSERT(sizeof(SHUB_SHM_UNIT) == 36);
C_ASSERT(sizeof(SENS_FEATURE_RPT) == 19);
C_ASSERT(sizeof(SENS_ACCEL_INPUT_RPT) == 9);
C_ASSERT(sizeof(SENS_ALS_FEATURE_RPT) == 23);
C_ASSERT(sizeof(SENS_ALS_INPUT_RPT) == 7);

// Windows HID Sensors Collection Descriptor (Usage Page 0x20 -> SensorsHid.dll)
// Single Integrated 3D Accelerometer (Report ID 1) with 1-based Named Array
// Collections required by hid.dll / SensorsHid.dll for Windows 11 Auto-Rotation.
static const UCHAR g_SensHidReportDesc[] = {
    0x05, 0x20,             // Usage Page (Sensors)
    0x09, 0x73,             // Usage (Motion: Accelerometer 3D)
    0xA1, 0x01,             // Collection (Application)
      0x85, 0x01,           //   Report ID (1)

      // --- Feature Report (19 bytes incl. Report ID) ---
      0x0A, 0x09, 0x03,     //   Usage (Property: Sensor Connection Type)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x30, 0x08,   //     Usage (Connection Type: PC Integrated) -> 1
        0x0A, 0x31, 0x08,   //     Usage (Connection Type: PC Attached)   -> 2
        0x0A, 0x32, 0x08,   //     Usage (Connection Type: PC External)   -> 3
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x03,         //     Logical Maximum (3)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0xB1, 0x00,         //     Feature (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x0A, 0x16, 0x03,     //   Usage (Property: Reporting State)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x40, 0x08,   //     Usage (Reporting State: Report No Events)         -> 1
        0x0A, 0x41, 0x08,   //     Usage (Reporting State: Report All Events)        -> 2
        0x0A, 0x42, 0x08,   //     Usage (Reporting State: Report Threshold Events)  -> 3
        0x0A, 0x43, 0x08,   //     Usage (Reporting State: Wake On No Events)        -> 4
        0x0A, 0x44, 0x08,   //     Usage (Reporting State: Wake On All Events)       -> 5
        0x0A, 0x45, 0x08,   //     Usage (Reporting State: Wake On Threshold Events) -> 6
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x06,         //     Logical Maximum (6)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0xB1, 0x00,         //     Feature (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x0A, 0x19, 0x03,     //   Usage (Property: Power State)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x50, 0x08,   //     Usage (Power State: Undefined)            -> 1
        0x0A, 0x51, 0x08,   //     Usage (Power State: D0 Full Power)        -> 2
        0x0A, 0x52, 0x08,   //     Usage (Power State: D1 Low Power)         -> 3
        0x0A, 0x53, 0x08,   //     Usage (Power State: D2 Standby With Wake) -> 4
        0x0A, 0x54, 0x08,   //     Usage (Power State: D3 Sleep With Wake)   -> 5
        0x0A, 0x55, 0x08,   //     Usage (Power State: D4 Power Off)         -> 6
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x06,         //     Logical Maximum (6)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0xB1, 0x00,         //     Feature (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x0A, 0x01, 0x02,     //   Usage (Data Field: Sensor State)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x00, 0x08,   //     Usage (Sensor State: Undefined)     -> 1
        0x0A, 0x01, 0x08,   //     Usage (Sensor State: Ready)         -> 2
        0x0A, 0x02, 0x08,   //     Usage (Sensor State: Not Available) -> 3
        0x0A, 0x03, 0x08,   //     Usage (Sensor State: No Data)       -> 4
        0x0A, 0x04, 0x08,   //     Usage (Sensor State: Initializing)  -> 5
        0x0A, 0x05, 0x08,   //     Usage (Sensor State: Access Denied) -> 6
        0x0A, 0x06, 0x08,   //     Usage (Sensor State: Error)         -> 7
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x07,         //     Logical Maximum (7)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0xB1, 0x00,         //     Feature (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x55, 0x00,           //   Unit Exponent (0)
      0x0A, 0x0E, 0x03,     //   Usage (Property: Report Interval)
      0x15, 0x00,           //   Logical Minimum (0)
      0x27, 0xFF, 0xFF, 0xFF, 0x7F, // Logical Maximum (2147483647)
      0x75, 0x20,           //   Report Size (32)
      0x95, 0x01,           //   Report Count (1)
      0xB1, 0x02,           //   Feature (Data, Var, Abs)

      0x55, 0x00,           //   Unit Exponent (0)
      0x0A, 0x04, 0x03,     //   Usage (Property: Minimum Report Interval)
      0x15, 0x00,           //   Logical Minimum (0)
      0x27, 0xFF, 0xFF, 0xFF, 0x7F, // Logical Maximum (2147483647)
      0x75, 0x20,           //   Report Size (32)
      0x95, 0x01,           //   Report Count (1)
      0xB1, 0x02,           //   Feature (Data, Var, Abs)

      0x0A, 0x52, 0x14,     //   Usage (Change Sensitivity Absolute | Acceleration)
      0x15, 0x00,           //   Logical Minimum (0)
      0x27, 0xFF, 0xFF, 0x00, 0x00, // Logical Maximum (65535)
      0x55, 0x0D,           //   Unit Exponent (-3 -> milli-G)
      0x75, 0x10,           //   Report Size (16)
      0x95, 0x01,           //   Report Count (1)
      0xB1, 0x02,           //   Feature (Data, Var, Abs)

      0x0A, 0x52, 0x24,     //   Usage (Maximum | Acceleration)
      0x16, 0x01, 0x80,     //   Logical Minimum (-32767)
      0x26, 0xFF, 0x7F,     //   Logical Maximum (+32767)
      0x55, 0x0D,           //   Unit Exponent (-3 -> milli-G)
      0x75, 0x10,           //   Report Size (16)
      0x95, 0x01,           //   Report Count (1)
      0xB1, 0x02,           //   Feature (Data, Var, Abs)

      0x0A, 0x52, 0x34,     //   Usage (Minimum | Acceleration)
      0x16, 0x01, 0x80,     //   Logical Minimum (-32767)
      0x26, 0xFF, 0x7F,     //   Logical Maximum (+32767)
      0x55, 0x0D,           //   Unit Exponent (-3 -> milli-G)
      0x75, 0x10,           //   Report Size (16)
      0x95, 0x01,           //   Report Count (1)
      0xB1, 0x02,           //   Feature (Data, Var, Abs)

      // --- Input Report (9 bytes incl. Report ID) ---
      0x55, 0x00,           //   Unit Exponent (0)
      0x0A, 0x01, 0x02,     //   Usage (Data Field: Sensor State)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x00, 0x08,   //     Usage (Sensor State: Undefined)     -> 1
        0x0A, 0x01, 0x08,   //     Usage (Sensor State: Ready)         -> 2
        0x0A, 0x02, 0x08,   //     Usage (Sensor State: Not Available) -> 3
        0x0A, 0x03, 0x08,   //     Usage (Sensor State: No Data)       -> 4
        0x0A, 0x04, 0x08,   //     Usage (Sensor State: Initializing)  -> 5
        0x0A, 0x05, 0x08,   //     Usage (Sensor State: Access Denied) -> 6
        0x0A, 0x06, 0x08,   //     Usage (Sensor State: Error)         -> 7
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x07,         //     Logical Maximum (7)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0x81, 0x00,         //     Input (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x0A, 0x02, 0x02,     //   Usage (Data Field: Event Type)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x10, 0x08,   //     Usage (Event Type: Unknown)            -> 1
        0x0A, 0x11, 0x08,   //     Usage (Event Type: State Changed)      -> 2
        0x0A, 0x12, 0x08,   //     Usage (Event Type: Property Changed)   -> 3
        0x0A, 0x13, 0x08,   //     Usage (Event Type: Data Updated)       -> 4
        0x0A, 0x14, 0x08,   //     Usage (Event Type: Poll Response)      -> 5
        0x0A, 0x15, 0x08,   //     Usage (Event Type: Change Sensitivity) -> 6
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x06,         //     Logical Maximum (6)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0x81, 0x00,         //     Input (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x0A, 0x53, 0x04,     //   Usage (Data Field: Acceleration Axis X)
      0x0A, 0x54, 0x04,     //   Usage (Data Field: Acceleration Axis Y)
      0x0A, 0x55, 0x04,     //   Usage (Data Field: Acceleration Axis Z)
      0x16, 0x01, 0x80,     //   Logical Minimum (-32767)
      0x26, 0xFF, 0x7F,     //   Logical Maximum (+32767)
      0x55, 0x0D,           //   Unit Exponent (-3 -> milli-G)
      0x75, 0x10,           //   Report Size (16)
      0x95, 0x03,           //   Report Count (3)
      0x81, 0x02,           //   Input (Data, Var, Abs)

    0xC0,                   // End Collection (Application)

    // --- Collection 2: Integrated Ambient Light Sensor (Report ID 2) ---
    0x05, 0x20,             // Usage Page (Sensors)
    0x55, 0x00,             // Unit Exponent (0)
    0x09, 0x41,             // Usage (Light: Ambient Light)
    0xA1, 0x01,             // Collection (Application)
      0x85, 0x02,           //   Report ID (2)

      // --- Feature Report (23 bytes incl. Report ID) ---
      0x0A, 0x09, 0x03,     //   Usage (Property: Sensor Connection Type)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x30, 0x08,   //     Usage (Connection Type: PC Integrated) -> 1
        0x0A, 0x31, 0x08,   //     Usage (Connection Type: PC Attached)   -> 2
        0x0A, 0x32, 0x08,   //     Usage (Connection Type: PC External)   -> 3
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x03,         //     Logical Maximum (3)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0xB1, 0x00,         //     Feature (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x0A, 0x16, 0x03,     //   Usage (Property: Reporting State)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x40, 0x08,   //     Usage (Reporting State: Report No Events)         -> 1
        0x0A, 0x41, 0x08,   //     Usage (Reporting State: Report All Events)        -> 2
        0x0A, 0x42, 0x08,   //     Usage (Reporting State: Report Threshold Events)  -> 3
        0x0A, 0x43, 0x08,   //     Usage (Reporting State: Wake On No Events)        -> 4
        0x0A, 0x44, 0x08,   //     Usage (Reporting State: Wake On All Events)       -> 5
        0x0A, 0x45, 0x08,   //     Usage (Reporting State: Wake On Threshold Events) -> 6
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x06,         //     Logical Maximum (6)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0xB1, 0x00,         //     Feature (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x0A, 0x19, 0x03,     //   Usage (Property: Power State)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x50, 0x08,   //     Usage (Power State: Undefined)            -> 1
        0x0A, 0x51, 0x08,   //     Usage (Power State: D0 Full Power)        -> 2
        0x0A, 0x52, 0x08,   //     Usage (Power State: D1 Low Power)         -> 3
        0x0A, 0x53, 0x08,   //     Usage (Power State: D2 Standby With Wake) -> 4
        0x0A, 0x54, 0x08,   //     Usage (Power State: D3 Sleep With Wake)   -> 5
        0x0A, 0x55, 0x08,   //     Usage (Power State: D4 Power Off)         -> 6
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x06,         //     Logical Maximum (6)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0xB1, 0x00,         //     Feature (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x0A, 0x01, 0x02,     //   Usage (Data Field: Sensor State)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x00, 0x08,   //     Usage (Sensor State: Undefined)     -> 1
        0x0A, 0x01, 0x08,   //     Usage (Sensor State: Ready)         -> 2
        0x0A, 0x02, 0x08,   //     Usage (Sensor State: Not Available) -> 3
        0x0A, 0x03, 0x08,   //     Usage (Sensor State: No Data)       -> 4
        0x0A, 0x04, 0x08,   //     Usage (Sensor State: Initializing)  -> 5
        0x0A, 0x05, 0x08,   //     Usage (Sensor State: Access Denied) -> 6
        0x0A, 0x06, 0x08,   //     Usage (Sensor State: Error)         -> 7
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x07,         //     Logical Maximum (7)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0xB1, 0x00,         //     Feature (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x55, 0x00,           //   Unit Exponent (0)
      0x0A, 0x0E, 0x03,     //   Usage (Property: Report Interval)
      0x15, 0x00,           //   Logical Minimum (0)
      0x27, 0xFF, 0xFF, 0xFF, 0x7F, // Logical Maximum (2147483647)
      0x75, 0x20,           //   Report Size (32)
      0x95, 0x01,           //   Report Count (1)
      0xB1, 0x02,           //   Feature (Data, Var, Abs)

      0x55, 0x00,           //   Unit Exponent (0)
      0x0A, 0x04, 0x03,     //   Usage (Property: Minimum Report Interval)
      0x15, 0x00,           //   Logical Minimum (0)
      0x27, 0xFF, 0xFF, 0xFF, 0x7F, // Logical Maximum (2147483647)
      0x75, 0x20,           //   Report Size (32)
      0x95, 0x01,           //   Report Count (1)
      0xB1, 0x02,           //   Feature (Data, Var, Abs)

      0x0A, 0xD1, 0xE4,     //   Usage (Change Sensitivity Relative Pct | Illuminance)
      0x15, 0x00,           //   Logical Minimum (0)
      0x26, 0x10, 0x27,     //   Logical Maximum (10000 = 100.00%)
      0x55, 0x0E,           //   Unit Exponent (-2 -> 0.01%)
      0x75, 0x10,           //   Report Size (16)
      0x95, 0x01,           //   Report Count (1)
      0xB1, 0x02,           //   Feature (Data, Var, Abs)

      0x55, 0x00,           //   Unit Exponent (0)
      0x0A, 0xD1, 0x24,     //   Usage (Maximum | Illuminance)
      0x15, 0x00,           //   Logical Minimum (0)
      0x27, 0xA0, 0x86, 0x01, 0x00, // Logical Maximum (100000)
      0x75, 0x20,           //   Report Size (32)
      0x95, 0x01,           //   Report Count (1)
      0xB1, 0x02,           //   Feature (Data, Var, Abs)

      0x0A, 0xD1, 0x34,     //   Usage (Minimum | Illuminance)
      0x15, 0x00,           //   Logical Minimum (0)
      0x27, 0xA0, 0x86, 0x01, 0x00, // Logical Maximum (100000)
      0x75, 0x20,           //   Report Size (32)
      0x95, 0x01,           //   Report Count (1)
      0xB1, 0x02,           //   Feature (Data, Var, Abs)

      // --- Input Report (7 bytes incl. Report ID) ---
      0x55, 0x00,           //   Unit Exponent (0)
      0x0A, 0x01, 0x02,     //   Usage (Data Field: Sensor State)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x00, 0x08,   //     Usage (Sensor State: Undefined)     -> 1
        0x0A, 0x01, 0x08,   //     Usage (Sensor State: Ready)         -> 2
        0x0A, 0x02, 0x08,   //     Usage (Sensor State: Not Available) -> 3
        0x0A, 0x03, 0x08,   //     Usage (Sensor State: No Data)       -> 4
        0x0A, 0x04, 0x08,   //     Usage (Sensor State: Initializing)  -> 5
        0x0A, 0x05, 0x08,   //     Usage (Sensor State: Access Denied) -> 6
        0x0A, 0x06, 0x08,   //     Usage (Sensor State: Error)         -> 7
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x07,         //     Logical Maximum (7)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0x81, 0x00,         //     Input (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x0A, 0x02, 0x02,     //   Usage (Data Field: Event Type)
      0xA1, 0x02,           //   Collection (Logical)
        0x0A, 0x10, 0x08,   //     Usage (Event Type: Unknown)            -> 1
        0x0A, 0x11, 0x08,   //     Usage (Event Type: State Changed)      -> 2
        0x0A, 0x12, 0x08,   //     Usage (Event Type: Property Changed)   -> 3
        0x0A, 0x13, 0x08,   //     Usage (Event Type: Data Updated)       -> 4
        0x0A, 0x14, 0x08,   //     Usage (Event Type: Poll Response)      -> 5
        0x0A, 0x15, 0x08,   //     Usage (Event Type: Change Sensitivity) -> 6
        0x15, 0x01,         //     Logical Minimum (1)
        0x25, 0x06,         //     Logical Maximum (6)
        0x75, 0x08,         //     Report Size (8)
        0x95, 0x01,         //     Report Count (1)
        0x81, 0x00,         //     Input (Data, Array, Abs)
      0xC0,                 //   End Collection

      0x0A, 0xD1, 0x04,     //   Usage (Data Field: Light Illuminance)
      0x15, 0x00,           //   Logical Minimum (0)
      0x27, 0xA0, 0x86, 0x01, 0x00, // Logical Maximum (100000)
      0x55, 0x00,           //   Unit Exponent (0 -> Lux)
      0x75, 0x20,           //   Report Size (32)
      0x95, 0x01,           //   Report Count (1)
      0x81, 0x02,           //   Input (Data, Var, Abs)

    0xC0                    // End Collection (Application)
};

typedef struct _SENS_DEVICE_CONTEXT {
    WDFDEVICE        WdfDevice;
    VHFHANDLE        VhfHandle;
    WDFSPINLOCK      DataSpinLock;

    volatile UCHAR*  ScpCfgBase;
    ULONG            ScpCfgLen;
    volatile UCHAR*  ScpCore0Base;
    ULONG            ScpCore0Len;
    volatile UCHAR*  ScpCfgApBase;
    ULONG            ScpCfgApLen;
    volatile UCHAR*  ScpMboxBase;
    ULONG            ScpMboxLen;
    volatile UCHAR*  ScpSramBase;
    ULONG            ScpSramLen;
    volatile UCHAR*  InfracfgBase;
    ULONG            InfracfgLen;
    volatile UCHAR*  VlpCksysBase;
    ULONG            VlpCksysLen;
    volatile UCHAR*  VlpCfgBusBase;
    ULONG            VlpCfgBusLen;
    volatile UCHAR*  ShmMapBase;
    ULONG            ShmMapLen;
    volatile UCHAR*  ShmBase;

    ULONG            OtherMboxLogCnt;
    ULONG            LogInfoSramOff;

    KEVENT           StopEvent;
    PKTHREAD         WorkerThread;

    UCHAR            CommSeq;
    BOOLEAN          ShubOnline;
    BOOLEAN          DvfsSynced;

    ULONG            DiagVhfSt;
    ULONG            DiagScpSram0;
    ULONG            DiagCfg0;
    ULONG            DiagSmcReq;
    ULONG            DiagSmcRst;
    ULONG            DiagReadyOk;
    ULONG            DiagShmAck;
    ULONG            DiagEnAck;
    ULONG            DiagAlsEnAck;
    ULONG            DiagPktCnt;
    ULONG            DiagAlsCnt;
    ULONG            DiagRawX;
    ULONG            DiagRawY;
    ULONG            DiagRawZ;
    ULONG            DiagWinX;
    ULONG            DiagWinY;
    ULONG            DiagWinZ;
    ULONG            DiagAlsLux;
    ULONG            DiagFeatGet;
    ULONG            DiagFeatSet;
    ULONG            DiagInputPoll;
    ULONG            DiagRptSubmit;
    ULONG            DiagAlsRptSubmit;
    ULONG            DiagStallCnt;
    ULONG            DiagRecoverCnt;
    ULONG            DiagShmRpos;
    ULONG            DiagShmWpos;
    ULONG            DiagShmBufSz;
    BOOLEAN          ForceAccelSubmit;
    BOOLEAN          ForceAlsSubmit;

    SENS_FEATURE_RPT     Feature;
    SENS_ALS_FEATURE_RPT AlsFeature;
    SENS_TELEMETRY       Telemetry;
} SENS_DEVICE_CONTEXT, *PSENS_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(SENS_DEVICE_CONTEXT, GetSensContext);

static VOID SensLog(_In_z_ const char *Fmt, ...) {
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;
    char buf[512];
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
    RtlInitUnicodeString(&path, L"\\SystemRoot\\mt6899sens.log");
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

static VOID SensWriteDiagReg(_In_ PSENS_DEVICE_CONTEXT Ctx) {
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || !Ctx || !Ctx->WdfDevice) return;
    WDFKEY hKey = NULL;
    if (!NT_SUCCESS(WdfDeviceOpenRegistryKey(Ctx->WdfDevice, PLUGPLAY_REGKEY_DRIVER, KEY_SET_VALUE, WDF_NO_OBJECT_ATTRIBUTES, &hKey))) {
        return;
    }

    DECLARE_CONST_UNICODE_STRING(uVhf,  L"DiagVhfSt");
    DECLARE_CONST_UNICODE_STRING(uSrm,  L"DiagScpSram0");
    DECLARE_CONST_UNICODE_STRING(uCfg,  L"DiagCfg0");
    DECLARE_CONST_UNICODE_STRING(uReq,  L"DiagSmcReq");
    DECLARE_CONST_UNICODE_STRING(uRst,  L"DiagSmcRst");
    DECLARE_CONST_UNICODE_STRING(uRdy,  L"DiagReadyOk");
    DECLARE_CONST_UNICODE_STRING(uShm,  L"DiagShmAck");
    DECLARE_CONST_UNICODE_STRING(uEn,   L"DiagEnAck");
    DECLARE_CONST_UNICODE_STRING(uAEn,  L"DiagAlsEnAck");
    DECLARE_CONST_UNICODE_STRING(uPkt,  L"DiagPktCnt");
    DECLARE_CONST_UNICODE_STRING(uACnt, L"DiagAlsCnt");
    DECLARE_CONST_UNICODE_STRING(uRx,   L"DiagRawX");
    DECLARE_CONST_UNICODE_STRING(uRy,   L"DiagRawY");
    DECLARE_CONST_UNICODE_STRING(uRz,   L"DiagRawZ");
    DECLARE_CONST_UNICODE_STRING(uWx,   L"DiagWinX");
    DECLARE_CONST_UNICODE_STRING(uWy,   L"DiagWinY");
    DECLARE_CONST_UNICODE_STRING(uWz,   L"DiagWinZ");
    DECLARE_CONST_UNICODE_STRING(uLux,  L"DiagAlsLux");
    DECLARE_CONST_UNICODE_STRING(uFg,   L"DiagFeatGet");
    DECLARE_CONST_UNICODE_STRING(uFs,   L"DiagFeatSet");
    DECLARE_CONST_UNICODE_STRING(uSub,  L"DiagRptSubmit");
    DECLARE_CONST_UNICODE_STRING(uASub, L"DiagAlsRptSubmit");
    DECLARE_CONST_UNICODE_STRING(uStl,  L"DiagStallCnt");
    DECLARE_CONST_UNICODE_STRING(uRec,  L"DiagRecoverCnt");
    DECLARE_CONST_UNICODE_STRING(uRpos, L"DiagShmRpos");
    DECLARE_CONST_UNICODE_STRING(uWpos, L"DiagShmWpos");
    DECLARE_CONST_UNICODE_STRING(uBSz,  L"DiagShmBufSz");

    WdfRegistryAssignULong(hKey, &uVhf, Ctx->DiagVhfSt);
    WdfRegistryAssignULong(hKey, &uSrm, Ctx->DiagScpSram0);
    WdfRegistryAssignULong(hKey, &uCfg, Ctx->DiagCfg0);
    WdfRegistryAssignULong(hKey, &uReq, Ctx->DiagSmcReq);
    WdfRegistryAssignULong(hKey, &uRst, Ctx->DiagSmcRst);
    WdfRegistryAssignULong(hKey, &uRdy, Ctx->DiagReadyOk);
    WdfRegistryAssignULong(hKey, &uShm, Ctx->DiagShmAck);
    WdfRegistryAssignULong(hKey, &uEn,  Ctx->DiagEnAck);
    WdfRegistryAssignULong(hKey, &uAEn, Ctx->DiagAlsEnAck);
    WdfRegistryAssignULong(hKey, &uPkt, Ctx->DiagPktCnt);
    WdfRegistryAssignULong(hKey, &uACnt,Ctx->DiagAlsCnt);
    WdfRegistryAssignULong(hKey, &uRx,  Ctx->DiagRawX);
    WdfRegistryAssignULong(hKey, &uRy,  Ctx->DiagRawY);
    WdfRegistryAssignULong(hKey, &uRz,  Ctx->DiagRawZ);
    WdfRegistryAssignULong(hKey, &uWx,  Ctx->DiagWinX);
    WdfRegistryAssignULong(hKey, &uWy,  Ctx->DiagWinY);
    WdfRegistryAssignULong(hKey, &uWz,  Ctx->DiagWinZ);
    WdfRegistryAssignULong(hKey, &uLux, Ctx->DiagAlsLux);
    WdfRegistryAssignULong(hKey, &uFg,  Ctx->DiagFeatGet);
    WdfRegistryAssignULong(hKey, &uFs,  Ctx->DiagFeatSet);
    WdfRegistryAssignULong(hKey, &uSub, Ctx->DiagRptSubmit);
    WdfRegistryAssignULong(hKey, &uASub,Ctx->DiagAlsRptSubmit);
    WdfRegistryAssignULong(hKey, &uStl, Ctx->DiagStallCnt);
    WdfRegistryAssignULong(hKey, &uRec, Ctx->DiagRecoverCnt);
    WdfRegistryAssignULong(hKey, &uRpos,Ctx->DiagShmRpos);
    WdfRegistryAssignULong(hKey, &uWpos,Ctx->DiagShmWpos);
    WdfRegistryAssignULong(hKey, &uBSz, Ctx->DiagShmBufSz);

    WdfRegistryClose(hKey);
}

static __inline LONGLONG Abs64(_In_ LONGLONG V) {
    return (V < 0) ? -V : V;
}

static BOOLEAN Mbox1Send(
    _In_ PSENS_DEVICE_CONTEXT Ctx,
    _In_ ULONG DataOff,
    _In_ ULONG Bit,
    _In_reads_(WordCount) const ULONG *Words,
    _In_ ULONG WordCount
) {
    if (!Ctx->ScpMboxBase || !Words || WordCount == 0) return FALSE;
    for (ULONG i = 0; i < 50; i++) {
        if ((MtkRegRead32(Ctx->ScpMboxBase, MBOX1_SET_OFF) & Bit) == 0) {
            for (ULONG w = 0; w < WordCount; w++) {
                MtkRegWrite32(Ctx->ScpMboxBase, DataOff + (w * 4UL), Words[w]);
            }
            __asm__ __volatile__("dsb sy" ::: "memory");
            MtkRegWrite32(Ctx->ScpMboxBase, MBOX1_SET_OFF, Bit);
            return TRUE;
        }
        MtkDelayMs(1);
    }
    return FALSE;
}

static BOOLEAN Mbox1TryRecv(
    _In_ PSENS_DEVICE_CONTEXT Ctx,
    _In_ ULONG DataOff,
    _In_ ULONG Bit,
    _Out_writes_(WordCount) ULONG *OutWords,
    _In_ ULONG WordCount
) {
    if (!Ctx->ScpMboxBase || !OutWords || WordCount == 0) return FALSE;
    ULONG clr = MtkRegRead32(Ctx->ScpMboxBase, MBOX1_CLR_OFF);
    if (clr == 0xFFFFFFFFUL || (clr & Bit) == 0) {
        return FALSE;
    }
    for (ULONG w = 0; w < WordCount; w++) {
        OutWords[w] = MtkRegRead32(Ctx->ScpMboxBase, DataOff + (w * 4UL));
    }
    __asm__ __volatile__("dsb sy" ::: "memory");
    MtkRegWrite32(Ctx->ScpMboxBase, MBOX1_CLR_OFF, Bit);
    return TRUE;
}

static BOOLEAN ScpAwakeLock(_In_ PSENS_DEVICE_CONTEXT Ctx, _Out_opt_ ULONG *OutSta) {
    if (OutSta) *OutSta = 0;
    if (!Ctx->InfracfgBase) return FALSE;

    (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_AWAKE_START, 0, 0);
    MtkRegWrite32(Ctx->InfracfgBase, INFRA_SCP_AWAKE_SET, 0xA1UL);
    __asm__ __volatile__("dsb sy" ::: "memory");

    ULONG sta = 0;
    BOOLEAN acked = FALSE;
    for (ULONG i = 0; i < 500; i++) {
        sta = MtkRegRead32(Ctx->InfracfgBase, INFRA_SCP_AWAKE_SET);
        if ((sta & 0xA0UL) == 0xA0UL && (sta & 0x01UL) == 0UL) {
            acked = TRUE;
            break;
        }
        MtkDelayUs(100);
    }
    if (OutSta) *OutSta = sta;

    MtkRegWrite32(Ctx->InfracfgBase, INFRA_SCP_AWAKE_CLR, 0xA1UL);
    __asm__ __volatile__("dsb sy" ::: "memory");

    if (acked) {
        (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_AWAKE_CTRL, 1, 0);
    } else {
        (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_AWAKE_CTRL, 2, 0);
    }
    (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_AWAKE_DONE, 0, 0);
    return acked;
}

static BOOLEAN ScpAwakeUnlock(_In_ PSENS_DEVICE_CONTEXT Ctx, _Out_opt_ ULONG *OutSta) {
    if (OutSta) *OutSta = 0;
    if (!Ctx->InfracfgBase) return FALSE;

    (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_AWAKE_START, 0, 0);
    MtkRegWrite32(Ctx->InfracfgBase, INFRA_SCP_AWAKE_SET, 0xA2UL);
    __asm__ __volatile__("dsb sy" ::: "memory");

    ULONG sta = 0;
    BOOLEAN acked = FALSE;
    for (ULONG i = 0; i < 500; i++) {
        sta = MtkRegRead32(Ctx->InfracfgBase, INFRA_SCP_AWAKE_SET);
        if ((sta & 0xA0UL) == 0xA0UL && (sta & 0x02UL) == 0UL) {
            acked = TRUE;
            break;
        }
        MtkDelayUs(100);
    }
    if (OutSta) *OutSta = sta;

    MtkRegWrite32(Ctx->InfracfgBase, INFRA_SCP_AWAKE_CLR, 0xA2UL);
    __asm__ __volatile__("dsb sy" ::: "memory");

    if (acked) {
        (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_AWAKE_CTRL, 0, 0);
    } else {
        (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_AWAKE_CTRL, 2, 0);
    }
    (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_AWAKE_DONE, 0, 0);
    return acked;
}

static VOID ScpDrainOtherMboxes(_In_ PSENS_DEVICE_CONTEXT Ctx, _In_ BOOLEAN ClearAllMbox1) {
    if (!Ctx->ScpMboxBase) return;
    ULONG mbox1Keep = MBOX1_SCP_READY_RX_BIT | MBOX1_CTRL_ACK_BIT | MBOX1_NOTIFY_RX_BIT;
    for (ULONG mbox = 0; mbox < 5; mbox++) {
        ULONG clrOff = (mbox * 0x1000UL) + 0x10CUL;
        if (clrOff + 4UL > Ctx->ScpMboxLen) continue;
        ULONG clr = MtkRegRead32(Ctx->ScpMboxBase, clrOff);
        if (clr == 0UL || clr == 0xFFFFFFFFUL) continue;
        if (mbox == 1 && !ClearAllMbox1) {
            clr &= ~mbox1Keep;
        }
        if (clr == 0UL) continue;
        MtkRegWrite32(Ctx->ScpMboxBase, clrOff, clr);
        if (Ctx->OtherMboxLogCnt < 8UL) {
            Ctx->OtherMboxLogCnt++;
            SensLog("DrainMbox mbox=%u clr=0x%08X", mbox, clr);
        }
    }
}

static VOID ScpEnsureClk26MAndUlposc2(_In_ PSENS_DEVICE_CONTEXT Ctx, _In_ BOOLEAN LogRegs) {
    ULONG vlp0Pre = Ctx->VlpCksysBase  ? MtkRegRead32(Ctx->VlpCksysBase, VLP_CLK_CFG_0) : 0UL;
    ULONG res0    = Ctx->VlpCfgBusBase ? MtkRegRead32(Ctx->VlpCfgBusBase, VLPCFG_RES0) : 0UL;
    ULONG res1    = Ctx->VlpCfgBusBase ? MtkRegRead32(Ctx->VlpCfgBusBase, VLPCFG_RES1) : 0UL;
    ULONG cfgAp18 = Ctx->ScpCfgApBase  ? MtkRegRead32(Ctx->ScpCfgApBase, SCP_CFGREG_AP_CLR_SPM) : 0UL;

    ULONG rReq = (ULONG)MtkSmcCall(SCP_SMC_RESOURCE_REQ, SCP_DVFS_OP_RES_REQ, 1, 0);
    ULONG rU2  = (ULONG)MtkSmcCall(SCP_SMC_RESOURCE_REQ, SCP_DVFS_OP_ULPOSC2_ON, 0, 0);

    if (Ctx->VlpCksysBase) {
        // vlp_scp_sel: clr PDN bit 7 + mux bits [3:0] -> 0 (tck_26m_mx9_ck), then trigger update bit 0
        MtkRegWrite32(Ctx->VlpCksysBase, VLP_CLK_CFG_0_CLR, 0x0000008FUL);
        __asm__ __volatile__("dsb sy" ::: "memory");
        MtkRegWrite32(Ctx->VlpCksysBase, VLP_CLK_CFG_UPD, 0x00000001UL);
        __asm__ __volatile__("dsb sy" ::: "memory");
    }
    MtkDelayMs(2);

    ULONG vlp0Post = Ctx->VlpCksysBase ? MtkRegRead32(Ctx->VlpCksysBase, VLP_CLK_CFG_0) : 0UL;
    if (LogRegs) {
        SensLog("ScpClkPrep vlp0=%08X->%08X bus=(%08X,%08X) ap18=%08X smc(req=%X u2=%X)",
            vlp0Pre, vlp0Post, res0, res1, cfgAp18, rReq, rU2);
    }
}

static BOOLEAN ScpSendDvfsIpi(
    _In_ PSENS_DEVICE_CONTEXT Ctx,
    _In_ ULONG W0,
    _In_ ULONG W1,
    _Out_opt_ ULONG *OutAck
) {
    if (OutAck) *OutAck = 0UL;
    if (!Ctx->ScpMboxBase) return FALSE;

    // Clear stale ACK if pending
    ULONG clr = MtkRegRead32(Ctx->ScpMboxBase, MBOX2_CLR_OFF);
    if (clr != 0xFFFFFFFFUL && (clr & MBOX2_DVFS_ACK_BIT) != 0UL) {
        MtkRegWrite32(Ctx->ScpMboxBase, MBOX2_CLR_OFF, MBOX2_DVFS_ACK_BIT);
    }

    BOOLEAN sent = FALSE;
    for (ULONG i = 0; i < 50; i++) {
        if ((MtkRegRead32(Ctx->ScpMboxBase, MBOX2_SET_OFF) & MBOX2_DVFS_TX_BIT) == 0UL) {
            MtkRegWrite32(Ctx->ScpMboxBase, MBOX2_DVFS_TX_OFF, W0);
            MtkRegWrite32(Ctx->ScpMboxBase, MBOX2_DVFS_TX_OFF + 4UL, W1);
            __asm__ __volatile__("dsb sy" ::: "memory");
            MtkRegWrite32(Ctx->ScpMboxBase, MBOX2_SET_OFF, MBOX2_DVFS_TX_BIT);
            sent = TRUE;
            break;
        }
        MtkDelayMs(1);
    }
    if (!sent) return FALSE;

    for (ULONG t = 0; t < 100; t++) {
        clr = MtkRegRead32(Ctx->ScpMboxBase, MBOX2_CLR_OFF);
        if (clr != 0xFFFFFFFFUL && (clr & MBOX2_DVFS_ACK_BIT) != 0UL) {
            ULONG ack = MtkRegRead32(Ctx->ScpMboxBase, MBOX2_DVFS_ACK_OFF);
            __asm__ __volatile__("dsb sy" ::: "memory");
            MtkRegWrite32(Ctx->ScpMboxBase, MBOX2_CLR_OFF, MBOX2_DVFS_ACK_BIT);
            if (OutAck) *OutAck = ack;
            return TRUE;
        }
        MtkDelayMs(1);
    }
    return FALSE;
}

static VOID ScpPostBootDvfsInit(_In_ PSENS_DEVICE_CONTEXT Ctx) {
    if (Ctx->ScpCfgApBase) {
        MtkRegWrite32(Ctx->ScpCfgApBase, SCP_CFGREG_AP_CLR_SPM, 0xFFUL);
        __asm__ __volatile__("dsb sy" ::: "memory");
    }
    (VOID)MtkSmcCall(SCP_SMC_RESOURCE_REQ, SCP_DVFS_OP_ULPOSC_CALI_DONE, 0, 0);

    ULONG c0 = ScpSendDvfsIpi(Ctx, 7UL, (0x0139UL << 16) | 300UL, NULL) ? 1UL : 0UL;
    ULONG c1 = ScpSendDvfsIpi(Ctx, 7UL, (0x0137UL << 16) | 500UL, NULL) ? 1UL : 0UL;
    ULONG c2 = ScpSendDvfsIpi(Ctx, 7UL, (0x0136UL << 16) | 800UL, NULL) ? 1UL : 0UL;
    ULONG slpOff = ScpSendDvfsIpi(Ctx, 0UL, 0UL, NULL) ? 1UL : 0UL;
    ULONG flag = 0xFFFFFFFFUL;
    ULONG getOk = ScpSendDvfsIpi(Ctx, 4UL, 0UL, &flag) ? 1UL : 0UL;
    Ctx->DvfsSynced = TRUE;
    SensLog("DvfsInit cali=%u%u%u slpOff=%u get=%u(flag=%u)", c0, c1, c2, slpOff, getOk, flag);
}

static BOOLEAN ScpDrainPlatformReady(_In_ PSENS_DEVICE_CONTEXT Ctx) {
    ULONG words[6];
    if (!Mbox1TryRecv(Ctx, MBOX1_SCP_READY_RX_OFF, MBOX1_SCP_READY_RX_BIT, words, 6)) {
        return FALSE;
    }
    if (words[0] == 0x4C4F4701UL && words[1] < 0x240000UL) {
        Ctx->LogInfoSramOff = words[1];
    }
    SensLog("SCP platform ready w0=0x%08X w1=0x%08X", words[0], words[1]);
    if (!Ctx->DvfsSynced) {
        ScpPostBootDvfsInit(Ctx);
    }
    (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_NOTIFY_READY, 0, 0);
    return TRUE;
}

static BOOLEAN ShubSendNotify(
    _In_ PSENS_DEVICE_CONTEXT Ctx,
    _In_ UCHAR SensorType,
    _In_ UCHAR Command,
    _In_reads_bytes_opt_(PayloadLen) const VOID *Payload,
    _In_ ULONG PayloadLen
) {
    if (PayloadLen > sizeof(((SHUB_NOTIFY*)0)->Value)) return FALSE;
    SHUB_NOTIFY pkt;
    RtlZeroMemory(&pkt, sizeof(pkt));
    pkt.Seq = Ctx->CommSeq;
    pkt.SensorType = SensorType;
    pkt.Command = Command;
    pkt.Length = (UCHAR)PayloadLen;
    if (Payload && PayloadLen > 0) {
        RtlCopyMemory(pkt.Value, Payload, PayloadLen);
    }
    pkt.Crc8 = TinyCrc8((const UCHAR *)&pkt, 4);
    BOOLEAN ok = Mbox1Send(Ctx, MBOX1_NOTIFY_TX_OFF, MBOX1_NOTIFY_TX_BIT, (const ULONG *)&pkt, sizeof(pkt) / 4UL);
    if (ok) {
        Ctx->CommSeq++;
    }
    return ok;
}

static BOOLEAN ShubSendCtrlWaitAck(
    _In_ PSENS_DEVICE_CONTEXT Ctx,
    _In_ UCHAR SensorType,
    _In_ UCHAR Command,
    _In_reads_bytes_opt_(PayloadLen) const VOID *Payload,
    _In_ ULONG PayloadLen,
    _Out_ CHAR *OutRetVal
) {
    *OutRetVal = -1;
    if (PayloadLen > sizeof(((SHUB_CTRL*)0)->Data)) return FALSE;

    // Clear stale ACK if pending
    ULONG staleAck[2];
    (VOID)Mbox1TryRecv(Ctx, MBOX1_CTRL_ACK_OFF, MBOX1_CTRL_ACK_BIT, staleAck, 2);

    SHUB_CTRL pkt;
    RtlZeroMemory(&pkt, sizeof(pkt));
    pkt.Seq = Ctx->CommSeq;
    pkt.SensorType = SensorType;
    pkt.Command = Command;
    pkt.Length = (UCHAR)PayloadLen;
    if (Payload && PayloadLen > 0) {
        RtlCopyMemory(pkt.Data, Payload, PayloadLen);
    }
    pkt.Crc8 = TinyCrc8((const UCHAR *)&pkt, 4);

    ULONG awakeSta = 0;
    BOOLEAN awakeLocked = ScpAwakeLock(Ctx, &awakeSta);

    ULONG setBefore = MtkRegRead32(Ctx->ScpMboxBase, MBOX1_SET_OFF);
    ULONG totalBytes = (8UL + PayloadLen + 3UL) & ~3UL;
    BOOLEAN sent = Mbox1Send(Ctx, MBOX1_CTRL_TX_OFF, MBOX1_CTRL_TX_BIT, (const ULONG *)&pkt, totalBytes / 4UL);
    if (sent) {
        Ctx->CommSeq++;
    }
    ULONG setAfter = MtkRegRead32(Ctx->ScpMboxBase, MBOX1_SET_OFF);

    if (!sent) {
        ULONG clrAfter = MtkRegRead32(Ctx->ScpMboxBase, MBOX1_CLR_OFF);
        SensLog("CtrlFail cmd=%u st=%u seq=%u sent=%u ackGot=%u ret=%d set=%08X->%08X clr=%08X awake=%08X",
            Command, SensorType, pkt.Seq, 0U, 0U, (int)*OutRetVal, setBefore, setAfter, clrAfter, awakeSta);
        if (awakeLocked) (VOID)ScpAwakeUnlock(Ctx, NULL);
        return FALSE;
    }

    BOOLEAN ackGot = FALSE;
    for (ULONG t = 0; t < 250; t++) {
        SHUB_ACK ack;
        if (Mbox1TryRecv(Ctx, MBOX1_CTRL_ACK_OFF, MBOX1_CTRL_ACK_BIT, (ULONG *)&ack, 2)) {
            UCHAR crc = TinyCrc8((const UCHAR *)&ack, 4);
            if (crc == ack.Crc8 && ack.Command == Command && ack.SensorType == SensorType) {
                if (ack.Seq != pkt.Seq) {
                    SensLog("Ack seq diff seq=%u/%u st=%u cmd=%u ret=%d",
                        ack.Seq, pkt.Seq, ack.SensorType, ack.Command, (int)ack.RetVal);
                }
                *OutRetVal = ack.RetVal;
                ackGot = TRUE;
                if (awakeLocked) (VOID)ScpAwakeUnlock(Ctx, NULL);
                return (ack.RetVal == 0);
            }
            SensLog("Ack mismatch seq=%u/%u st=%u/%u cmd=%u/%u ret=%d crc=%u/%u",
                ack.Seq, pkt.Seq, ack.SensorType, SensorType, ack.Command, Command, (int)ack.RetVal, ack.Crc8, crc);
        }
        MtkDelayMs(2);
    }
    setAfter = MtkRegRead32(Ctx->ScpMboxBase, MBOX1_SET_OFF);
    ULONG clrAfter = MtkRegRead32(Ctx->ScpMboxBase, MBOX1_CLR_OFF);
    SensLog("CtrlFail cmd=%u st=%u seq=%u sent=%u ackGot=%u ret=%d set=%08X->%08X clr=%08X awake=%08X",
        Command, SensorType, pkt.Seq, sent ? 1U : 0U, ackGot ? 1U : 0U, (int)*OutRetVal, setBefore, setAfter, clrAfter, awakeSta);
    if (awakeLocked) (VOID)ScpAwakeUnlock(Ctx, NULL);
    return FALSE;
}

static VOID ShubZeroAndInitShm(_In_ PSENS_DEVICE_CONTEXT Ctx) {
    if (!Ctx->ShmBase) return;
    ULONG bufSize = SCP_SENS_RING_ITEMS * 36UL;
    ULONG zeroWords = (16UL + bufSize) / 4UL;
    for (ULONG i = 0; i < zeroWords; i++) {
        MtkRegWrite32(Ctx->ShmBase, i * 4UL, 0);
    }
    MtkRegWrite32(Ctx->ShmBase, 0x00UL, 0);          // Rpos
    MtkRegWrite32(Ctx->ShmBase, 0x04UL, 0);          // Wpos
    MtkRegWrite32(Ctx->ShmBase, 0x08UL, bufSize);    // BufSize
    MtkRegWrite32(Ctx->ShmBase, 0x0CUL, 36UL);       // ItemSize
    Ctx->DiagShmRpos = 0;
    Ctx->DiagShmWpos = 0;
    Ctx->DiagShmBufSz = bufSize;
    __asm__ __volatile__("dsb sy" ::: "memory");
}

static BOOLEAN ShubConfigureAndEnableSensors(_In_ PSENS_DEVICE_CONTEXT Ctx) {
    ShubZeroAndInitShm(Ctx);

    UCHAR shmCfgPayload[36];
    RtlZeroMemory(shmCfgPayload, sizeof(shmCfgPayload));
    shmCfgPayload[0] = 1; // count = 1
    shmCfgPayload[1] = 0; // payload_type = SENS_DATA (0)
    ULONG phys = SCP_SENS_SHM_PHYS;
    RtlCopyMemory(shmCfgPayload + 5, &phys, sizeof(phys));

    BOOLEAN ok = FALSE;
    CHAR retVal = -1;
    for (ULONG attempt = 0; attempt < 3; attempt++) {
        if (attempt > 0) {
            MtkDelayMs(300);
        }
        BOOLEAN lk = ScpAwakeLock(Ctx, NULL);
        // Sync SCP shared last_rx_seq (0x000f8504) using SHUB_NOTIFY_READY before SHM_CFG
        (VOID)ShubSendNotify(Ctx, 0, SHUB_NOTIFY_READY, NULL, 0);
        MtkDelayMs(20);
        SHUB_NOTIFY rxTmp;
        while (Mbox1TryRecv(Ctx, MBOX1_NOTIFY_RX_OFF, MBOX1_NOTIFY_RX_BIT, (ULONG *)&rxTmp, 7)) {
        }
        if (lk) (VOID)ScpAwakeUnlock(Ctx, NULL);

        retVal = -1;
        ok = ShubSendCtrlWaitAck(Ctx, 0, SHUB_CMD_SHM_CFG, shmCfgPayload, sizeof(shmCfgPayload), &retVal);
        Ctx->DiagShmAck = (ok ? 0x100UL : 0x200UL) | (UCHAR)retVal;
        SensLog("SHM_CFG attempt=%u ok=%u ret=%d phys=0x%08X nextSeq=%u", attempt, ok, (int)retVal, phys, Ctx->CommSeq);
        if (ok) break;
    }
    if (!ok) return FALSE;

    UCHAR batchPayload[16];
    RtlZeroMemory(batchPayload, sizeof(batchPayload));
    LONGLONG delayNs = 20000000LL; // 50 Hz
    LONGLONG latencyNs = 0LL;
    RtlCopyMemory(batchPayload + 0, &delayNs, sizeof(delayNs));
    RtlCopyMemory(batchPayload + 8, &latencyNs, sizeof(latencyNs));

    retVal = -1;
    BOOLEAN accelOk = ShubSendCtrlWaitAck(Ctx, SHUB_SENSOR_ACCEL, SHUB_CMD_ENABLE_BATCH, batchPayload, sizeof(batchPayload), &retVal);
    Ctx->DiagEnAck = (accelOk ? 0x100UL : 0x200UL) | (UCHAR)retVal;
    SensLog("ACCEL_ENABLE ok=%u ret=%d", accelOk, (int)retVal);

    RtlZeroMemory(batchPayload, sizeof(batchPayload));
    delayNs = 200000000LL; // 200 ms / 5 Hz
    latencyNs = 0LL;
    RtlCopyMemory(batchPayload + 0, &delayNs, sizeof(delayNs));
    RtlCopyMemory(batchPayload + 8, &latencyNs, sizeof(latencyNs));

    CHAR alsRet = -1;
    BOOLEAN alsOk = ShubSendCtrlWaitAck(Ctx, SHUB_SENSOR_LIGHT, SHUB_CMD_ENABLE_BATCH, batchPayload, sizeof(batchPayload), &alsRet);
    Ctx->DiagAlsEnAck = (alsOk ? 0x100UL : 0x200UL) | (UCHAR)alsRet;
    SensLog("ALS_ENABLE ok=%u ret=%d", alsOk, (int)alsRet);

    return (accelOk || alsOk);
}

static VOID ScpLogCrashDiag(_In_ PSENS_DEVICE_CONTEXT Ctx) {
    ULONG h0Pc = 0UL;
    if (Ctx->ScpCore0Base) {
        h0Pc          = MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_PC);
        ULONG h0Lr    = MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_LR);
        ULONG h0Sp    = MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_SP);
        ULONG h0Latch = MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_PC_LATCH);
        ULONG h1Pc    = MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_H1_PC);
        ULONG h1Latch = MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_H1_PC_LATCH);
        SensLog("HartDiag h0(pc=%08X lr=%08X sp=%08X latch=%08X) h1(pc=%08X latch=%08X)",
            h0Pc, h0Lr, h0Sp, h0Latch, h1Pc, h1Latch);
    }

    if (h0Pc >= 0x10UL && h0Pc < 0x23FF00UL) {
        ULONG codeOff = (h0Pc & ~3UL) - 16UL;
        if ((codeOff & 0xFFFUL) + 32UL > 0x1000UL) {
            codeOff = codeOff & ~0x1FUL;
        }
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = (LONGLONG)((SCP_SRAM_PHYS + (ULONGLONG)codeOff) & ~0xFFFULL);
        ULONG pageOff = codeOff & 0xFFFUL;
        if (pageOff + 32UL <= 0x1000UL) {
            volatile UCHAR *page = (volatile UCHAR *)MmMapIoSpaceEx(pa, 0x1000UL, PAGE_READWRITE | PAGE_NOCACHE);
            if (page) {
                ULONG w[8];
                for (ULONG i = 0; i < 8UL; i++) {
                    w[i] = MtkRegRead32(page, pageOff + (i * 4UL));
                }
                MmUnmapIoSpace((PVOID)page, 0x1000UL);
                SensLog("SramCode base=0x%06X w=%08X %08X %08X %08X %08X %08X %08X %08X",
                    codeOff, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
            }
        }
    }

    if (Ctx->LogInfoSramOff >= 0x100UL && Ctx->LogInfoSramOff < 0x23F000UL) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = (LONGLONG)((SCP_SRAM_PHYS + (ULONGLONG)Ctx->LogInfoSramOff) & ~0xFFFULL);
        ULONG pageOff = Ctx->LogInfoSramOff & 0xFFFUL;
        if (pageOff + 32UL <= 0x1000UL) {
            volatile UCHAR *page = (volatile UCHAR *)MmMapIoSpaceEx(pa, 0x1000UL, PAGE_READWRITE | PAGE_NOCACHE);
            if (page) {
                ULONG w[8];
                for (ULONG i = 0; i < 8UL; i++) {
                    w[i] = MtkRegRead32(page, pageOff + (i * 4UL));
                }
                MmUnmapIoSpace((PVOID)page, 0x1000UL);
                SensLog("SramLogInfo off=0x%06X w=0x%08X 0x%08X 0x%08X 0x%08X 0x%08X 0x%08X 0x%08X 0x%08X",
                    Ctx->LogInfoSramOff, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
            }
        }
    }

    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = (LONGLONG)SCP_CLKREG_PHYS;
        volatile UCHAR *clk = (volatile UCHAR *)MmMapIoSpaceEx(pa, SCP_CLKREG_LEN, PAGE_READWRITE | PAGE_NOCACHE);
        if (clk) {
            ULONG c[8];
            for (ULONG i = 0; i < 8UL; i++) {
                c[i] = MtkRegRead32(clk, i * 4UL);
            }
            MmUnmapIoSpace((PVOID)clk, SCP_CLKREG_LEN);
            SensLog("ScpClk 00=%08X 04=%08X 08=%08X 0C=%08X 10=%08X 14=%08X 18=%08X 1C=%08X",
                c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]);
        }
    }
}

static VOID ScpHardResetCore0(_In_ PSENS_DEVICE_CONTEXT Ctx) {
    ULONG cfgBefore     = Ctx->ScpCfgBase   ? MtkRegRead32(Ctx->ScpCfgBase, 0x00UL) : 0UL;
    ULONG rstnBefore    = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_RSTN) : 0UL;
    ULONG rstnClrBefore = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_RSTN_CLR) : 0UL;
    ULONG wdtBefore     = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_WDT_IRQ) : 0UL;
    ULONG haltBefore    = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_HALT_STA) : 0UL;
    ULONG slpBefore     = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_SLEEP_STA) : 0UL;
    ULONG pcBefore      = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_PC) : 0UL;
    ULONG setBefore     = Ctx->ScpMboxBase  ? MtkRegRead32(Ctx->ScpMboxBase, MBOX1_SET_OFF) : 0UL;

    ScpLogCrashDiag(Ctx);

    // 1. Clear pending WDT FIRST on both cores (matches scp_A_wdt_handler)
    ULONG rWdt0 = 0UL;
    ULONG rWdt1 = 0UL;
    if (wdtBefore != 0UL) {
        rWdt0 = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_WDT_CLR, 0, 0);
        rWdt1 = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_WDT_CLR, 1, 0);
    }

    // 2. Ensure ULPOSC2 ON + switch vlp_scp_sel to 26 MHz TCXO (scp_resource_req + scp_pll_ctrl_set)
    ScpEnsureClk26MAndUlposc2(Ctx, TRUE);

    // 3. PREP_RESET + scp_aed DUMP_START (ee=0 path called unconditionally in scp_sys_reset_ws)
    ULONG rPrep = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_PREP_RESET, 0, 0);
    ULONG rDmp0 = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_DUMP_START, 0, 0);

    // Wait for WFI (scp_reset_wait_timeout, up to 100 ms)
    if (Ctx->ScpCore0Base) {
        for (ULONG i = 0; i < 50; i++) {
            if ((MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_SLEEP_STA) & 0x2UL) != 0UL) {
                break;
            }
            MtkDelayMs(2);
        }
    } else {
        MtkDelayMs(20);
    }

    // 4. Assert reset in WDT mode (OP=2 x2=1)
    ULONG rAst1 = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_RESET_ASSERT, 1, 0);
    MtkDelayMs(10);
    ULONG mid1Rstn = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_RSTN) : 0UL;
    ULONG mid1Clr  = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_RSTN_CLR) : 0UL;
    ULONG mid1Halt = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_HALT_STA) : 0UL;
    ULONG mid1Pc   = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_PC) : 0UL;

    // Conditional fallback A: OP=0(1) + poll OP=1(0), then retry OP=2(1)
    if (mid1Rstn == 0xFF01UL && mid1Pc == pcBefore) {
        ULONG rDmp1 = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_DUMP_START, 1, 0);
        ULONG lastPoll = 0xFFFFFFFFUL;
        ULONG polls = 0UL;
        for (ULONG p = 0; p < 40; p++) {
            lastPoll = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_DUMP_POLL, 0, 0);
            polls++;
            if (lastPoll == 0UL) break;
            MtkDelayMs(5);
        }
        ULONG rAst2 = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_RESET_ASSERT, 1, 0);
        MtkDelayMs(10);
        ULONG fbARstn = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_RSTN) : 0UL;
        ULONG fbAPc   = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_PC) : 0UL;

        // Conditional fallback B: scp_wdt_reset(core0) = OP=6(0)
        if (fbARstn == 0xFF01UL && fbAPc == pcBefore) {
            ULONG rWdtRst = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_WDT_RESET, 0, 0);
            MtkDelayMs(10);
            ULONG wdt6  = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_WDT_IRQ) : 0UL;
            ULONG rstn6 = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_RSTN) : 0UL;
            ULONG pc6   = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_PC) : 0UL;
            (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_WDT_CLR, 0, 0);
            (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_WDT_CLR, 1, 0);
            (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_PREP_RESET, 0, 0);
            (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_DUMP_START, 0, 0);
            ULONG rAst3 = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_RESET_ASSERT, 1, 0);
            MtkDelayMs(10);
            ULONG fbBRstn = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_RSTN) : 0UL;
            ULONG fbBPc   = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_PC) : 0UL;
            SensLog("HR_FB A(d1=%X p=%X/%u a2=%X r=%X pc=%08X) B(op6=%X w=%X r6=%X pc6=%08X a3=%X r=%X pc=%08X)",
                rDmp1, lastPoll, polls, rAst2, fbARstn, fbAPc, rWdtRst, wdt6, rstn6, pc6, rAst3, fbBRstn, fbBPc);
        } else {
            SensLog("HR_FB A(d1=%X p=%X/%u a2=%X r=%X pc=%08X)",
                rDmp1, lastPoll, polls, rAst2, fbARstn, fbAPc);
        }
    }

    // 5. TF-A secure L2TCM + DRAM restore (scp_sys_full_reset)
    ULONG rL2   = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_FULL_RST_L2, 0, 0);
    ULONG rDram = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_FULL_RST_DRAM, 0, 0);

    // 6. scp_clr_spm_reg: write scp_cfgreg_ap+0x18=1
    if (Ctx->ScpCfgApBase) {
        MtkRegWrite32(Ctx->ScpCfgApBase, SCP_CFGREG_AP_CLR_SPM, 1UL);
        __asm__ __volatile__("dsb sy" ::: "memory");
    }

    // 7. Re-clear WDT if still pending
    if (Ctx->ScpCore0Base && MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_WDT_IRQ) != 0UL) {
        (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_WDT_CLR, 0, 0);
        (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_WDT_CLR, 1, 0);
    }

    // 8. Drain all mboxes + reset sequence & DVFS sync flag
    ScpDrainOtherMboxes(Ctx, TRUE);
    Ctx->CommSeq = 0;
    Ctx->DvfsSynced = FALSE;

    // 9. Release core0
    ULONG rRel = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_RESET_REL, 0, 0);
    Ctx->DiagSmcRst = rRel;
    MtkDelayMs(30);

    ULONG cfgPost  = Ctx->ScpCfgBase   ? MtkRegRead32(Ctx->ScpCfgBase, 0x00UL) : 0UL;
    ULONG rstnPost = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_RSTN) : 0UL;
    ULONG haltPost = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_HALT_STA) : 0UL;
    ULONG slpPost  = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_SLEEP_STA) : 0UL;
    ULONG pcPost   = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_PC) : 0UL;
    ULONG h1PcPost = Ctx->ScpCore0Base ? MtkRegRead32(Ctx->ScpCore0Base, SCP_CORE0_H1_PC) : 0UL;
    ULONG setPost  = Ctx->ScpMboxBase  ? MtkRegRead32(Ctx->ScpMboxBase, MBOX1_SET_OFF) : 0UL;
    ULONG clrPost  = Ctx->ScpMboxBase  ? MtkRegRead32(Ctx->ScpMboxBase, MBOX1_CLR_OFF) : 0UL;
    SensLog("HR1 pre(cfg=%04X rstn=%X rclr=%X wdt=%X halt=%X slp=%X pc=%08X set=%X) smc(w=%X/%X p=%X d0=%X a1=%X l2=%X d=%X r=%X)",
        cfgBefore, rstnBefore, rstnClrBefore, wdtBefore, haltBefore, slpBefore, pcBefore, setBefore,
        rWdt0, rWdt1, rPrep, rDmp0, rAst1, rL2, rDram, rRel);
    SensLog("HR2 mid1(rstn=%X rclr=%X halt=%X pc=%08X) post(cfg=%04X rstn=%X halt=%X slp=%X pc=%08X h1pc=%08X set=%X clr=%X)",
        mid1Rstn, mid1Clr, mid1Halt, mid1Pc,
        cfgPost, rstnPost, haltPost, slpPost, pcPost, h1PcPost, setPost, clrPost);
}

static BOOLEAN ScpWaitReadyAfterBoot(_In_ PSENS_DEVICE_CONTEXT Ctx) {
    MtkDelayMs(150);
    BOOLEAN platReady = FALSE;
    for (ULONG attempt = 0; attempt < 14; attempt++) {
        if (ScpDrainPlatformReady(Ctx)) {
            platReady = TRUE;
        }
        if (platReady || attempt >= 2) {
            (VOID)ShubSendNotify(Ctx, 0, SHUB_NOTIFY_READY, NULL, 0);
        }
        for (ULONG poll = 0; poll < 50; poll++) {
            if (ScpDrainPlatformReady(Ctx)) {
                platReady = TRUE;
            }
            SHUB_NOTIFY rx;
            if (Mbox1TryRecv(Ctx, MBOX1_NOTIFY_RX_OFF, MBOX1_NOTIFY_RX_BIT, (ULONG *)&rx, 7)) {
                UCHAR crc = TinyCrc8((const UCHAR *)&rx, 4);
                SensLog("PhaseB rx cmd=%u st=%u len=%u crc=%u/%u", rx.Command, rx.SensorType, rx.Length, rx.Crc8, crc);
                if (crc == rx.Crc8 && rx.Command == SHUB_NOTIFY_READY) {
                    return TRUE;
                }
            }
            MtkDelayMs(5);
        }
    }
    return FALSE;
}

static BOOLEAN ShubInitAndEnableSensors(_In_ PSENS_DEVICE_CONTEXT Ctx, _In_ BOOLEAN ForceReset) {
    if (!Ctx->ScpCfgBase || !Ctx->ScpMboxBase || !Ctx->ShmBase) return FALSE;

    if (ForceReset) {
        Ctx->ShubOnline = FALSE;
    }

    ScpEnsureClk26MAndUlposc2(Ctx, TRUE);
    Ctx->DiagSmcReq = (ULONG)MtkSmcCall(SCP_SMC_RESOURCE_REQ, 1, 1, 0);
    (VOID)ScpDrainPlatformReady(Ctx);

    ULONG stale[7];
    (VOID)Mbox1TryRecv(Ctx, MBOX1_NOTIFY_RX_OFF, MBOX1_NOTIFY_RX_BIT, stale, 7);

    ULONG cfg0 = MtkRegRead32(Ctx->ScpCfgBase, 0x00UL);
    ULONG mSet = MtkRegRead32(Ctx->ScpMboxBase, MBOX1_SET_OFF);
    ULONG awakeSta = 0;
    BOOLEAN awakeOk = FALSE;
    BOOLEAN readyOk = FALSE;

    // Phase A (600 ms): quick ping without reset only when already running & TX idle
    if (!ForceReset && cfg0 == 0x4200UL && (mSet & (MBOX1_CTRL_TX_BIT | MBOX1_NOTIFY_TX_BIT)) == 0UL) {
        BOOLEAN lk = ScpAwakeLock(Ctx, &awakeSta);
        for (ULONG attempt = 0; attempt < 3 && !readyOk; attempt++) {
            (VOID)ShubSendNotify(Ctx, 0, SHUB_NOTIFY_READY, NULL, 0);
            for (ULONG poll = 0; poll < 40; poll++) {
                (VOID)ScpDrainPlatformReady(Ctx);
                SHUB_NOTIFY rx;
                if (Mbox1TryRecv(Ctx, MBOX1_NOTIFY_RX_OFF, MBOX1_NOTIFY_RX_BIT, (ULONG *)&rx, 7)) {
                    UCHAR crc = TinyCrc8((const UCHAR *)&rx, 4);
                    SensLog("PhaseA rx cmd=%u st=%u len=%u crc=%u/%u", rx.Command, rx.SensorType, rx.Length, rx.Crc8, crc);
                    if (crc == rx.Crc8 && rx.Command == SHUB_NOTIFY_READY) {
                        readyOk = TRUE;
                        break;
                    }
                }
                MtkDelayMs(5);
            }
        }
        if (lk) (VOID)ScpAwakeUnlock(Ctx, NULL);
    }

    // Phase B: hard reset if requested or already released/wedged, else cold-boot release
    if (!readyOk) {
        if (ForceReset || cfg0 == 0x4200UL) {
            Ctx->ShubOnline = FALSE;
            ScpHardResetCore0(Ctx);
            readyOk = ScpWaitReadyAfterBoot(Ctx);
        } else {
            Ctx->DiagSmcRst = (ULONG)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_RESET_REL, 0, 0);
            SensLog("SMC reset_core0(cold cfg0=0x%04X)=0x%08X", cfg0, Ctx->DiagSmcRst);
            readyOk = ScpWaitReadyAfterBoot(Ctx);
            if (!readyOk) {
                Ctx->ShubOnline = FALSE;
                ScpHardResetCore0(Ctx);
                readyOk = ScpWaitReadyAfterBoot(Ctx);
            }
        }
    }

    awakeOk = ScpAwakeLock(Ctx, &awakeSta);
    if (awakeOk) (VOID)ScpAwakeUnlock(Ctx, NULL);
    (VOID)ScpDrainPlatformReady(Ctx);
    if (readyOk && !Ctx->DvfsSynced) {
        ScpPostBootDvfsInit(Ctx);
    }

    Ctx->DiagReadyOk = readyOk ? 1UL : 0UL;
    SensLog("ShubInit readyOk=%u cfg0=0x%08X infraB10=0x%08X infraB14=0x%08X awakeOk=%u awakeSta=0x%08X mboxSet=0x%08X mboxClr=0x%08X",
        Ctx->DiagReadyOk,
        MtkRegRead32(Ctx->ScpCfgBase, 0x00UL),
        Ctx->InfracfgBase ? MtkRegRead32(Ctx->InfracfgBase, INFRA_SCP_AWAKE_STA) : 0UL,
        Ctx->InfracfgBase ? MtkRegRead32(Ctx->InfracfgBase, INFRA_SCP_AWAKE_SET) : 0UL,
        awakeOk ? 1U : 0U,
        awakeSta,
        MtkRegRead32(Ctx->ScpMboxBase, MBOX1_SET_OFF),
        MtkRegRead32(Ctx->ScpMboxBase, MBOX1_CLR_OFF));

    // Attempt SHM_CFG + enable even if readyOk==0 in case SCP ready notify fired pre-OS
    if (ShubConfigureAndEnableSensors(Ctx)) {
        (VOID)MtkSmcCall(SCP_SMC_CTRL, SCP_SMC_OP_NOTIFY_READY, 0, 0);
        Ctx->ShubOnline = TRUE;
        WdfSpinLockAcquire(Ctx->DataSpinLock);
        Ctx->Telemetry.ScpReady = TRUE;
        WdfSpinLockRelease(Ctx->DataSpinLock);
        SensWriteDiagReg(Ctx);
        return TRUE;
    }

    SensWriteDiagReg(Ctx);
    return FALSE;
}

static SHORT ConvertRawAccelToWinMg(_In_ LONG RawVal, _In_ ULONGLONG L1Mag) {
    LONGLONG scaled;
    if (L1Mag > 300000ULL) {
        scaled = ((LONGLONG)RawVal * 1000LL) / 9806650LL;
    } else if (L1Mag > 3000ULL) {
        scaled = ((LONGLONG)RawVal * 1000LL) / 9807LL;
    } else {
        scaled = (LONGLONG)RawVal;
    }
    // Invert sign: Android proper accel (+Y up) -> Windows gravity vector (-Y up)
    LONGLONG win = -scaled;
    if (win > 32767LL) win = 32767LL;
    if (win < -32767LL) win = -32767LL;
    return (SHORT)win;
}

static VOID ShubDrainRingBuffer(_In_ PSENS_DEVICE_CONTEXT Ctx) {
    if (!Ctx->ShmBase) return;

    __asm__ __volatile__("dsb ld" ::: "memory");
    ULONG rpos = MtkRegRead32(Ctx->ShmBase, 0x00UL);
    ULONG wpos = MtkRegRead32(Ctx->ShmBase, 0x04UL);
    ULONG bufSize = MtkRegRead32(Ctx->ShmBase, 0x08UL);
    ULONG itemSize = MtkRegRead32(Ctx->ShmBase, 0x0CUL);
    Ctx->DiagShmRpos = rpos;
    Ctx->DiagShmWpos = wpos;
    Ctx->DiagShmBufSz = bufSize;

    if (itemSize != 36UL || bufSize < 36UL || bufSize > (SCP_SENS_SHM_SIZE - 16UL) ||
        wpos >= bufSize || rpos >= bufSize || (wpos % 36UL) != 0 || (rpos % 36UL) != 0) {
        return;
    }

    if (wpos == rpos) return;

    BOOLEAN updated = FALSE;
    for (ULONG iter = 0; iter < 128 && rpos != wpos; iter++) {
        ULONG rawWords[9];
        for (ULONG w = 0; w < 9; w++) {
            rawWords[w] = MtkRegRead32(Ctx->ShmBase, 16UL + rpos + (w * 4UL));
        }
        rpos = (rpos + 36UL) % bufSize;

        SHUB_SHM_UNIT unit;
        RtlCopyMemory(&unit, rawWords, sizeof(unit));
        if (unit.SensorType == SHUB_SENSOR_ACCEL && unit.Action == SHUB_ACTION_DATA) {
            LONG rx = unit.Value[0];
            LONG ry = unit.Value[1];
            LONG rz = unit.Value[2];
            ULONGLONG l1 = (ULONGLONG)Abs64(rx) + (ULONGLONG)Abs64(ry) + (ULONGLONG)Abs64(rz);
            SHORT wx = ConvertRawAccelToWinMg(rx, l1);
            SHORT wy = ConvertRawAccelToWinMg(ry, l1);
            SHORT wz = ConvertRawAccelToWinMg(rz, l1);

            WdfSpinLockAcquire(Ctx->DataSpinLock);
            Ctx->Telemetry.ScpReady = TRUE;
            Ctx->Telemetry.AccelMg[0] = wx;
            Ctx->Telemetry.AccelMg[1] = wy;
            Ctx->Telemetry.AccelMg[2] = wz;
            Ctx->Telemetry.SampleSeq++;
            WdfSpinLockRelease(Ctx->DataSpinLock);

            Ctx->DiagRawX = (ULONG)rx;
            Ctx->DiagRawY = (ULONG)ry;
            Ctx->DiagRawZ = (ULONG)rz;
            Ctx->DiagWinX = (ULONG)(LONG)wx;
            Ctx->DiagWinY = (ULONG)(LONG)wy;
            Ctx->DiagWinZ = (ULONG)(LONG)wz;
            Ctx->DiagPktCnt++;
            updated = TRUE;

            if (Ctx->DiagPktCnt <= 5) {
                SensLog("Accel#%u raw=(%d,%d,%d) winMg=(%d,%d,%d) acc=%u",
                    Ctx->DiagPktCnt, (int)rx, (int)ry, (int)rz, (int)wx, (int)wy, (int)wz, unit.Accuracy);
            }
            if (Ctx->DiagPktCnt == 1 || Ctx->DiagPktCnt == 10) {
                SensWriteDiagReg(Ctx);
            }
        } else if (unit.SensorType == SHUB_SENSOR_LIGHT && unit.Action == SHUB_ACTION_DATA) {
            LONG rawLux = unit.Value[0];
            ULONG lux = (rawLux < 0) ? 0UL : ((rawLux > 100000L) ? 100000UL : (ULONG)rawLux);

            WdfSpinLockAcquire(Ctx->DataSpinLock);
            Ctx->Telemetry.ScpReady = TRUE;
            Ctx->Telemetry.AlsLux = lux;
            Ctx->Telemetry.SampleSeq++;
            WdfSpinLockRelease(Ctx->DataSpinLock);

            Ctx->DiagAlsLux = lux;
            Ctx->DiagAlsCnt++;
            updated = TRUE;

            if (Ctx->DiagAlsCnt <= 5) {
                SensLog("Als#%u raw=%d lux=%u acc=%u", Ctx->DiagAlsCnt, (int)rawLux, lux, unit.Accuracy);
            }
            if (Ctx->DiagAlsCnt == 1 || Ctx->DiagAlsCnt == 5) {
                SensWriteDiagReg(Ctx);
            }
        }
    }

    __asm__ __volatile__("dsb sy" ::: "memory");
    MtkRegWrite32(Ctx->ShmBase, 0x00UL, rpos);
    Ctx->DiagShmRpos = rpos;
    UNREFERENCED_PARAMETER(updated);
}

static VOID SensFillAccelInputReport(
    _In_ PSENS_DEVICE_CONTEXT Ctx,
    _In_ UCHAR EventType,
    _Out_writes_(sizeof(SENS_ACCEL_INPUT_RPT)) PUCHAR OutBuf,
    _Out_ PULONG OutLen
) {
    SENS_ACCEL_INPUT_RPT *r = (SENS_ACCEL_INPUT_RPT *)OutBuf;
    r->ReportId = 1;
    r->SensorState = SENS_STATE_READY;
    r->EventType = EventType;
    r->X = Ctx->Telemetry.AccelMg[0];
    r->Y = Ctx->Telemetry.AccelMg[1];
    r->Z = Ctx->Telemetry.AccelMg[2];
    *OutLen = sizeof(*r);
}

static VOID SensFillAlsInputReport(
    _In_ PSENS_DEVICE_CONTEXT Ctx,
    _In_ UCHAR EventType,
    _Out_writes_(sizeof(SENS_ALS_INPUT_RPT)) PUCHAR OutBuf,
    _Out_ PULONG OutLen
) {
    SENS_ALS_INPUT_RPT *r = (SENS_ALS_INPUT_RPT *)OutBuf;
    r->ReportId = 2;
    r->SensorState = SENS_STATE_READY;
    r->EventType = EventType;
    r->IlluminanceLux = Ctx->Telemetry.AlsLux;
    *OutLen = sizeof(*r);
}

static VOID SensWorkerThread(_In_ PVOID StartContext) {
    PSENS_DEVICE_CONTEXT ctx = (PSENS_DEVICE_CONTEXT)StartContext;
    if (ctx->ScpSramBase) {
        ctx->DiagScpSram0 = MtkRegRead32(ctx->ScpSramBase, 0x04UL);
    }
    if (ctx->ScpCfgBase) {
        ctx->DiagCfg0 = MtkRegRead32(ctx->ScpCfgBase, 0x00UL);
    }

    SensLog("Worker start sram0=0x%08X sram1=0x%08X cfg0=0x%08X",
        ctx->DiagScpSram0,
        ctx->ScpSramBase ? MtkRegRead32(ctx->ScpSramBase, 0x08UL) : 0,
        ctx->DiagCfg0);

    (VOID)ShubInitAndEnableSensors(ctx, FALSE);

    ULONGLONG lastSubmitMs = 0ULL;
    BOOLEAN haveSubmitted = FALSE;
    SHORT lastX = 0, lastY = 0, lastZ = 0;

    ULONGLONG lastAlsSubmitMs = 0ULL;
    BOOLEAN haveAlsSubmitted = FALSE;
    ULONG lastAlsLux = 0UL;

    ULONG lastPktCnt = ctx->DiagPktCnt;
    ULONGLONG lastPktMs = KeQueryInterruptTime() / 10000ULL;
    ULONGLONG lastDiagMs = lastPktMs;
    BOOLEAN softRecoverTried = FALSE;

    LARGE_INTEGER wait20ms;
    wait20ms.QuadPart = -200000LL;

    while (KeWaitForSingleObject(&ctx->StopEvent, Executive, KernelMode, FALSE, &wait20ms) == STATUS_TIMEOUT) {
        (VOID)ScpDrainPlatformReady(ctx);

        SHUB_NOTIFY rx;
        while (Mbox1TryRecv(ctx, MBOX1_NOTIFY_RX_OFF, MBOX1_NOTIFY_RX_BIT, (ULONG *)&rx, 7)) {
            if (TinyCrc8((const UCHAR *)&rx, 4) == rx.Crc8 && rx.Command == SHUB_NOTIFY_READY) {
                SensLog("SCP ready notify received online, re-configuring SHM");
                ctx->DiagReadyOk = 1;
                if (ShubConfigureAndEnableSensors(ctx)) {
                    ctx->ShubOnline = TRUE;
                }
                SensWriteDiagReg(ctx);
            }
        }
        ScpDrainOtherMboxes(ctx, FALSE);

        if (ctx->ShubOnline) {
            ShubDrainRingBuffer(ctx);
        }

        BOOLEAN wdtFired = (ctx->ScpCore0Base && MtkRegRead32(ctx->ScpCore0Base, SCP_CORE0_WDT_IRQ) != 0UL);
        ULONGLONG nowMs = KeQueryInterruptTime() / 10000ULL;
        ULONGLONG stallThreshMs = ctx->ShubOnline ? 4000ULL : 6000ULL;
        if (ctx->DiagPktCnt != lastPktCnt && !wdtFired) {
            lastPktCnt = ctx->DiagPktCnt;
            lastPktMs = nowMs;
            softRecoverTried = FALSE;
        } else if (wdtFired || (nowMs - lastPktMs) >= stallThreshMs) {
            ctx->DiagStallCnt++;
            ULONG srpos = ctx->ShmBase ? MtkRegRead32(ctx->ShmBase, 0x00UL) : 0UL;
            ULONG swpos = ctx->ShmBase ? MtkRegRead32(ctx->ShmBase, 0x04UL) : 0UL;
            ULONG sbufSz = ctx->ShmBase ? MtkRegRead32(ctx->ShmBase, 0x08UL) : 0UL;
            ULONG sitemSz = ctx->ShmBase ? MtkRegRead32(ctx->ShmBase, 0x0CUL) : 0UL;
            ULONG cfg0 = ctx->ScpCfgBase ? MtkRegRead32(ctx->ScpCfgBase, 0x00UL) : 0UL;
            ULONG wdt = ctx->ScpCore0Base ? MtkRegRead32(ctx->ScpCore0Base, SCP_CORE0_WDT_IRQ) : 0UL;
            ULONG slp = ctx->ScpCore0Base ? MtkRegRead32(ctx->ScpCore0Base, SCP_CORE0_SLEEP_STA) : 0UL;
            ULONG mSet = ctx->ScpMboxBase ? MtkRegRead32(ctx->ScpMboxBase, MBOX1_SET_OFF) : 0UL;
            ULONG mClr = ctx->ScpMboxBase ? MtkRegRead32(ctx->ScpMboxBase, MBOX1_CLR_OFF) : 0UL;
            ULONG infB10 = ctx->InfracfgBase ? MtkRegRead32(ctx->InfracfgBase, INFRA_SCP_AWAKE_STA) : 0UL;
            ctx->DiagShmRpos = srpos;
            ctx->DiagShmWpos = swpos;
            ctx->DiagShmBufSz = sbufSz;
            SensLog("STALL#%u soft=%u online=%u pkt=%u rpos=%u wpos=%u bufSz=%u itemSz=%u cfg0=0x%08X wdt=0x%08X slp=0x%08X mSet=0x%08X mClr=0x%08X infB10=0x%08X",
                ctx->DiagStallCnt, softRecoverTried ? 1U : 0U, ctx->ShubOnline ? 1U : 0U,
                ctx->DiagPktCnt, srpos, swpos, sbufSz, sitemSz, cfg0, wdt, slp, mSet, mClr, infB10);
            ScpLogCrashDiag(ctx);
            if (wdtFired) {
                ctx->ShubOnline = FALSE;
            }

            if (!softRecoverTried && ctx->ShubOnline && !wdtFired) {
                softRecoverTried = TRUE;
                (VOID)MtkSmcCall(SCP_SMC_RESOURCE_REQ, 1, 1, 0);
                BOOLEAN lk = ScpAwakeLock(ctx, NULL);
                (VOID)ScpDrainPlatformReady(ctx);
                if (lk) (VOID)ScpAwakeUnlock(ctx, NULL);
                if (ShubConfigureAndEnableSensors(ctx)) {
                    ctx->ShubOnline = TRUE;
                    ctx->DiagRecoverCnt++;
                    haveSubmitted = FALSE;
                    haveAlsSubmitted = FALSE;
                } else if (ShubInitAndEnableSensors(ctx, TRUE)) {
                    ctx->DiagRecoverCnt++;
                    haveSubmitted = FALSE;
                    haveAlsSubmitted = FALSE;
                    softRecoverTried = FALSE;
                }
            } else {
                softRecoverTried = FALSE;
                if (ShubInitAndEnableSensors(ctx, TRUE)) {
                    ctx->DiagRecoverCnt++;
                    haveSubmitted = FALSE;
                    haveAlsSubmitted = FALSE;
                }
            }
            lastPktMs = KeQueryInterruptTime() / 10000ULL;
            lastDiagMs = lastPktMs;
            nowMs = lastPktMs;
            SensWriteDiagReg(ctx);
        } else if ((nowMs - lastDiagMs) >= 10000ULL) {
            SensWriteDiagReg(ctx);
            lastDiagMs = nowMs;
        }

        if (!ctx->VhfHandle) continue;

        UCHAR buf[sizeof(SENS_ACCEL_INPUT_RPT)];
        ULONG len = 0;
        BOOLEAN shouldSubmit = FALSE;

        UCHAR alsBuf[sizeof(SENS_ALS_INPUT_RPT)];
        ULONG alsLen = 0;
        BOOLEAN shouldSubmitAls = FALSE;

        WdfSpinLockAcquire(ctx->DataSpinLock);
        if (ctx->ForceAccelSubmit) {
            haveSubmitted = FALSE;
            ctx->ForceAccelSubmit = FALSE;
        }
        if (ctx->ForceAlsSubmit) {
            haveAlsSubmitted = FALSE;
            ctx->ForceAlsSubmit = FALSE;
        }
        UCHAR rptState = ctx->Feature.ReportingState;
        UCHAR pwrState = ctx->Feature.PowerState;
        ULONG intervalMs = (ctx->Feature.ReportIntervalMs >= 20UL) ? ctx->Feature.ReportIntervalMs : 20UL;
        USHORT sens = ctx->Feature.ChangeSensitivity;

        BOOLEAN reportingOn = (pwrState != SENS_PWR_D4_OFF) && (
            rptState == SENS_RPT_ALL_EVENTS ||
            rptState == SENS_RPT_THRESHOLD ||
            rptState == SENS_RPT_WAKE_ALL ||
            rptState == SENS_RPT_WAKE_THRESHOLD);

        if (reportingOn && (!haveSubmitted || (nowMs - lastSubmitMs) >= (ULONGLONG)intervalMs)) {
            SHORT cx = ctx->Telemetry.AccelMg[0];
            SHORT cy = ctx->Telemetry.AccelMg[1];
            SHORT cz = ctx->Telemetry.AccelMg[2];
            BOOLEAN thresholdMode = (rptState == SENS_RPT_THRESHOLD || rptState == SENS_RPT_WAKE_THRESHOLD);
            BOOLEAN deltaMet = !haveSubmitted ||
                (Abs64((LONGLONG)cx - (LONGLONG)lastX) >= (LONGLONG)sens) ||
                (Abs64((LONGLONG)cy - (LONGLONG)lastY) >= (LONGLONG)sens) ||
                (Abs64((LONGLONG)cz - (LONGLONG)lastZ) >= (LONGLONG)sens) ||
                ((nowMs - lastSubmitMs) >= 1000ULL);

            if (!thresholdMode || deltaMet) {
                SensFillAccelInputReport(ctx, SENS_EVT_DATA_UPDATED, buf, &len);
                lastX = cx;
                lastY = cy;
                lastZ = cz;
                shouldSubmit = TRUE;
            }
        }

        UCHAR alsRpt = ctx->AlsFeature.ReportingState;
        UCHAR alsPwr = ctx->AlsFeature.PowerState;
        ULONG alsInterval = (ctx->AlsFeature.ReportIntervalMs >= 100UL) ? ctx->AlsFeature.ReportIntervalMs : 100UL;
        USHORT alsSensPct = ctx->AlsFeature.ChangeSensitivityPct;

        BOOLEAN alsOn = (alsPwr != SENS_PWR_D4_OFF) && (
            alsRpt == SENS_RPT_ALL_EVENTS ||
            alsRpt == SENS_RPT_THRESHOLD ||
            alsRpt == SENS_RPT_WAKE_ALL ||
            alsRpt == SENS_RPT_WAKE_THRESHOLD);

        if (alsOn && (!haveAlsSubmitted || (nowMs - lastAlsSubmitMs) >= (ULONGLONG)alsInterval)) {
            ULONG curLux = ctx->Telemetry.AlsLux;
            BOOLEAN alsThresh = (alsRpt == SENS_RPT_THRESHOLD || alsRpt == SENS_RPT_WAKE_THRESHOLD);
            BOOLEAN alsDelta = !haveAlsSubmitted ||
                ((nowMs - lastAlsSubmitMs) >= 2000ULL) ||
                (lastAlsLux == 0UL && curLux > 0UL) ||
                (Abs64((LONGLONG)curLux - (LONGLONG)lastAlsLux) * 10000LL >= (LONGLONG)lastAlsLux * (LONGLONG)alsSensPct);

            if (!alsThresh || alsDelta) {
                SensFillAlsInputReport(ctx, SENS_EVT_DATA_UPDATED, alsBuf, &alsLen);
                lastAlsLux = curLux;
                shouldSubmitAls = TRUE;
            }
        }
        WdfSpinLockRelease(ctx->DataSpinLock);

        if (shouldSubmit) {
            HID_XFER_PACKET pkt;
            pkt.reportBuffer = buf;
            pkt.reportBufferLen = len;
            pkt.reportId = 1;
            if (NT_SUCCESS(VhfReadReportSubmit(ctx->VhfHandle, &pkt))) {
                lastSubmitMs = nowMs;
                haveSubmitted = TRUE;
                ctx->DiagRptSubmit++;
            }
        }

        if (shouldSubmitAls) {
            HID_XFER_PACKET alsPkt;
            alsPkt.reportBuffer = alsBuf;
            alsPkt.reportBufferLen = alsLen;
            alsPkt.reportId = 2;
            if (NT_SUCCESS(VhfReadReportSubmit(ctx->VhfHandle, &alsPkt))) {
                lastAlsSubmitMs = nowMs;
                haveAlsSubmitted = TRUE;
                ctx->DiagAlsRptSubmit++;
            }
        }
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID SensVhfGetFeature(
    _In_ PVOID Context, _In_ VHFOPERATIONHANDLE Op, _In_opt_ PVOID OpCtx, _In_ PHID_XFER_PACKET Pkt
) {
    UNREFERENCED_PARAMETER(OpCtx);
    PSENS_DEVICE_CONTEXT ctx = (PSENS_DEVICE_CONTEXT)Context;
    NTSTATUS st = STATUS_INVALID_PARAMETER;
    if (Pkt && Pkt->reportBuffer) {
        if (Pkt->reportId == 1) {
            if (Pkt->reportBufferLen >= sizeof(SENS_FEATURE_RPT)) {
                WdfSpinLockAcquire(ctx->DataSpinLock);
                ctx->DiagFeatGet++;
                RtlCopyMemory(Pkt->reportBuffer, &ctx->Feature, sizeof(SENS_FEATURE_RPT));
                WdfSpinLockRelease(ctx->DataSpinLock);
                st = STATUS_SUCCESS;
            } else {
                st = STATUS_BUFFER_TOO_SMALL;
            }
        } else if (Pkt->reportId == 2) {
            if (Pkt->reportBufferLen >= sizeof(SENS_ALS_FEATURE_RPT)) {
                WdfSpinLockAcquire(ctx->DataSpinLock);
                ctx->DiagFeatGet++;
                RtlCopyMemory(Pkt->reportBuffer, &ctx->AlsFeature, sizeof(SENS_ALS_FEATURE_RPT));
                WdfSpinLockRelease(ctx->DataSpinLock);
                st = STATUS_SUCCESS;
            } else {
                st = STATUS_BUFFER_TOO_SMALL;
            }
        }
    }
    VhfAsyncOperationComplete(Op, st);
}

static VOID SensVhfSetFeature(
    _In_ PVOID Context, _In_ VHFOPERATIONHANDLE Op, _In_opt_ PVOID OpCtx, _In_ PHID_XFER_PACKET Pkt
) {
    UNREFERENCED_PARAMETER(OpCtx);
    PSENS_DEVICE_CONTEXT ctx = (PSENS_DEVICE_CONTEXT)Context;
    NTSTATUS st = STATUS_INVALID_PARAMETER;
    if (Pkt && Pkt->reportBuffer && Pkt->reportId == 1 && Pkt->reportBufferLen >= sizeof(SENS_FEATURE_RPT)) {
        const SENS_FEATURE_RPT *in = (const SENS_FEATURE_RPT *)Pkt->reportBuffer;
        ULONG interval = in->ReportIntervalMs;
        if (interval == 0) interval = 50;
        if (interval < 20) interval = 20;
        if (interval > 10000) interval = 10000;

        WdfSpinLockAcquire(ctx->DataSpinLock);
        ctx->DiagFeatSet++;
        ctx->Feature.ReportId = 1;
        ctx->Feature.ConnectionType = SENS_CONN_INTEGRATED;
        if (in->ReportingState >= SENS_RPT_NO_EVENTS && in->ReportingState <= SENS_RPT_WAKE_THRESHOLD) {
            ctx->Feature.ReportingState = in->ReportingState;
        }
        if (in->PowerState >= SENS_PWR_UNDEFINED && in->PowerState <= SENS_PWR_D4_OFF) {
            ctx->Feature.PowerState = in->PowerState;
        }
        ctx->Feature.SensorState = SENS_STATE_READY;
        ctx->Feature.ReportIntervalMs = interval;
        ctx->Feature.MinReportIntervalMs = 20;
        ctx->Feature.ChangeSensitivity = in->ChangeSensitivity;
        ctx->Feature.MaxAccel = 4000;
        ctx->Feature.MinAccel = -4000;
        if (ctx->Feature.PowerState != SENS_PWR_D4_OFF &&
            (ctx->Feature.ReportingState == SENS_RPT_ALL_EVENTS ||
             ctx->Feature.ReportingState == SENS_RPT_THRESHOLD ||
             ctx->Feature.ReportingState == SENS_RPT_WAKE_ALL ||
             ctx->Feature.ReportingState == SENS_RPT_WAKE_THRESHOLD)) {
            ctx->ForceAccelSubmit = TRUE;
        }
        WdfSpinLockRelease(ctx->DataSpinLock);
        st = STATUS_SUCCESS;
    } else if (Pkt && Pkt->reportBuffer && Pkt->reportId == 2 && Pkt->reportBufferLen >= sizeof(SENS_ALS_FEATURE_RPT)) {
        const SENS_ALS_FEATURE_RPT *in = (const SENS_ALS_FEATURE_RPT *)Pkt->reportBuffer;
        ULONG interval = in->ReportIntervalMs;
        if (interval == 0) interval = 200;
        if (interval < 100) interval = 100;
        if (interval > 60000) interval = 60000;
        USHORT pct = in->ChangeSensitivityPct;
        if (pct > 10000) pct = 10000;

        WdfSpinLockAcquire(ctx->DataSpinLock);
        ctx->DiagFeatSet++;
        ctx->AlsFeature.ReportId = 2;
        ctx->AlsFeature.ConnectionType = SENS_CONN_INTEGRATED;
        if (in->ReportingState >= SENS_RPT_NO_EVENTS && in->ReportingState <= SENS_RPT_WAKE_THRESHOLD) {
            ctx->AlsFeature.ReportingState = in->ReportingState;
        }
        if (in->PowerState >= SENS_PWR_UNDEFINED && in->PowerState <= SENS_PWR_D4_OFF) {
            ctx->AlsFeature.PowerState = in->PowerState;
        }
        ctx->AlsFeature.SensorState = SENS_STATE_READY;
        ctx->AlsFeature.ReportIntervalMs = interval;
        ctx->AlsFeature.MinReportIntervalMs = 100;
        ctx->AlsFeature.ChangeSensitivityPct = pct;
        ctx->AlsFeature.MaxLux = 100000;
        ctx->AlsFeature.MinLux = 0;
        if (ctx->AlsFeature.PowerState != SENS_PWR_D4_OFF &&
            (ctx->AlsFeature.ReportingState == SENS_RPT_ALL_EVENTS ||
             ctx->AlsFeature.ReportingState == SENS_RPT_THRESHOLD ||
             ctx->AlsFeature.ReportingState == SENS_RPT_WAKE_ALL ||
             ctx->AlsFeature.ReportingState == SENS_RPT_WAKE_THRESHOLD)) {
            ctx->ForceAlsSubmit = TRUE;
        }
        WdfSpinLockRelease(ctx->DataSpinLock);
        st = STATUS_SUCCESS;
    }
    VhfAsyncOperationComplete(Op, st);
}

static VOID SensVhfGetInputReport(
    _In_ PVOID Context, _In_ VHFOPERATIONHANDLE Op, _In_opt_ PVOID OpCtx, _In_ PHID_XFER_PACKET Pkt
) {
    UNREFERENCED_PARAMETER(OpCtx);
    PSENS_DEVICE_CONTEXT ctx = (PSENS_DEVICE_CONTEXT)Context;
    NTSTATUS st = STATUS_INVALID_PARAMETER;
    if (Pkt && Pkt->reportBuffer) {
        if (Pkt->reportId == 1) {
            UCHAR buf[sizeof(SENS_ACCEL_INPUT_RPT)];
            ULONG len = 0;
            WdfSpinLockAcquire(ctx->DataSpinLock);
            ctx->DiagInputPoll++;
            SensFillAccelInputReport(ctx, SENS_EVT_POLL_RESPONSE, buf, &len);
            WdfSpinLockRelease(ctx->DataSpinLock);
            if (Pkt->reportBufferLen >= len) {
                RtlCopyMemory(Pkt->reportBuffer, buf, len);
                st = STATUS_SUCCESS;
            } else {
                st = STATUS_BUFFER_TOO_SMALL;
            }
        } else if (Pkt->reportId == 2) {
            UCHAR buf[sizeof(SENS_ALS_INPUT_RPT)];
            ULONG len = 0;
            WdfSpinLockAcquire(ctx->DataSpinLock);
            ctx->DiagInputPoll++;
            SensFillAlsInputReport(ctx, SENS_EVT_POLL_RESPONSE, buf, &len);
            WdfSpinLockRelease(ctx->DataSpinLock);
            if (Pkt->reportBufferLen >= len) {
                RtlCopyMemory(Pkt->reportBuffer, buf, len);
                st = STATUS_SUCCESS;
            } else {
                st = STATUS_BUFFER_TOO_SMALL;
            }
        }
    }
    VhfAsyncOperationComplete(Op, st);
}

static VOID SensEvtIoControl(
    _In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength, _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    WDFDEVICE dev = WdfIoQueueGetDevice(Queue);
    PSENS_DEVICE_CONTEXT ctx = GetSensContext(dev);

    if (IoControlCode == IOCTL_MT6899_SENS_GET_ALL) {
        PSENS_TELEMETRY out = NULL;
        NTSTATUS st = WdfRequestRetrieveOutputBuffer(Request, sizeof(*out), (PVOID *)&out, NULL);
        size_t bytes = 0;
        if (NT_SUCCESS(st)) {
            WdfSpinLockAcquire(ctx->DataSpinLock);
            *out = ctx->Telemetry;
            WdfSpinLockRelease(ctx->DataSpinLock);
            bytes = sizeof(*out);
        }
        WdfRequestCompleteWithInformation(Request, st, bytes);
        return;
    }

    WDF_REQUEST_SEND_OPTIONS opts;
    WDF_REQUEST_SEND_OPTIONS_INIT(&opts, WDF_REQUEST_SEND_OPTION_SEND_AND_FORGET);
    if (!WdfRequestSend(Request, WdfDeviceGetIoTarget(dev), &opts)) {
        WdfRequestComplete(Request, WdfRequestGetStatus(Request));
    }
}

static NTSTATUS SensPrepareHardware(
    _In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesRaw);
    PSENS_DEVICE_CONTEXT ctx = GetSensContext(Device);

    ULONG cnt = WdfCmResourceListGetCount(ResourcesTranslated);
    ULONG memIdx = 0;
    for (ULONG i = 0; i < cnt; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(ResourcesTranslated, i);
        if (!d || d->Type != CmResourceTypeMemory) continue;
        if (memIdx == 0) {
            ctx->ScpCfgLen = d->u.Memory.Length;
            ctx->ScpCfgBase = (volatile UCHAR *)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        } else if (memIdx == 1) {
            ctx->ScpMboxLen = d->u.Memory.Length;
            ctx->ScpMboxBase = (volatile UCHAR *)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        }
        memIdx++;
    }

    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = SCP_CFGREG_CORE0_PHYS;
        ctx->ScpCore0Len = SCP_CFGREG_CORE0_LEN;
        ctx->ScpCore0Base = (volatile UCHAR *)MmMapIoSpaceEx(pa, SCP_CFGREG_CORE0_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    }
    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = SCP_CFGREG_AP_PHYS;
        ctx->ScpCfgApLen = SCP_CFGREG_AP_LEN;
        ctx->ScpCfgApBase = (volatile UCHAR *)MmMapIoSpaceEx(pa, SCP_CFGREG_AP_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    }
    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = SCP_SRAM_PHYS;
        ctx->ScpSramLen = SCP_SRAM_MAP_LEN;
        ctx->ScpSramBase = (volatile UCHAR *)MmMapIoSpaceEx(pa, SCP_SRAM_MAP_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    }
    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = INFRACFG_AO_PHYS;
        ctx->InfracfgLen = INFRACFG_AO_MAP_LEN;
        ctx->InfracfgBase = (volatile UCHAR *)MmMapIoSpaceEx(pa, INFRACFG_AO_MAP_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    }
    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = VLP_CKSYS_PHYS;
        ctx->VlpCksysLen = VLP_CKSYS_LEN;
        ctx->VlpCksysBase = (volatile UCHAR *)MmMapIoSpaceEx(pa, VLP_CKSYS_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    }
    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = VLPCFG_BUS_PHYS;
        ctx->VlpCfgBusLen = VLPCFG_BUS_LEN;
        ctx->VlpCfgBusBase = (volatile UCHAR *)MmMapIoSpaceEx(pa, VLPCFG_BUS_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    }
    {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = SCP_SENS_SHM_MAP_PHYS;
        ctx->ShmMapLen = SCP_SENS_SHM_MAP_LEN;
        ctx->ShmMapBase = (volatile UCHAR *)MmMapIoSpaceEx(pa, SCP_SENS_SHM_MAP_LEN, PAGE_READWRITE | PAGE_NOCACHE);
        if (ctx->ShmMapBase) {
            ctx->ShmBase = ctx->ShmMapBase + SCP_SENS_SHM_OFF;
        }
    }

    VHF_CONFIG vhfCfg;
    VHF_CONFIG_INIT(&vhfCfg, WdfDeviceWdmGetDeviceObject(Device), (USHORT)sizeof(g_SensHidReportDesc), (PUCHAR)g_SensHidReportDesc);
    vhfCfg.VendorID = 0x0E8D;
    vhfCfg.ProductID = 0x689D;
    vhfCfg.VersionNumber = 0x0100;
    vhfCfg.VhfClientContext = ctx;
    vhfCfg.EvtVhfAsyncOperationGetFeature = SensVhfGetFeature;
    vhfCfg.EvtVhfAsyncOperationSetFeature = SensVhfSetFeature;
    vhfCfg.EvtVhfAsyncOperationGetInputReport = SensVhfGetInputReport;

    NTSTATUS st = VhfCreate(&vhfCfg, &ctx->VhfHandle);
    if (!NT_SUCCESS(st)) {
        ctx->DiagVhfSt = (ULONG)st;
        SensLog("VhfCreate failed st=0x%08X", st);
        SensWriteDiagReg(ctx);
        return st;
    }
    st = VhfStart(ctx->VhfHandle);
    ctx->DiagVhfSt = (ULONG)st;
    SensLog("PrepareHardware VhfStart=0x%08X cfg=%p core0=%p cfgAp=%p mbox=%p sram=%p infracfg=%p shm=%p",
        st, ctx->ScpCfgBase, ctx->ScpCore0Base, ctx->ScpCfgApBase, ctx->ScpMboxBase, ctx->ScpSramBase, ctx->InfracfgBase, ctx->ShmBase);
    SensWriteDiagReg(ctx);
    if (!NT_SUCCESS(st)) {
        VhfDelete(ctx->VhfHandle, TRUE);
        ctx->VhfHandle = NULL;
        return st;
    }

    HANDLE hThread = NULL;
    st = PsCreateSystemThread(&hThread, THREAD_ALL_ACCESS, NULL, NULL, NULL, SensWorkerThread, ctx);
    if (NT_SUCCESS(st) && hThread) {
        (VOID)ObReferenceObjectByHandle(hThread, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, (PVOID *)&ctx->WorkerThread, NULL);
        ZwClose(hThread);
    } else {
        SensLog("PsCreateSystemThread failed st=0x%08X", st);
    }

    return STATUS_SUCCESS;
}

static NTSTATUS SensReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated) {
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PSENS_DEVICE_CONTEXT ctx = GetSensContext(Device);

    KeSetEvent(&ctx->StopEvent, IO_NO_INCREMENT, FALSE);
    if (ctx->WorkerThread) {
        KeWaitForSingleObject(ctx->WorkerThread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(ctx->WorkerThread);
        ctx->WorkerThread = NULL;
    }

    SensWriteDiagReg(ctx);

    if (ctx->VhfHandle)   { VhfDelete(ctx->VhfHandle, TRUE); ctx->VhfHandle = NULL; }
    if (ctx->ShmMapBase)   { MmUnmapIoSpace((PVOID)ctx->ShmMapBase,   ctx->ShmMapLen);   ctx->ShmMapBase = NULL; ctx->ShmBase = NULL; }
    if (ctx->VlpCfgBusBase){ MmUnmapIoSpace((PVOID)ctx->VlpCfgBusBase,ctx->VlpCfgBusLen);ctx->VlpCfgBusBase = NULL; }
    if (ctx->VlpCksysBase) { MmUnmapIoSpace((PVOID)ctx->VlpCksysBase, ctx->VlpCksysLen); ctx->VlpCksysBase = NULL; }
    if (ctx->InfracfgBase) { MmUnmapIoSpace((PVOID)ctx->InfracfgBase, ctx->InfracfgLen); ctx->InfracfgBase = NULL; }
    if (ctx->ScpSramBase) { MmUnmapIoSpace((PVOID)ctx->ScpSramBase, ctx->ScpSramLen); ctx->ScpSramBase = NULL; }
    if (ctx->ScpMboxBase) { MmUnmapIoSpace((PVOID)ctx->ScpMboxBase, ctx->ScpMboxLen); ctx->ScpMboxBase = NULL; }
    if (ctx->ScpCfgApBase){ MmUnmapIoSpace((PVOID)ctx->ScpCfgApBase, ctx->ScpCfgApLen); ctx->ScpCfgApBase = NULL; }
    if (ctx->ScpCore0Base){ MmUnmapIoSpace((PVOID)ctx->ScpCore0Base, ctx->ScpCore0Len); ctx->ScpCore0Base = NULL; }
    if (ctx->ScpCfgBase)  { MmUnmapIoSpace((PVOID)ctx->ScpCfgBase,  ctx->ScpCfgLen);  ctx->ScpCfgBase = NULL; }
    return STATUS_SUCCESS;
}

static NTSTATUS SensDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit) {
    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = SensPrepareHardware;
    pnp.EvtDeviceReleaseHardware = SensReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, SENS_DEVICE_CONTEXT);

    WDFDEVICE device;
    NTSTATUS st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st)) {
        SensLog("DeviceAdd WdfDeviceCreate=0x%08X", st);
        return st;
    }

    PSENS_DEVICE_CONTEXT ctx = GetSensContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;
    ctx->LogInfoSramOff = 0x0019E108UL;
    KeInitializeEvent(&ctx->StopEvent, NotificationEvent, FALSE);

    // Upright portrait default (-1g along Y per Windows HID Sensor convention)
    ctx->Telemetry.AccelMg[0] = 0;
    ctx->Telemetry.AccelMg[1] = -1000;
    ctx->Telemetry.AccelMg[2] = 0;
    ctx->Telemetry.AlsLux = 250;

    ctx->Feature.ReportId = 1;
    ctx->Feature.ConnectionType = SENS_CONN_INTEGRATED;
    ctx->Feature.ReportingState = SENS_RPT_ALL_EVENTS;
    ctx->Feature.PowerState = SENS_PWR_D0_FULL;
    ctx->Feature.SensorState = SENS_STATE_READY;
    ctx->Feature.ReportIntervalMs = 50;
    ctx->Feature.MinReportIntervalMs = 20;
    ctx->Feature.ChangeSensitivity = 20;
    ctx->Feature.MaxAccel = 4000;
    ctx->Feature.MinAccel = -4000;

    ctx->AlsFeature.ReportId = 2;
    ctx->AlsFeature.ConnectionType = SENS_CONN_INTEGRATED;
    ctx->AlsFeature.ReportingState = SENS_RPT_ALL_EVENTS;
    ctx->AlsFeature.PowerState = SENS_PWR_D0_FULL;
    ctx->AlsFeature.SensorState = SENS_STATE_READY;
    ctx->AlsFeature.ReportIntervalMs = 200;
    ctx->AlsFeature.MinReportIntervalMs = 100;
    ctx->AlsFeature.ChangeSensitivityPct = 200;
    ctx->AlsFeature.MaxLux = 100000;
    ctx->AlsFeature.MinLux = 0;

    WDF_OBJECT_ATTRIBUTES lockAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&lockAttr);
    lockAttr.ParentObject = device;
    st = WdfSpinLockCreate(&lockAttr, &ctx->DataSpinLock);
    if (!NT_SUCCESS(st)) {
        SensLog("DeviceAdd SpinLock=0x%08X", st);
        return st;
    }

    DECLARE_CONST_UNICODE_STRING(dosName, L"\\DosDevices\\MT6899Sensors");
    (VOID)WdfDeviceCreateSymbolicLink(device, &dosName);

    WDF_IO_QUEUE_CONFIG qcfg;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qcfg, WdfIoQueueDispatchSequential);
    qcfg.EvtIoDeviceControl = SensEvtIoControl;
    st = WdfIoQueueCreate(device, &qcfg, WDF_NO_OBJECT_ATTRIBUTES, NULL);
    SensLog("DeviceAdd done st=0x%08X", st);
    return st;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath) {
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, SensDeviceAdd);
    NTSTATUS st = WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
    SensLog("DriverEntry st=0x%08X", st);
    return st;
}
