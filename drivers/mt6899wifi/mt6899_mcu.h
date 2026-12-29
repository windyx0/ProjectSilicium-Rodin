#ifndef _MT6899_MCU_H_
#define _MT6899_MCU_H_

#include "mt6899_wfdma.h"

#ifdef __cplusplus
extern "C" {
#endif

//
// CONNAC2x Packet/Command Constants (verified from MiCode/MTK_kernel_modules@bsp-rodin-v-oss)
//
#define WF_INIT_PKT_FT_CMD                0x2UL
#define WF_HEADER_FORMAT_NON_802_11       0x0UL
#define WF_HEADER_FORMAT_COMMAND          0x1UL
#define WF_HEADER_FORMAT_802_11_NORMAL    0x2UL
#define WF_CMD_PKT_TYPE_ID                0xA0
#define WF_CMD_PQ_ID                      0x8000
#define WF_EVENT_PKT_TYPE                 0xE000

#define WF_S2D_CMD_H2N                    0x0
#define WF_S2D_CMD_H2C                    0x2

// INIT_CMD_IDs (nic_init_cmd_event.h)
#define WF_INIT_CMD_PHY_ACTION            0x08
#define WF_INIT_CMD_FW_IMAGE_START        0x42
#define WF_INIT_EID_CMD_RESULT            0x01
#define WF_INIT_EID_PHY_ACTION            0x05

// HAL_PHY_ACTION constants (nic_init_cmd_event.h)
#define WF_PHY_ACTION_MAGIC               0x556789AAUL
#define WF_PHY_ACTION_VERSION             0x01
#define WF_PHY_ACTION_TAG_NVRAM           0
#define WF_PHY_ACTION_TAG_CAL             1
#define WF_PHY_ACTION_TAG_COM_FEM         2
#define WF_PHY_ACTION_TAG_LAA             3
#define WF_PHY_ACTION_CAL_FORCE           0x01

// Normal CMD_IDs (wsys_cmd_handler_fw.h)
#define WF_CID_BASIC_CONFIG               0x02
#define WF_CMD_SCAN_REQ_V2                0x03
#define WF_CMD_NIC_POWER_CTRL             0x04
#define WF_CMD_ADD_REMOVE_KEY             0x07
#define WF_CID_DEFAULT_KEY_ID             0x08
#define WF_CMD_SET_RX_FILTER              0x0A
#define WF_CMD_SET_DOMAIN_INFO            0x0F
#define WF_CID_BSS_ACTIVATE_CTRL          0x11
#define WF_CID_SET_BSS_INFO               0x12
#define WF_CMD_UPDATE_STA_RECORD          0x13
#define WF_CID_SET_BSS_RLM_PARAM          0x19
#define WF_CMD_SCAN_CANCEL                0x1B
#define WF_CID_CH_PRIVILEGE               0x1C
#define WF_CMD_SET_NVRAM_SETTINGS         0x48
#define WF_CMD_GET_NIC_CAPABILITY         0x80
#define WF_CMD_GET_NIC_CAPABILITY_V2      0x8A
#define WF_CMD_EXT_MAGIC                  0xED

// EXT_CMD_IDs (nic_cmd_event.h)
#define WF_EXT_CMD_SECURITY_KEY           0x10
#define WF_EXT_CMD_STAREC_UPDATE          0x25
#define WF_EXT_CMD_BSSINFO_UPDATE         0x26
#define WF_EXT_CMD_DEVINFO_UPDATE         0x2A

// EVENT_IDs (wsys_cmd_handler_fw.h)
#define WF_EVENT_NIC_CAPABILITY           0x01
#define WF_EVENT_SCAN_DONE                0x0D
#define WF_EVENT_TX_DONE                  0x0F
#define WF_EVENT_CH_PRIVILEGE             0x10
#define WF_EVENT_EXT_MAGIC                0xED
#define WF_EVENT_NIC_CAPABILITY_V2        0xEC

// MTK CIPHER_SUITE_* (include/mgmt/privacy.h)
#define WF_CIPHER_SUITE_NONE              0
#define WF_CIPHER_SUITE_WEP40             1
#define WF_CIPHER_SUITE_TKIP              2
#define WF_CIPHER_SUITE_CCMP              4
#define WF_CIPHER_SUITE_WEP104            5
#define WF_CIPHER_SUITE_BIP               6
#define WF_CIPHER_SUITE_CCMP_256          10
#define WF_CIPHER_SUITE_GCMP_128          11
#define WF_CIPHER_SUITE_GCMP_256          12

// RX PKT_TYPEs (HW_MAC_CONNAC2X_RX_DESC DW0[31:27])
#define WF_RX_PKT_TX_STATUS               0
#define WF_RX_PKT_RX_VECTOR               1
#define WF_RX_PKT_RX_DATA                 2
#define WF_RX_PKT_MSDU_REPORT             6
#define WF_RX_PKT_SW_DEFINED              7

// CONNAC2x (soc7_0) SW-defined RX packet tag in DW0[29:16] (asicConnac2xCapInit)
#define WF_RX_SW_PKT_BITMAP               0x380FUL
#define WF_RX_SW_PKT_EVENT                0x3800UL
#define WF_RX_SW_PKT_FRAME                0x3801UL

// STA Connection Types (nic_cmd_event.h)
#define WF_CONN_INFRA_STA                 ((1UL << 0) | (1UL << 16))

// RX Packet Filter flags (NDIS-style accept bits, include/wlan_oid.h:67-88)
#define WF_PARAM_PACKET_FILTER_DIRECTED       0x00000001UL
#define WF_PARAM_PACKET_FILTER_MULTICAST      0x00000002UL
#define WF_PARAM_PACKET_FILTER_ALL_MULTICAST  0x00000004UL
#define WF_PARAM_PACKET_FILTER_BROADCAST      0x00000008UL
#define WF_PARAM_PACKET_FILTER_SUPPORTED      ( \
    WF_PARAM_PACKET_FILTER_DIRECTED | \
    WF_PARAM_PACKET_FILTER_MULTICAST | \
    WF_PARAM_PACKET_FILTER_ALL_MULTICAST | \
    WF_PARAM_PACKET_FILTER_BROADCAST)

//
// Wire Structures
//
#pragma pack(push, 1)
typedef struct _WF_MAC_TXD {
    UINT32 DW0;
    UINT32 DW1;
    UINT32 DW2;
    UINT32 DW3;
    UINT32 DW4;
    UINT32 DW5;
    UINT32 DW6;
    UINT32 DW7;
} WF_MAC_TXD; // 32 bytes

typedef struct _WF_MAC_TXD_APPEND {
    UINT8  Data[32];
} WF_MAC_TXD_APPEND; // 32 bytes

typedef struct _WF_MAC_RXD {
    UINT32 DW0;
    UINT32 DW1;
    UINT32 DW2;
    UINT32 DW3;
    UINT32 DW4;
    UINT32 DW5;
} WF_MAC_RXD; // 24 bytes

typedef struct _WF_INIT_CMD_HDR {
    WF_MAC_TXD Txd;
    UINT16     u2TxByteCount;
    UINT16     u2PQ_ID;
    UINT8      ucCID;
    UINT8      ucPktTypeID;
    UINT8      ucReserved;
    UINT8      ucSeqNum;
    UINT32     u4Reserved;
    UINT32     au4D3toD7Rev[5];
} WF_INIT_CMD_HDR; // 64 bytes

typedef struct _WF_CMD_HDR {
    WF_MAC_TXD Txd;
    UINT16     u2Length;
    UINT16     u2PqId;
    UINT8      ucCID;
    UINT8      ucPktTypeID;
    UINT8      ucSetQuery;
    UINT8      ucSeqNum;
    UINT8      ucD2B0Rev;
    UINT8      ucExtenCID;
    UINT8      ucS2DIndex;
    UINT8      ucExtCmdOption;
    UINT8      ucCmdVersion;
    UINT8      ucReserved2[3];
    UINT32     au4Reserved3[4];
} WF_CMD_HDR; // 64 bytes

typedef struct _WF_EVENT_HDR {
    UINT16     u2PacketLength;
    UINT16     u2PacketType; // 0xE000
    UINT8      ucEID;
    UINT8      ucSeqNum;
    UINT8      ucEventVersion;
    UINT8      ucReserved0;
    UINT8      ucExtenEID;
    UINT8      aucReserved2[2];
    UINT8      ucS2DIndex;
} WF_EVENT_HDR; // 12 bytes

typedef struct _WF_INIT_EVENT_HDR {
    UINT16     u2RxByteCount;
    UINT16     u2PacketType; // 0xE000
    UINT8      ucEID;
    UINT8      ucSeqNum;
    UINT8      aucReserved[2];
} WF_INIT_EVENT_HDR; // 8 bytes

typedef struct _WF_INIT_CMD_WIFI_START {
    UINT32     u4Override;
    UINT32     u4Address;
} WF_INIT_CMD_WIFI_START;

typedef struct _WF_INIT_EVENT_CMD_RESULT {
    UINT8      ucStatus;
    UINT8      ucCID;
    UINT8      aucReserved[2];
} WF_INIT_EVENT_CMD_RESULT;

typedef struct _WF_PHY_ACTION_TLV_HDR {
    UINT32     u4MagicNum;
    UINT8      ucTagNums;
    UINT8      ucVersion;
    UINT16     u2BufLength;
} WF_PHY_ACTION_TLV_HDR;

typedef struct _WF_PHY_ACTION_TLV {
    UINT16     u2Tag;
    UINT16     u2Length;
} WF_PHY_ACTION_TLV;

typedef struct _WF_PHY_ACTION_CAL {
    UINT8      ucCmd;
    UINT8      ucCalSaveResult;
    UINT8      ucSkipCal;
    UINT8      ucReserved;
} WF_PHY_ACTION_CAL;

typedef struct _WF_PHY_ACTION_COM_FEM {
    UINT32     tag_fem_info_id;
    UINT32     pin_count;
    UCHAR      pin_data[32 * 3];
} WF_PHY_ACTION_COM_FEM; // 104 bytes (0x68)

typedef struct _WF_PHY_ACTION_LAA {
    UINT32     chip_id;
    UINT32     count;
    UCHAR      pin_data[8 * 4];
} WF_PHY_ACTION_LAA; // 40 bytes (0x28)

typedef struct _WF_INIT_EVENT_PHY_ACTION_RSP {
    UINT8      ucEvent;
    UINT8      ucStatus;
    UINT8      aucReserved[2];
    UINT32     u4EmiAddress;
    UINT32     u4EmiLength;
} WF_INIT_EVENT_PHY_ACTION_RSP; // 12 bytes

typedef struct _WF_CMD_SUBBAND_INFO {
    UINT8      ucRegClass;
    UINT8      ucBand;
    UINT8      ucChannelSpan;
    UINT8      ucFirstChannelNum;
    UINT8      ucNumChannels;
    UINT8      fgDfs;
    UINT8      aucReserved[2];
} WF_CMD_SUBBAND_INFO; // 8 bytes

typedef struct _WF_CMD_SET_DOMAIN_INFO {
    UINT16              u2CountryCode;
    UINT16              u2IsSetPassiveScan;
    WF_CMD_SUBBAND_INFO rSubBand[6];
    UINT8               uc2G4Bandwidth;
    UINT8               uc5GBandwidth;
    UINT8               aucReserved[2];
} WF_CMD_SET_DOMAIN_INFO_T; // 56 bytes (0x38)

typedef struct _WF_CMD_BASIC_CONFIG {
    UINT8      ucNative80211;
    UINT16     u2RxLength;
    UINT8      ucReserved0;
    UINT16     u2RxChecksum;
    UINT16     u2TxChecksum;
    UINT8      aucReserved2[4];
} WF_CMD_BASIC_CONFIG; // 12 bytes

typedef struct _WF_CMD_RX_FILTER {
    UINT32     u4RxPacketFilter;
    UINT8      aucReserved[64];
} WF_CMD_RX_FILTER;

// CMD_BSS_ACTIVATE_CTRL (include/nic_cmd_event.h, 12 bytes)
typedef struct _WF_CMD_BSS_ACTIVATE_CTRL {
    UINT8      ucBssIndex;
    UINT8      ucActive;
    UINT8      ucNetworkType;     // 0 = NETWORK_TYPE_AIS
    UINT8      ucOwnMacAddrIndex;
    UINT8      aucBssMacAddr[6];
    UINT8      ucBMCWlanIndex;
    UINT8      ucMldLinkIdx;
} WF_CMD_BSS_ACTIVATE_CTRL;

// CMD_CH_PRIVILEGE (include/nic_cmd_event.h:2510, 24 bytes)
typedef struct _WF_CMD_CH_PRIVILEGE {
    UINT8      ucBssIndex;
    UINT8      ucTokenID;
    UINT8      ucAction;          // 0 = REQ, 1 = ABORT
    UINT8      ucPrimaryChannel;
    UINT8      ucRfSco;           // 0 = SCN
    UINT8      ucRfBand;          // 1 = 2.4G, 2 = 5G
    UINT8      ucRfChannelWidth;  // 0 = 20 MHz
    UINT8      ucRfCenterFreqSeg1;
    UINT8      ucRfCenterFreqSeg2;
    UINT8      ucReqType;         // 0 = CH_REQ_TYPE_JOIN
    UINT8      ucDBDCBand;
    UINT8      aucReserved;
    UINT32     u4MaxInterval;     // ms
    UINT8      aucReserved2[8];
} WF_CMD_CH_PRIVILEGE;

// CMD_SET_BSS_RLM_PARAM (include/wsys_cmd_handler_fw.h:839, 22 bytes)
typedef struct _WF_CMD_SET_BSS_RLM_PARAM {
    UINT8      ucBssIndex;
    UINT8      ucRfBand;
    UINT8      ucPrimaryChannel;
    UINT8      ucRfSco;
    UINT8      ucErpProtectMode;
    UINT8      ucHtProtectMode;
    UINT8      ucGfOperationMode;
    UINT8      ucTxRifsMode;
    UINT16     u2HtOpInfo3;
    UINT16     u2HtOpInfo2;
    UINT8      ucHtOpInfo1;
    UINT8      ucUseShortPreamble;
    UINT8      ucUseShortSlotTime;
    UINT8      ucVhtChannelWidth;
    UINT8      ucVhtChannelFrequencyS1;
    UINT8      ucVhtChannelFrequencyS2;
    UINT16     u2VhtBasicMcsSet;
    UINT8      ucTxNss;
    UINT8      ucRxNss;
} WF_CMD_SET_BSS_RLM_PARAM;

// CMD_SET_BSS_INFO (include/wsys_cmd_handler_fw.h:936, HE_OP_BYTE_NUM=3, 120 bytes with arm64 tail pad)
typedef struct _WF_CMD_SET_BSS_INFO {
    UINT8      ucBssIndex;
    UINT8      ucConnectionState;
    UINT8      ucCurrentOPMode;
    UINT8      ucSSIDLen;
    UINT8      aucSSID[32];
    UINT8      aucBSSID[6];
    UINT8      ucIsQBSS;
    UINT8      ucVersion;
    UINT16     u2OperationalRateSet;
    UINT16     u2BSSBasicRateSet;
    UINT8      ucStaRecIdxOfAP;
    UINT8      aucPadding0[1];
    UINT16     u2HwDefaultFixedRateCode;
    UINT8      ucNonHTBasicPhyType;
    UINT8      ucAuthMode;
    UINT8      ucEncStatus;
    UINT8      ucPhyTypeSet;
    UINT8      ucWapiMode;
    UINT8      ucIsApMode;
    UINT8      ucBMCWlanIndex;
    UINT8      ucHiddenSsidMode;
    UINT8      ucDisconnectDetectThreshold;
    UINT8      ucIotApAct;
    UINT8      aucPadding1[2];
    UINT32     u4PrivateData;
    WF_CMD_SET_BSS_RLM_PARAM rBssRlmParam; // offset 68, size 22
    UINT8      ucDBDCBand;                 // offset 90
    UINT8      ucWmmSet;
    UINT8      ucDBDCAction;
    UINT8      ucNss;
    UINT8      aucPadding2[2];
    UINT8      ucHeOpParams[3];            // HE_OP_BYTE_NUM = 3
    UINT8      ucBssColorInfo;
    UINT16     u2HeBasicMcsSet;
    UINT8      ucMaxBSSIDIndicator;
    UINT8      ucMBSSIDIndex;
    UINT64     u8IotApAct;                 // offset 104
    UINT8      aucPadding[4];              // offset 112
    UINT8      aucTailPad[4];              // arm64 align-8 tail pad -> 120 B
} WF_CMD_SET_BSS_INFO;

// CMD_UPDATE_STA_RECORD (CID 0x13, verified 204 B = 0xCC from cnmStaSendUpdateCmd in wlan_drv_gen4m_6899.ko)
typedef struct _WF_CMD_UPDATE_STA_RECORD {
    UINT8      ucIndex;                  // +0x00
    UINT8      ucStaType;                // +0x01: 0x41 = STA_TYPE_LEGACY_AP
    UINT8      aucMacAddr[6];            // +0x02
    UINT16     u2AssocId;                // +0x08
    UINT16     u2ListenInterval;         // +0x0A
    UINT8      ucBssIndex;               // +0x0C
    UINT8      ucDesiredPhyTypeSet;      // +0x0D: 0x07 (2.4G) / 0x0F (5G)
    UINT16     u2DesiredNonHTRateSet;    // +0x0E: 0x0FFF (2.4G) / 0x0FF0 (5G)
    UINT16     u2BSSBasicRateSet;        // +0x10: 0x000F (2.4G) / 0x0150 (5G)
    UINT8      ucIsQoS;                  // +0x12
    UINT8      ucIsUapsdSupported;       // +0x13
    UINT8      ucStaState;               // +0x14: 0 = STA_STATE_1, 1 = STATE_2, 2 = STATE_3
    UINT8      ucMcsSet;                 // +0x15: 0xFF
    UINT8      ucSupMcs32;               // +0x16
    UINT8      aucReserved1[1];          // +0x17
    UINT8      aucRxMcsBitmask[10];      // +0x18
    UINT16     u2RxHighestSupportedRate; // +0x22
    UINT32     u4TxRateInfo;             // +0x24
    UINT16     u2HtCapInfo;              // +0x28
    UINT16     u2HtExtendedCap;          // +0x2A
    UINT32     u4TxBeamformingCap;       // +0x2C
    UINT8      ucAmpduParam;             // +0x30
    UINT8      ucAselCap;                // +0x31
    UINT8      ucRCPI;                   // +0x32
    UINT8      ucNeedResp;               // +0x33
    UINT8      ucUapsdAc;                // +0x34
    UINT8      ucUapsdSp;                // +0x35
    UINT8      ucWlanIndex;              // +0x36: 1
    UINT8      ucWlanIndex2;             // +0x37: 0xFF
    UINT32     u4VhtCapInfo;             // +0x38
    UINT16     u2VhtRxMcsMap;            // +0x3C
    UINT16     u2VhtRxHighestSupportedDataRate; // +0x3E
    UINT16     u2VhtTxMcsMap;            // +0x40
    UINT16     u2VhtTxHighestSupportedDataRate; // +0x42
    UINT8      ucAmpduFactorOrOpMode;    // +0x44: default 3 (cnmStaSendUpdateCmd @ 0x15aef8)
    UINT8      ucVhtOpMode;              // +0x45
    UINT8      aucReserved3[4];          // +0x46..+0x49
    UINT16     u2CapInfo;                // +0x4A
    UINT8      fgTxAmpduEn;              // +0x4C
    UINT8      fgRxAmpduEn;              // +0x4D
    UINT8      aucReserved4a[14];        // +0x4E..+0x5B
    UINT8      ucTxBaSize;               // +0x5C (non-HE: 64)
    UINT8      ucRxBaSize;               // +0x5D (non-HE: 64)
    UINT8      aucReserved4b[34];        // +0x5E..+0x7F
    UINT8      fgTxAmsduInAmpdu;         // +0x80
    UINT8      fgRxAmsduInAmpdu;         // +0x81
    UINT8      aucReserved4c[2];         // +0x82..+0x83
    UINT32     u4MaxAmpduLen;            // +0x84: 11454 (0x2CBE)
    UINT8      aucReserved4d[68];        // +0x88..+0xCB
} WF_CMD_UPDATE_STA_RECORD_T;

// CMD_802_11_KEY (include/wsys_cmd_handler_fw.h:803, 64 bytes)
typedef struct _WF_CMD_802_11_KEY {
    UINT8      ucAddRemove;       // 1 = add, 0 = remove
    UINT8      ucTxKey;           // 1 = TX key
    UINT8      ucKeyType;         // 0 = group, 1 = pairwise
    UINT8      ucIsAuthenticator; // 0 = STA
    UINT8      aucPeerAddr[6];
    UINT8      ucBssIdx;
    UINT8      ucAlgorithmId;     // WF_CIPHER_SUITE_*
    UINT8      ucKeyId;
    UINT8      ucKeyLen;
    UINT8      ucWlanIndex;       // 1 = pairwise AP, 2 = BMC group
    UINT8      ucMgmtProtection;
    UINT8      aucKeyMaterial[32];
    UINT8      aucKeyRsc[16];
} WF_CMD_802_11_KEY;

// CMD_DEFAULT_KEY_ID (include/wsys_cmd_handler_fw.h:819, 4 bytes)
typedef struct _WF_CMD_DEFAULT_KEY_ID {
    UINT8      ucBssIdx;
    UINT8      ucKeyId;
    UINT8      ucUnicast;
    UINT8      ucMulticast;
} WF_CMD_DEFAULT_KEY_ID;

typedef struct _WF_PARAM_SSID {
    UINT32     u4SsidLen;
    UINT8      aucSsid[32];
} WF_PARAM_SSID;

typedef struct _WF_CHANNEL_INFO {
    UINT8      ucBand;          // 1 = 2.4G, 2 = 5G
    UINT8      ucChannelNum;
} WF_CHANNEL_INFO;

typedef struct _WF_CMD_DEVINFO_UPDATE {
    UINT8      ucOwnMacIdx;
    UINT8      ucReserve;
    UINT16     u2TotalElementNum;
    UINT32     u4Reserve;
    // followed by WF_DEVINFO_ACTIVE
} WF_CMD_DEVINFO_UPDATE;

typedef struct _WF_DEVINFO_ACTIVE {
    UINT16     u2Tag;           // 0x00
    UINT16     u2Length;        // sizeof - 4 = 12
    UINT8      ucActive;
    UINT8      ucDbdcIdx;
    UINT8      aucOwnMacAddr[6];
    UINT8      aucReserve[4];
} WF_DEVINFO_ACTIVE;

typedef struct _WF_CMD_BSSINFO_UPDATE {
    UINT8      ucBssIndex;
    UINT8      ucReserve;
    UINT16     u2TotalElementNum;
    UINT32     u4Reserve;
} WF_CMD_BSSINFO_UPDATE;

typedef struct _WF_BSSINFO_OWN_DEV {
    UINT16     u2Tag;           // 0x00
    UINT16     u2Length;        // 12
    UINT8      ucHwBSSIndex;
    UINT8      ucOwnMacIdx;
    UINT8      aucReserve[2];
    UINT32     u4ConnectionType;
    UINT32     u4Reserved;
} WF_BSSINFO_OWN_DEV;

typedef struct _WF_BSSINFO_BASIC {
    UINT16     u2Tag;           // 0x01
    UINT16     u2Length;        // 20
    UINT32     u4NetworkType;
    UINT8      ucActive;
    UINT8      ucReserve0;
    UINT16     u2BcnInterval;
    UINT8      aucBSSID[6];
    UINT8      ucWmmIdx;
    UINT8      ucDtimPeriod;
    UINT8      ucBcMcWlanidx;
    UINT8      ucCipherSuit;
    UINT8      aucReserve[6];
} WF_BSSINFO_BASIC;

typedef struct _WF_CMD_STAREC_UPDATE {
    UINT8      ucBssIndex;
    UINT8      ucWlanIdx;
    UINT16     u2TotalElementNum;
    UINT8      ucAppendCmdTLV;
    UINT8      ucMuarIdx;
    UINT8      aucReserve[2];
} WF_CMD_STAREC_UPDATE;

typedef struct _WF_STAREC_COMMON {
    UINT16     u2Tag;           // 0x00
    UINT16     u2Length;        // 16
    UINT32     u4ConnectionType;
    UINT8      ucConnectionState;
    UINT8      ucIsQBSS;
    UINT16     u2AID;
    UINT8      aucPeerMacAddr[6];
    UINT16     u2ExtraInfo;
} WF_STAREC_COMMON;

typedef struct _WF_CMD_SCAN_REQ_V2 {
    UINT8            ucSeqNum;              // 0x000
    UINT8            ucBssIndex;            // 0x001
    UINT8            ucScanType;            // 0x002: 0 = passive, 1 = active
    UINT8            ucSSIDType;            // 0x003: BIT(0) wildcard, BIT(2) specific
    UINT8            ucSSIDNum;             // 0x004
    UINT8            ucNumProbeReq;         // 0x005
    UINT8            ucScnFuncMask;         // 0x006
    UINT8            auVersion[1];          // 0x007: must be 1
    WF_PARAM_SSID    arSSID[4];             // 0x008 (144 B)
    UINT16           u2ProbeDelayTime;      // 0x098
    UINT16           u2ChannelDwellTime;    // 0x09A
    UINT16           u2TimeoutValue;        // 0x09C
    UINT8            ucChannelType;         // 0x09E: 0 = full, 4 = SCAN_CHANNEL_SPECIFIED
    UINT8            ucChannelListNum;      // 0x09F
    WF_CHANNEL_INFO  arChannelList[32];     // 0x0A0 (64 B)
    UINT16           u2IELen;               // 0x0E0
    UINT8            aucIE[600];            // 0x0E2 (600 B)
    UINT8            ucChannelListExtNum;   // 0x33A
    UINT8            ucSSIDExtNum;          // 0x33B
    UINT16           u2ChannelMinDwellTime; // 0x33C
    WF_CHANNEL_INFO  arChannelListExtend[32]; // 0x33E (64 B)
    UINT8            aucPadAlign0[2];       // 0x37E: ARM64 C ABI align pad
    WF_PARAM_SSID    arSSIDExtend[6];       // 0x380 (216 B)
    UINT8            aucBSSID[6];           // 0x458 (1112)
    UINT8            aucRandomMac[6];       // 0x45E
    UINT8            aucExtBSSID[4][6];     // 0x464 (24 B)
    UINT8            ucShortSSIDNum;        // 0x47C
    UINT8            ucBssidMatchCh[4];     // 0x47D
    UINT8            ucBssidMatchSsidInd[4]; // 0x481
    UINT8            aucPadding_1[3];       // 0x485
    UINT32           u4ScnFuncMaskExtend;   // 0x488
    UINT8            ucScnSourceMask;       // 0x48C: ENUM_SCN_NORMAL = BIT(0)
    UINT8            aucPadAlign1[1];       // 0x48D: ARM64 C ABI align pad
    UINT16           u2OpChStayTimeMs;      // 0x48E
    UINT8            ucDfsChDwellTimeMs;    // 0x490
    UINT8            ucPerScanChannelCnt;   // 0x491
    UINT8            aucPadding_3[19];      // 0x492
    UINT8            aucTailPad[3];         // 0x4A5: ARM64 C ABI tail pad -> 0x4A8
} WF_CMD_SCAN_REQ_V2_T; // 1192 bytes (0x4A8)

typedef struct _WF_DOT11_HDR {
    UINT16 FrameControl;
    UINT16 Duration;
    UINT8  Addr1[6];
    UINT8  Addr2[6];
    UINT8  Addr3[6];
    UINT16 SeqCtrl;
} WF_DOT11_HDR;
#pragma pack(pop)

static_assert(sizeof(WF_PHY_ACTION_COM_FEM) == 104, "WF_PHY_ACTION_COM_FEM must be 104 bytes");
static_assert(sizeof(WF_PHY_ACTION_LAA) == 40, "WF_PHY_ACTION_LAA must be 40 bytes");
static_assert(sizeof(WF_CMD_BASIC_CONFIG) == 12, "WF_CMD_BASIC_CONFIG size mismatch");
static_assert(sizeof(WF_CMD_SET_DOMAIN_INFO_T) == 56, "WF_CMD_SET_DOMAIN_INFO_T must be 56 bytes");
static_assert(sizeof(WF_CMD_SCAN_REQ_V2_T) == 1192, "CMD_SCAN_REQ_V2 must be 1192 bytes");
static_assert(FIELD_OFFSET(WF_CMD_SCAN_REQ_V2_T, aucBSSID) == 1112, "aucBSSID offset must be 1112");
static_assert(FIELD_OFFSET(WF_CMD_SCAN_REQ_V2_T, ucScnSourceMask) == 0x48C, "ucScnSourceMask offset must be 0x48C");
static_assert(sizeof(WF_CMD_UPDATE_STA_RECORD_T) == 204, "WF_CMD_UPDATE_STA_RECORD_T must be 204 bytes");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, ucWlanIndex) == 0x36, "ucWlanIndex offset must be 0x36");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, u4VhtCapInfo) == 0x38, "u4VhtCapInfo offset must be 0x38");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, u2VhtRxMcsMap) == 0x3C, "u2VhtRxMcsMap offset must be 0x3C");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, u2VhtTxMcsMap) == 0x40, "u2VhtTxMcsMap offset must be 0x40");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, ucAmpduFactorOrOpMode) == 0x44, "ucAmpduFactorOrOpMode offset must be 0x44");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, ucVhtOpMode) == 0x45, "ucVhtOpMode offset must be 0x45");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, u2CapInfo) == 0x4A, "u2CapInfo offset must be 0x4A");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, fgTxAmpduEn) == 0x4C, "fgTxAmpduEn offset must be 0x4C");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, fgRxAmpduEn) == 0x4D, "fgRxAmpduEn offset must be 0x4D");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, ucTxBaSize) == 0x5C, "ucTxBaSize offset must be 0x5C");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, ucRxBaSize) == 0x5D, "ucRxBaSize offset must be 0x5D");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, fgTxAmsduInAmpdu) == 0x80, "fgTxAmsduInAmpdu offset must be 0x80");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, fgRxAmsduInAmpdu) == 0x81, "fgRxAmsduInAmpdu offset must be 0x81");
static_assert(FIELD_OFFSET(WF_CMD_UPDATE_STA_RECORD_T, u4MaxAmpduLen) == 0x84, "u4MaxAmpduLen offset must be 0x84");

//
// BSS Scan Cache Entry
//
#define WF_MAX_BSS_CACHE              64
#define WF_MAX_BEACON_FRAME           1024

typedef struct _WF_BSS_CACHE_ENTRY {
    BOOLEAN Valid;
    UCHAR   Bssid[6];
    UCHAR   Ssid[32];
    UCHAR   SsidLen;
    UCHAR   Channel;
    UCHAR   Band;         // 1 = 2.4G, 2 = 5G
    INT32   RssiDbm;
    UINT16  BeaconInterval;
    UINT16  Capability;
    BOOLEAN IsProbeResp;
    ULONG   FrameLen;
    UCHAR   Frame[WF_MAX_BEACON_FRAME];
    LARGE_INTEGER Timestamp;
} WF_BSS_CACHE_ENTRY;

//
// Software RX Data Ring (from DPC -> NetAdapterCx RX queue)
//
#define WF_SW_RX_QUEUE_CAP            512
#define WF_MAX_ETH_FRAME              1600

typedef struct _WF_AP_CAP_INFO {
    BOOLEAN HasHt;
    UINT16  HtCapInfo;
    UCHAR   HtAmpduParam;
    UCHAR   HtMcs0;
    UCHAR   HtMcs1;
    UINT16  HtExtCap;
    BOOLEAN HasHtOp;
    UCHAR   RfSco;         // 0=SCN, 1=SCA, 3=SCB
    UCHAR   HtOpInfo1;
    UINT16  HtOpInfo2;
    UINT16  HtOpInfo3;
    BOOLEAN HasVht;
    UINT32  VhtCapInfo;
    UINT16  VhtRxMcsMap;
    UINT16  VhtRxHighest;
    UINT16  VhtTxMcsMap;
    UINT16  VhtTxHighest;
    BOOLEAN HasVhtOp;
    UCHAR   VhtChWidth;    // 0=20/40MHz, 1=80MHz
    UCHAR   VhtSeg0;       // 80MHz center channel (e.g. 42)
    UINT16  VhtBasicMcs;
    UCHAR   Nss;           // 1 or 2
    UCHAR   PhyTypeSet;    // BIT(4)=HT, BIT(5)=VHT
    UINT32  LinkSpeedKbps; // e.g. 866700 / 433300 / 300000 / 144400
} WF_AP_CAP_INFO;

typedef struct _WF_SW_RX_PKT {
    ULONG Len;
    UCHAR Protected;
    UCHAR Data[WF_MAX_ETH_FRAME];
} WF_SW_RX_PKT;

//
// MCU & Wi-Fi Protocol Context
//
typedef VOID (*PFN_WF_SCAN_DONE_CB)(_In_ PVOID Context);
typedef VOID (*PFN_WF_AUTH_ASSOC_CB)(_In_ PVOID Context, _In_ BOOLEAN IsAssoc, _In_ UINT16 StatusCode, _In_reads_bytes_(FrameLen) const UCHAR *Frame, _In_ ULONG FrameLen);
typedef VOID (*PFN_WF_DEAUTH_CB)(_In_ PVOID Context, _In_ UINT16 Reason);

typedef struct _WF_MCU_CTX {
    PWIFI_HW_REGS  Hw;
    PWF_WFDMA_CTX  Dma;

    UCHAR          MacAddr[6];
    UCHAR          NvramBuf[6146];
    ULONG          NvramLen;

    BOOLEAN        FwReady;
    BOOLEAN        DevInfoActive;
    UCHAR          CmdSeqNum;
    KSPIN_LOCK     SeqLock;
    KMUTEX         CmdLock;

    // Synchronous MCU command response waiter
    KEVENT         EvtArrived;
    BOOLEAN        WaitingEvt;
    UCHAR          WaitEid;
    UCHAR          WaitSeq;
    BOOLEAN        WaitIsInit;
    UCHAR          RespBuf[1600];
    ULONG          RespLen;

    // Active scan state
    KSPIN_LOCK     BssLock;
    WF_BSS_CACHE_ENTRY BssCache[WF_MAX_BSS_CACHE];
    ULONG          BssCount;
    volatile LONG  ScanInProgress;
    UCHAR          ScanSeqNum;

    // Connection state
    BOOLEAN        Connected;
    BOOLEAN        WmBssConnected;
    BOOLEAN        PairwiseKeyInstalled;
    UCHAR          LastMgmtQIdx;
    UCHAR          TargetBssid[6];
    UCHAR          TargetChannel;
    UCHAR          TargetBand;
    UCHAR          ChPrivToken;
    KEVENT         ChPrivEvent;
    KEVENT         AuthEvent;
    KEVENT         AssocEvent;
    UINT16         LastAuthStatus;
    UINT16         LastAssocStatus;
    UCHAR          LastAssocReq[512];
    ULONG          LastAssocReqLen;
    UCHAR          LastAssocResp[768];
    ULONG          LastAssocRespLen;
    WF_AP_CAP_INFO ApCap;

    // Software RX 802.3 packet FIFO (DPC -> NetAdapterCx)
    KSPIN_LOCK     RxFifoLock;
    WF_SW_RX_PKT   RxFifo[WF_SW_RX_QUEUE_CAP];
    ULONG          RxHead;
    ULONG          RxTail;
    ULONG          RxCount;

    // Stats
    ULONG64        TxPackets;
    ULONG64        RxPackets;
    ULONG64        BeaconCount;
    ULONG64        EvtCount;

    // Lockless RX diagnostics (logged at PASSIVE_LEVEL)
    volatile LONG  RxEvtTotal;
    volatile LONG  RxDataTotal;
    volatile LONG  RxTxDoneTotal;
    volatile LONG  RxOtherTotal;
    volatile LONG  ScanDoneEvtCount;
    volatile LONG  LastEvtIdx;
    UCHAR          LastEvtEids[16];
    UCHAR          LastEvtSeqs[16];
    ULONG          LastRxDataDw0;
    ULONG          LastRxDataDw1;
    ULONG          LastRxDataDw2;
    ULONG          LastRxDataDw3;
    ULONG          LastRxDataLen;
    UINT16         LastRxDataFc;
    UCHAR          LastRxDataHdrTran;
    UCHAR          LastRxDataCh;
    ULONG          LastRxDataHdrOff;
    UCHAR          LastRxDataSample[16];
    ULONG          LastTxFreeDw0;
    ULONG          LastTxFreeDw1;
    ULONG          LastTxFreeDw2;
    ULONG          LastTxFreeDw3;
    volatile LONG  RxEapolCount;
    volatile LONG  NextMgmtSn;
    volatile LONG  NextMgmtPid;
    volatile LONG  LastTxDoneIdx;
    ULONG          LastTxDoneLens[8];
    UCHAR          LastTxDoneRaw[8][32];
    volatile LONG  TxEapolCount;
    volatile LONG  LastTxDoneEvtIdx;
    ULONG          LastTxDoneEvtLens[8];
    UCHAR          LastTxDoneEvtRaw[8][32];
    volatile LONG  LastFwDbgIdx;
    ULONG          LastFwDbgLens[8];
    CHAR           LastFwDbgStr[8][128];

    // Lockless post-connect RX/TX/EAPOL diagnostics (captured at DISPATCH_LEVEL, dumped at PASSIVE_LEVEL)
    volatile LONG  PostConnActive;
    volatile LONG  DiagRxIdx;
    ULONG          DiagRxRing[16];
    ULONG          DiagRxLen[16];
    ULONG          DiagRxHdrOff[16];
    ULONG          DiagRxPayLen[16];
    UCHAR          DiagRxHdrTran[16];
    UCHAR          DiagRxCh[16];
    UINT16         DiagRxFc[16];
    ULONG          DiagRxDw[16][4];
    UCHAR          DiagRxSample[16][32];
    volatile LONG  DiagDeauthCount;
    UINT16         DiagLastDeauthReason;
    volatile LONG  DiagEapolRxIdx;
    ULONG          DiagEapolRxLen[8];
    UCHAR          DiagEapolRxHdrTran[8];
    UCHAR          DiagEapolRxRaw[8][32];
    volatile LONG  DiagTxIdx;
    ULONG          DiagTxLen[8];
    UINT16         DiagTxEthType[8];
    ULONG          DiagTxSt[8];
    ULONG          DiagTxCidx[8];
    ULONG          DiagTxDidx[8];
    UCHAR          DiagTxRaw[8][24];
    volatile LONG  DiagRxPopCount;
    volatile LONG  DiagRxLastLen;
    volatile LONG  DiagRxNotifySeen;
    volatile LONG  DiagTxPopCount;
    volatile LONG  DiagTxSkipConn;

    // Optional upper-layer callbacks
    PVOID                  UpperCtx;
    PFN_WF_SCAN_DONE_CB    OnScanDone;
    PFN_WF_DEAUTH_CB       OnDeauth;

    // Runtime TX token / RX drop diagnostics
    LONG           NextMsduId;
    volatile LONG  TxTokensFreedPending;
    volatile LONG  RxFifoDropCount;
    ULONG          LastMsduRepVer;
    ULONG          LastMsduRepCnt;
    ULONG          LastMsduRepFirstTok;
} WF_MCU_CTX, *PWF_MCU_CTX;

static VOID WfMcuLoadNvram(_Inout_ PWF_MCU_CTX Mcu) {
    // Factory MAC verified from live device /mnt/vendor/nvdata/APCFG/APRDEB/WIFI
    static const UCHAR kFallbackMac[6] = { 0x3C, 0xAF, 0xB7, 0x32, 0xF2, 0x35 };
    RtlCopyMemory(Mcu->MacAddr, kFallbackMac, 6);
    Mcu->NvramLen = 0;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;

    UNICODE_STRING path;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK iosb;
    RtlInitUnicodeString(&path, L"\\SystemRoot\\System32\\drivers\\mt6899wifi_nvram.bin");
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    HANDLE hFile = NULL;
    NTSTATUS st = ZwCreateFile(
        &hFile,
        GENERIC_READ | SYNCHRONIZE,
        &oa,
        &iosb,
        NULL,
        FILE_ATTRIBUTE_NORMAL,
        FILE_SHARE_READ,
        FILE_OPEN,
        FILE_SYNCHRONOUS_IO_NONALERT,
        NULL,
        0
    );
    if (NT_SUCCESS(st)) {
        LARGE_INTEGER off;
        off.QuadPart = 0;
        st = ZwReadFile(hFile, NULL, NULL, NULL, &iosb, Mcu->NvramBuf, sizeof(Mcu->NvramBuf), &off, NULL);
        if (NT_SUCCESS(st) && iosb.Information >= 10) {
            Mcu->NvramLen = (ULONG)iosb.Information;
            const UCHAR *m = &Mcu->NvramBuf[4];
            if ((m[0] | m[1] | m[2] | m[3] | m[4] | m[5]) != 0 && (m[0] & 1) == 0) {
                RtlCopyMemory(Mcu->MacAddr, m, 6);
            }
            WifiLog("NVRAM loaded: %lu B, MAC=%02X:%02X:%02X:%02X:%02X:%02X",
                Mcu->NvramLen,
                Mcu->MacAddr[0], Mcu->MacAddr[1], Mcu->MacAddr[2],
                Mcu->MacAddr[3], Mcu->MacAddr[4], Mcu->MacAddr[5]);
        }
        ZwClose(hFile);
    } else {
        WifiLog("NVRAM not found (0x%08X); using factory fallback MAC=%02X:%02X:%02X:%02X:%02X:%02X",
            st,
            Mcu->MacAddr[0], Mcu->MacAddr[1], Mcu->MacAddr[2],
            Mcu->MacAddr[3], Mcu->MacAddr[4], Mcu->MacAddr[5]);
    }
}

static UCHAR WfMcuNextSeq(_Inout_ PWF_MCU_CTX Mcu) {
    KIRQL old;
    KeAcquireSpinLock(&Mcu->SeqLock, &old);
    UCHAR seq = ++Mcu->CmdSeqNum;
    if (seq == 0) seq = ++Mcu->CmdSeqNum;
    KeReleaseSpinLock(&Mcu->SeqLock, old);
    return seq;
}

static VOID WfMcuParseBeaconOrProbe(
    _Inout_ PWF_MCU_CTX Mcu,
    _In_reads_bytes_(Len) const UCHAR *Frame,
    _In_ ULONG Len,
    _In_ UCHAR HwCh,
    _In_ INT32 RssiDbm,
    _In_ BOOLEAN IsProbeResp
) {
    if (Len < 36) return;
    const UCHAR *bssid = Frame + 16;
    UINT16 bcnInt = (UINT16)(Frame[32] | (Frame[33] << 8));
    UINT16 cap = (UINT16)(Frame[34] | (Frame[35] << 8));

    UCHAR ssid[32] = { 0 };
    UCHAR ssidLen = 0;
    UCHAR dsCh = 0;
    UCHAR htCh = 0;

    ULONG maxLen = (Len > WF_MAX_BEACON_FRAME) ? WF_MAX_BEACON_FRAME : Len;
    ULONG pos = 36;
    while (pos + 2 <= maxLen) {
        UCHAR eid = Frame[pos];
        UCHAR elen = Frame[pos + 1];
        if (pos + 2 + elen > maxLen) break;
        const UCHAR *eval = Frame + pos + 2;
        if (eid == 0 && elen <= 32) {
            RtlCopyMemory(ssid, eval, elen);
            ssidLen = elen;
        } else if (eid == 3 && elen == 1 && eval[0] > 0) {
            dsCh = eval[0];
        } else if (eid == 61 && elen >= 1 && eval[0] > 0) {
            htCh = eval[0];
        }
        pos += 2 + elen;
    }
    UCHAR ch = dsCh ? dsCh : (htCh ? htCh : HwCh);
    if (ch == 0) ch = 1;
    UCHAR band = (ch > 14) ? 2 : 1;

    KIRQL old;
    KeAcquireSpinLock(&Mcu->BssLock, &old);
    LONG slot = -1;
    for (ULONG i = 0; i < WF_MAX_BSS_CACHE; i++) {
        if (Mcu->BssCache[i].Valid && RtlCompareMemory(Mcu->BssCache[i].Bssid, bssid, 6) == 6) {
            slot = (LONG)i;
            break;
        }
    }
    if (slot < 0) {
        if (Mcu->BssCount < WF_MAX_BSS_CACHE) {
            slot = (LONG)Mcu->BssCount++;
        } else {
            slot = 0;
        }
    }
    WF_BSS_CACHE_ENTRY *e = &Mcu->BssCache[slot];
    e->Valid = TRUE;
    RtlCopyMemory(e->Bssid, bssid, 6);
    if (ssidLen > 0 || e->SsidLen == 0) {
        RtlZeroMemory(e->Ssid, 32);
        if (ssidLen > 0) RtlCopyMemory(e->Ssid, ssid, ssidLen);
        e->SsidLen = ssidLen;
    }
    e->Channel = ch;
    e->Band = band;
    e->RssiDbm = RssiDbm;
    e->BeaconInterval = bcnInt;
    e->Capability = cap;
    e->IsProbeResp = IsProbeResp;
    ULONG copyLen = (pos >= 36) ? pos : maxLen;
    RtlCopyMemory(e->Frame, Frame, copyLen);
    e->FrameLen = copyLen;
    KeQuerySystemTime(&e->Timestamp);
    KeReleaseSpinLock(&Mcu->BssLock, old);

    InterlockedIncrement64((volatile LONG64 *)&Mcu->BeaconCount);
}

static VOID WfMcuPushRxEth(_Inout_ PWF_MCU_CTX Mcu, _In_reads_bytes_(Len) const UCHAR *Data, _In_ ULONG Len, _In_ UCHAR Protected) {
    if (Len < 14 || Len > WF_MAX_ETH_FRAME) return;
    KIRQL old;
    KeAcquireSpinLock(&Mcu->RxFifoLock, &old);
    if (Mcu->RxCount < WF_SW_RX_QUEUE_CAP) {
        WF_SW_RX_PKT *p = &Mcu->RxFifo[Mcu->RxTail];
        p->Len = Len;
        p->Protected = Protected;
        RtlCopyMemory(p->Data, Data, Len);
        Mcu->RxTail = (Mcu->RxTail + 1) % WF_SW_RX_QUEUE_CAP;
        Mcu->RxCount++;
        Mcu->RxPackets++;
    } else {
        InterlockedIncrement(&Mcu->RxFifoDropCount);
    }
    KeReleaseSpinLock(&Mcu->RxFifoLock, old);
}

static BOOLEAN WfMcuPopRxEth(_Inout_ PWF_MCU_CTX Mcu, _Out_writes_bytes_(MaxLen) PUCHAR OutBuf, _In_ ULONG MaxLen, _Out_ PULONG OutLen, _Out_opt_ PUCHAR OutProtected) {
    KIRQL old;
    KeAcquireSpinLock(&Mcu->RxFifoLock, &old);
    if (Mcu->RxCount == 0) {
        KeReleaseSpinLock(&Mcu->RxFifoLock, old);
        *OutLen = 0;
        if (OutProtected) *OutProtected = 0;
        return FALSE;
    }
    WF_SW_RX_PKT *p = &Mcu->RxFifo[Mcu->RxHead];
    ULONG n = (p->Len <= MaxLen) ? p->Len : MaxLen;
    RtlCopyMemory(OutBuf, p->Data, n);
    *OutLen = n;
    if (OutProtected) *OutProtected = p->Protected;
    Mcu->RxHead = (Mcu->RxHead + 1) % WF_SW_RX_QUEUE_CAP;
    Mcu->RxCount--;
    KeReleaseSpinLock(&Mcu->RxFifoLock, old);
    return TRUE;
}

static VOID WfMcuHandleRxPacket(_In_ PVOID Context, _In_ ULONG RingHwIdx, _In_reads_bytes_(Len) const UCHAR *Data, _In_ ULONG Len) {
    static LONG s_EvtRingRawLogged = 0;
    PWF_MCU_CTX Mcu = (PWF_MCU_CTX)Context;
    if (!Mcu || Len < 8) return;

    if (RingHwIdx == HW_RX_RING_EVT) {
        LONG logIdx = InterlockedIncrement(&s_EvtRingRawLogged);
        if (logIdx <= 16) {
            CHAR lbl[48];
            RtlStringCbPrintfA(lbl, sizeof(lbl), "RX_RAW[r=%lu #%ld]", RingHwIdx, logIdx);
            WifiLogHex(lbl, Data, (Len > 40) ? 40 : Len);
        }
    }

    // CONNAC2x (soc7_0): rxd_size = init_evt_rxd_size = 24 bytes (HW_MAC_CONNAC2X_RX_DESC).
    // Check SW-defined tag in DW0[29:16]: 0x3800 = FW Event, 0x3801 = 802.11 SW frame.
    ULONG rxdDw0 = *(const UINT32 *)Data;
    ULONG rxdPktType = (rxdDw0 >> 27) & 0x1FUL;
    ULONG rxdSwTag = (rxdDw0 >> 16) & WF_RX_SW_PKT_BITMAP;
    BOOLEAN isSwEvent = (rxdPktType == WF_RX_PKT_SW_DEFINED && rxdSwTag == WF_RX_SW_PKT_EVENT);
    BOOLEAN isSwFrame = (rxdPktType == WF_RX_PKT_SW_DEFINED && rxdSwTag == WF_RX_SW_PKT_FRAME);

    const UCHAR *evtData = NULL;
    ULONG evtLen = 0;
    ULONG evtOff = 0;
    if (!isSwFrame) {
        if (Len >= 24 + 8) {
            UINT16 pktType24 = *(const UINT16 *)(Data + 26);
            if (isSwEvent || pktType24 == WF_EVENT_PKT_TYPE) {
                evtData = Data + 24;
                evtLen = Len - 24;
                evtOff = 24;
            }
        }
        if (!evtData && *(const UINT16 *)(Data + 2) == WF_EVENT_PKT_TYPE) {
            evtData = Data;
            evtLen = Len;
            evtOff = 0;
        }
    }

    if (evtData) {
        InterlockedIncrement64((volatile LONG64 *)&Mcu->EvtCount);
        const WF_EVENT_HDR *evt = (const WF_EVENT_HDR *)evtData;
        UCHAR eid = evt->ucEID;
        UCHAR seq = evt->ucSeqNum;
        UINT16 pktTypeWord = *(const UINT16 *)(evtData + 2);

        LONG evSlot = (InterlockedIncrement(&Mcu->LastEvtIdx) - 1) & 15;
        Mcu->LastEvtEids[evSlot] = eid;
        Mcu->LastEvtSeqs[evSlot] = seq;
        InterlockedIncrement(&Mcu->RxEvtTotal);

        static LONG s_EvtLogged = 0;
        if (Mcu->WaitIsInit || eid == WF_EVENT_SCAN_DONE || eid == WF_EVENT_CH_PRIVILEGE ||
            eid == WF_EVENT_TX_DONE ||
            InterlockedIncrement(&s_EvtLogged) <= 32) {
            WifiLog("RX_EVT: ring=%lu len=%lu off=%lu eid=0x%02X ext=0x%02X seq=%u pktType=0x%04X wait=%u(0x%02X)",
                RingHwIdx, Len, evtOff, eid, evt->ucExtenEID, seq, pktTypeWord, Mcu->WaitingEvt ? 1 : 0, Mcu->WaitEid);
        }

        if (eid == WF_EVENT_TX_DONE) {
            LONG tdSlot = (InterlockedIncrement(&Mcu->LastTxDoneEvtIdx) - 1) & 7;
            ULONG cpy = (evtLen > 32) ? 32 : evtLen;
            Mcu->LastTxDoneEvtLens[tdSlot] = evtLen;
            RtlZeroMemory(Mcu->LastTxDoneEvtRaw[tdSlot], 32);
            RtlCopyMemory(Mcu->LastTxDoneEvtRaw[tdSlot], evtData, cpy);
        }

        if (eid == 0x27 && evtLen > 12) {
            LONG dbgSlot = (InterlockedIncrement(&Mcu->LastFwDbgIdx) - 1) & 7;
            ULONG dlen = evtLen - 12;
            if (dlen > 120) dlen = 120;
            Mcu->LastFwDbgLens[dbgSlot] = evtLen - 12;
            for (ULONG di = 0; di < dlen; di++) {
                UCHAR ch = evtData[12 + di];
                Mcu->LastFwDbgStr[dbgSlot][di] = (ch >= 0x20 && ch <= 0x7E) ? (CHAR)ch : ' ';
            }
            Mcu->LastFwDbgStr[dbgSlot][dlen] = '\0';
            static LONG s_FwDbgLogged = 0;
            if (InterlockedIncrement(&s_FwDbgLogged) <= 32 && KeGetCurrentIrql() == PASSIVE_LEVEL) {
                WifiLog("FW_DBG[len=%lu]: %s", evtLen - 12, Mcu->LastFwDbgStr[dbgSlot]);
            }
        }

        if (Mcu->WaitingEvt) {
            BOOLEAN match = (Mcu->WaitIsInit)
                ? (eid == Mcu->WaitEid)
                : (eid == Mcu->WaitEid || (Mcu->WaitSeq != 0 && seq == Mcu->WaitSeq));
            if (match) {
                ULONG copyLen = (evtLen > sizeof(Mcu->RespBuf)) ? sizeof(Mcu->RespBuf) : evtLen;
                RtlCopyMemory(Mcu->RespBuf, evtData, copyLen);
                Mcu->RespLen = copyLen;
                Mcu->WaitingEvt = FALSE;
                KeSetEvent(&Mcu->EvtArrived, IO_NO_INCREMENT, FALSE);
            }
        }

        if (eid == WF_EVENT_CH_PRIVILEGE) {
            KeSetEvent(&Mcu->ChPrivEvent, IO_NO_INCREMENT, FALSE);
        }
        if (eid == WF_EVENT_SCAN_DONE) {
            InterlockedIncrement(&Mcu->ScanDoneEvtCount);
            if (InterlockedCompareExchange(&Mcu->ScanInProgress, 0, 1) == 1) {
                if (Mcu->OnScanDone && Mcu->UpperCtx) {
                    Mcu->OnScanDone(Mcu->UpperCtx);
                }
            }
        }
        return;
    }

    if (rxdPktType == WF_RX_PKT_TX_STATUS || rxdPktType == WF_RX_PKT_MSDU_REPORT || RingHwIdx == HW_RX_RING_TXDONE0) {
        LONG cnt = InterlockedIncrement(&Mcu->RxTxDoneTotal);
        ULONG dw0 = (Len >= 4)  ? *(const UINT32 *)(Data + 0)  : 0;
        ULONG dw1 = (Len >= 8)  ? *(const UINT32 *)(Data + 4)  : 0;
        ULONG dw2 = (Len >= 12) ? *(const UINT32 *)(Data + 8)  : 0;
        ULONG dw3 = (Len >= 16) ? *(const UINT32 *)(Data + 12) : 0;
        Mcu->LastTxFreeDw0 = dw0;
        Mcu->LastTxFreeDw1 = dw1;
        Mcu->LastTxFreeDw2 = dw2;
        Mcu->LastTxFreeDw3 = dw3;
        LONG slot = (InterlockedIncrement(&Mcu->LastTxDoneIdx) - 1) & 7;
        ULONG cpy = (Len > 32) ? 32 : Len;
        Mcu->LastTxDoneLens[slot] = Len;
        RtlZeroMemory(Mcu->LastTxDoneRaw[slot], 32);
        RtlCopyMemory(Mcu->LastTxDoneRaw[slot], Data, cpy);
        if (cnt <= 24 && KeGetCurrentIrql() == PASSIVE_LEVEL) {
            WifiLog("TX_DONE_RX[#%ld r=%lu len=%lu pt=%lu]: %08X %08X %08X %08X",
                cnt, RingHwIdx, Len, rxdPktType, dw0, dw1, dw2, dw3);
        }
        if (rxdPktType == WF_RX_PKT_MSDU_REPORT && Len >= 8) {
            UINT16 ver = (*(const UINT16 *)(Data + 6)) & 0x7U;
            UINT16 count = (ver == 3)
                ? ((*(const UINT16 *)(Data + 2)) & 0x3FFU)
                : ((*(const UINT16 *)(Data + 2)) & 0x7FU);
            if (ver == 3 && count > 336) count = 336;
            Mcu->LastMsduRepVer = ver;
            Mcu->LastMsduRepCnt = count;
            ULONG freedHere = 0;
            ULONG pos = 0;
            for (ULONG i = 0; i < count && pos <= 336; i++, pos++) {
                UINT16 tok = 0xFFFFU;
                if (ver == 0) {
                    if (8UL + pos * 2UL + 2UL > Len) break;
                    tok = *(const UINT16 *)(Data + 8UL + pos * 2UL);
                } else if (ver == 1) {
                    if (8UL + pos * 4UL + 2UL > Len) break;
                    tok = *(const UINT16 *)(Data + 8UL + pos * 4UL);
                } else if (ver == 2) {
                    if (8UL + pos * 4UL + 4UL > Len) break;
                    tok = (UINT16)(*(const UINT32 *)(Data + 8UL + pos * 4UL) & 0x7FFFU);
                } else { // ver == 3 (CONNAC2x / soc7_0)
                    while (pos <= 336 && 8UL + pos * 4UL + 4UL <= Len) {
                        UINT32 dw = *(const UINT32 *)(Data + 8UL + pos * 4UL);
                        if ((dw & 0x80000000UL) == 0) {
                            tok = (UINT16)((dw >> 16) & 0x7FFFU);
                            break;
                        }
                        pos++;
                    }
                    if (tok == 0xFFFFU) break;
                }
                if (i == 0) Mcu->LastMsduRepFirstTok = tok;
                if (WfWfdmaFreeTxToken(Mcu->Dma, tok)) {
                    freedHere++;
                }
            }
            if (freedHere > 0) {
                InterlockedAdd(&Mcu->TxTokensFreedPending, (LONG)freedHere);
            }
        }
        return;
    }

    if (Len < sizeof(WF_MAC_RXD)) return;
    const WF_MAC_RXD *rxd = (const WF_MAC_RXD *)Data;
    ULONG rxByteCnt = rxd->DW0 & 0xFFFFUL;
    ULONG pktType = (rxd->DW0 >> 27) & 0x1FUL;

    if (pktType != WF_RX_PKT_RX_DATA && !isSwFrame) {
        InterlockedIncrement(&Mcu->RxOtherTotal);
        return;
    }
    InterlockedIncrement(&Mcu->RxDataTotal);

    // Exact CONNAC2x group order & sizes (nic_rxd_v2.c:145-225, nic_rxd_v2.h):
    //   RX_GROUP_VLD_1=bit0 (16B), _2=bit1 (8B), _3=bit2 (8B), _4=bit3 (16B), _5=bit4 (72B)
    //   Hardware emits groups in order: G4, G1, G2, G3, G5.
    ULONG grpVld = (rxd->DW1 >> 11) & 0x1FUL;
    ULONG hdrOff = sizeof(WF_MAC_RXD); // 24 bytes
    const UCHAR *grp3Ptr = NULL;
    const UCHAR *grp5Ptr = NULL;
    if (grpVld & (1UL << 3)) hdrOff += 16; // Group 4 (DW6..DW9)
    if (grpVld & (1UL << 0)) hdrOff += 16; // Group 1 (DW10..DW13)
    if (grpVld & (1UL << 1)) hdrOff += 8;  // Group 2 (DW14..DW15)
    if (grpVld & (1UL << 2)) {
        if (hdrOff + 8 <= Len) grp3Ptr = Data + hdrOff;
        hdrOff += 8;                       // Group 3 V2 (DW16..DW17)
    }
    if (grpVld & (1UL << 4)) {
        if (hdrOff + 72 <= Len) grp5Ptr = Data + hdrOff;
        hdrOff += 72;                      // Group 5 (18 DWs = 72 B)
    }

    INT32 rssiDbm = -55;
    UCHAR rcpi = 0;
    if (grp3Ptr != NULL) {
        UCHAR r0 = grp3Ptr[4];
        UCHAR r1 = grp3Ptr[5];
        if (r0 == 0xFF) r0 = 0;
        if (r1 == 0xFF) r1 = 0;
        rcpi = (r0 >= r1) ? r0 : r1;
    }
    if (rcpi == 0 && grp5Ptr != NULL) {
        UCHAR r5 = grp5Ptr[12];
        if (r5 != 0xFF) rcpi = r5;
    }
    if (rcpi > 0 && rcpi <= 220) {
        rssiDbm = ((INT32)rcpi / 2) - 110;
    }

    ULONG padBytes = ((rxd->DW2 >> 14) & 0x3UL) << 1; // HEADER_OFFSET << 1
    hdrOff += padBytes;

    ULONG totalLen = (rxByteCnt > 0 && rxByteCnt <= Len) ? rxByteCnt : Len;
    if (hdrOff >= totalLen) return;

    const UCHAR *payload = Data + hdrOff;
    ULONG payloadLen = totalLen - hdrOff;
    BOOLEAN isHdrTran = ((rxd->DW2 >> 13) & 1UL) != 0;
    UCHAR hwCh = (UCHAR)((rxd->DW3 >> 8) & 0xFFUL);

    static LONG s_RxDataLogged = 0;
    UINT16 fcCap = (payloadLen >= 2) ? *(const UINT16 *)payload : 0;
    Mcu->LastRxDataDw0 = rxd->DW0;
    Mcu->LastRxDataDw1 = rxd->DW1;
    Mcu->LastRxDataDw2 = rxd->DW2;
    Mcu->LastRxDataDw3 = rxd->DW3;
    Mcu->LastRxDataLen = totalLen;
    Mcu->LastRxDataFc = fcCap;
    Mcu->LastRxDataHdrTran = isHdrTran ? 1 : 0;
    Mcu->LastRxDataCh = hwCh;
    Mcu->LastRxDataHdrOff = hdrOff;
    RtlZeroMemory(Mcu->LastRxDataSample, sizeof(Mcu->LastRxDataSample));
    ULONG sampleLen = (payloadLen > sizeof(Mcu->LastRxDataSample)) ? sizeof(Mcu->LastRxDataSample) : payloadLen;
    if (sampleLen > 0) {
        RtlCopyMemory(Mcu->LastRxDataSample, payload, sampleLen);
    }
    if (InterlockedIncrement(&s_RxDataLogged) <= 16) {
        WifiLog("RX_PKT[r=%lu]: total=%lu hdrOff=%lu pay=%lu hdrTran=%u fc=0x%04X ch=%u rssi=%d",
            RingHwIdx, totalLen, hdrOff, payloadLen, isHdrTran ? 1 : 0, fcCap, hwCh, rssiDbm);
    }

    BOOLEAN isBcnOrProbe = (!isHdrTran && payloadLen >= 2 &&
        (((fcCap >> 2) & 0x3UL) == 0) && (((fcCap >> 4) & 0xFUL) == 8 || ((fcCap >> 4) & 0xFUL) == 5));
    if (RingHwIdx == HW_RX_RING_DATA0 || RingHwIdx == HW_RX_RING_DATA1 ||
        (Mcu->PostConnActive && !isBcnOrProbe)) {
        LONG dIdx = InterlockedIncrement(&Mcu->DiagRxIdx) - 1;
        if (dIdx >= 0 && dIdx < 16) {
            Mcu->DiagRxRing[dIdx] = RingHwIdx;
            Mcu->DiagRxLen[dIdx] = totalLen;
            Mcu->DiagRxHdrOff[dIdx] = hdrOff;
            Mcu->DiagRxPayLen[dIdx] = payloadLen;
            Mcu->DiagRxHdrTran[dIdx] = isHdrTran ? 1 : 0;
            Mcu->DiagRxCh[dIdx] = hwCh;
            Mcu->DiagRxFc[dIdx] = fcCap;
            Mcu->DiagRxDw[dIdx][0] = rxd->DW0;
            Mcu->DiagRxDw[dIdx][1] = rxd->DW1;
            Mcu->DiagRxDw[dIdx][2] = rxd->DW2;
            Mcu->DiagRxDw[dIdx][3] = rxd->DW3;
            RtlZeroMemory(Mcu->DiagRxSample[dIdx], 32);
            ULONG sLen = (payloadLen > 32) ? 32 : payloadLen;
            if (sLen > 0) RtlCopyMemory(Mcu->DiagRxSample[dIdx], payload, sLen);
        }
    }

    if (isHdrTran) {
        // Already hardware-translated 802.3 Ethernet frame!
        if (payloadLen >= 14 && payload[12] == 0x88 && payload[13] == 0x8E) {
            LONG eIdx = InterlockedIncrement(&Mcu->DiagEapolRxIdx) - 1;
            if (eIdx >= 0 && eIdx < 8) {
                Mcu->DiagEapolRxLen[eIdx] = payloadLen;
                Mcu->DiagEapolRxHdrTran[eIdx] = 1;
                RtlZeroMemory(Mcu->DiagEapolRxRaw[eIdx], 32);
                ULONG eLen = (payloadLen > 32) ? 32 : payloadLen;
                RtlCopyMemory(Mcu->DiagEapolRxRaw[eIdx], payload, eLen);
            }
            InterlockedIncrement(&Mcu->RxEapolCount);
            WifiLog("RX_EAPOL(hdrTran): len=%lu", payloadLen);
        }
        UCHAR rxProt = (((rxd->DW1 >> 24) & 0x0FUL) != 0) ? 1 : 0;
        WfMcuPushRxEth(Mcu, payload, payloadLen, rxProt);
    } else if (payloadLen >= 24) {
        // Raw 802.11 frame — inspect Type/Subtype
        UINT16 fc = *(const UINT16 *)payload;
        ULONG ftype = (fc >> 2) & 0x3UL;
        ULONG fsub  = (fc >> 4) & 0xFUL;
        if (ftype == 0) { // Management
            if (fsub == 8 || fsub == 5) { // Beacon or Probe Response
                WfMcuParseBeaconOrProbe(Mcu, payload, payloadLen, hwCh, rssiDbm, (fsub == 5));
            } else if (fsub == 11 && payloadLen >= 30 && RtlCompareMemory(payload + 4, Mcu->MacAddr, 6) == 6) { // Auth Resp
                UINT16 status = *(const UINT16 *)(payload + 28);
                WifiLog("RX_MGMT_AUTH: len=%lu status=0x%04X seq=%u", payloadLen, status, *(const UINT16 *)(payload + 26));
                Mcu->LastAuthStatus = status;
                KeSetEvent(&Mcu->AuthEvent, IO_NO_INCREMENT, FALSE);
            } else if ((fsub == 1 || fsub == 3) && payloadLen >= 30 && RtlCompareMemory(payload + 4, Mcu->MacAddr, 6) == 6) { // Assoc/Reassoc Resp
                UINT16 status = *(const UINT16 *)(payload + 26);
                WifiLog("RX_MGMT_ASSOC: sub=%lu len=%lu status=0x%04X aid=%u", fsub, payloadLen, status, (UINT)(*(const UINT16 *)(payload + 28) & 0x3FFFU));
                Mcu->LastAssocStatus = status;
                ULONG cpy = (payloadLen > sizeof(Mcu->LastAssocResp)) ? sizeof(Mcu->LastAssocResp) : payloadLen;
                RtlCopyMemory(Mcu->LastAssocResp, payload, cpy);
                Mcu->LastAssocRespLen = cpy;
                KeSetEvent(&Mcu->AssocEvent, IO_NO_INCREMENT, FALSE);
            } else if (fsub == 12 && payloadLen >= 26 && RtlCompareMemory(payload + 4, Mcu->MacAddr, 6) == 6) { // Deauth
                UINT16 reason = *(const UINT16 *)(payload + 24);
                Mcu->DiagLastDeauthReason = reason;
                InterlockedIncrement(&Mcu->DiagDeauthCount);
                WifiLog("RX_MGMT_DEAUTH: reason=%u", reason);
                BOOLEAN wasConn = Mcu->Connected;
                Mcu->Connected = FALSE;
                if (wasConn && Mcu->OnDeauth && Mcu->UpperCtx) {
                    Mcu->OnDeauth(Mcu->UpperCtx, reason);
                }
            }
        } else if (ftype == 2 && ((fsub & 4UL) == 0)) { // Raw 802.11 Data (non-Null, e.g. SW-forwarded EAPOL M1/M3)
            ULONG toDs = (fc >> 8) & 1UL;
            ULONG fromDs = (fc >> 9) & 1UL;
            ULONG hLen = 24UL + ((toDs && fromDs) ? 6UL : 0UL) + ((fsub & 8UL) ? 2UL : 0UL) + ((fc & 0x8000U) ? 4UL : 0UL);
            if (payloadLen >= hLen + 8UL &&
                payload[hLen] == 0xAA && payload[hLen + 1] == 0xAA && payload[hLen + 2] == 0x03 &&
                payload[hLen + 3] == 0x00 && payload[hLen + 4] == 0x00 &&
                (payload[hLen + 5] == 0x00 || payload[hLen + 5] == 0xF8)) {
                ULONG bodyLen = payloadLen - (hLen + 8UL);
                if (14UL + bodyLen <= WF_MAX_ETH_FRAME) {
                    const UCHAR *da = payload + 4;
                    const UCHAR *sa = (fromDs && !toDs) ? (payload + 16) : ((!fromDs && !toDs) ? (payload + 10) : (payload + 24));
                    UCHAR eth[WF_MAX_ETH_FRAME];
                    RtlCopyMemory(eth, da, 6);
                    RtlCopyMemory(eth + 6, sa, 6);
                    eth[12] = payload[hLen + 6];
                    eth[13] = payload[hLen + 7];
                    if (bodyLen > 0) {
                        RtlCopyMemory(eth + 14, payload + hLen + 8UL, bodyLen);
                    }
                    if (eth[12] == 0x88 && eth[13] == 0x8E) {
                        LONG eIdx = InterlockedIncrement(&Mcu->DiagEapolRxIdx) - 1;
                        if (eIdx >= 0 && eIdx < 8) {
                            Mcu->DiagEapolRxLen[eIdx] = 14UL + bodyLen;
                            Mcu->DiagEapolRxHdrTran[eIdx] = 0;
                            RtlZeroMemory(Mcu->DiagEapolRxRaw[eIdx], 32);
                            ULONG eLen = (14UL + bodyLen > 32) ? 32 : (14UL + bodyLen);
                            RtlCopyMemory(Mcu->DiagEapolRxRaw[eIdx], eth, eLen);
                        }
                        InterlockedIncrement(&Mcu->RxEapolCount);
                        WifiLog("RX_EAPOL(raw80211): len=%lu", 14UL + bodyLen);
                    }
                    UCHAR rxProt = ((fc & 0x4000U) != 0) ? 1 : 0;
                    WfMcuPushRxEth(Mcu, eth, 14UL + bodyLen, rxProt);
                }
            }
        }
    }
}

static ULONG WfMcuPollAllRx(_In_ PWF_MCU_CTX Mcu) {
    ULONG total = 0;
    total += WfWfdmaDrainRx(Mcu->Dma, &Mcu->Dma->RxEvt,     WfMcuHandleRxPacket, Mcu, 64);
    total += WfWfdmaDrainRx(Mcu->Dma, &Mcu->Dma->RxTxDone0, WfMcuHandleRxPacket, Mcu, 128);
    total += WfWfdmaDrainRx(Mcu->Dma, &Mcu->Dma->RxData0,   WfMcuHandleRxPacket, Mcu, 256);
    total += WfWfdmaDrainRx(Mcu->Dma, &Mcu->Dma->RxData1,   WfMcuHandleRxPacket, Mcu, 64);
    return total;
}

static NTSTATUS WfMcuSendInitCmd(
    _Inout_ PWF_MCU_CTX Mcu,
    _In_ UCHAR Cid,
    _In_reads_bytes_opt_(PayloadLen) const VOID *Payload,
    _In_ ULONG PayloadLen,
    _In_ UCHAR ExpectEid,
    _In_ ULONG TimeoutMs,
    _Out_writes_bytes_opt_(OutCap) PVOID OutBuf,
    _In_ ULONG OutCap,
    _Out_opt_ PULONG OutLen
) {
    if (sizeof(WF_INIT_CMD_HDR) + PayloadLen > WF_DMA_BUF_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }

    KeWaitForSingleObject(&Mcu->CmdLock, Executive, KernelMode, FALSE, NULL);

    UCHAR pkt[WF_DMA_BUF_SIZE];
    ULONG totalLen = (ULONG)sizeof(WF_INIT_CMD_HDR) + PayloadLen;
    RtlZeroMemory(pkt, sizeof(WF_INIT_CMD_HDR));

    WF_INIT_CMD_HDR *hdr = (WF_INIT_CMD_HDR *)pkt;
    hdr->Txd.DW0 = (totalLen & 0xFFFFUL) | (WF_INIT_PKT_FT_CMD << 23);
    hdr->Txd.DW1 = (WF_HEADER_FORMAT_COMMAND << 16);
    hdr->u2TxByteCount = (UINT16)(totalLen - sizeof(WF_MAC_TXD));
    hdr->u2PQ_ID = 0; // CONNAC2x asicConnac2xFillInitCmdTxdInfo leaves u2PQ_ID = 0
    hdr->ucCID = Cid;
    hdr->ucPktTypeID = WF_CMD_PKT_TYPE_ID;
    hdr->ucSeqNum = WfMcuNextSeq(Mcu);

    if (Payload && PayloadLen > 0) {
        RtlCopyMemory(pkt + sizeof(WF_INIT_CMD_HDR), Payload, PayloadLen);
    }

    KeClearEvent(&Mcu->EvtArrived);
    Mcu->WaitIsInit = TRUE;
    Mcu->WaitEid = ExpectEid;
    Mcu->WaitSeq = hdr->ucSeqNum;
    Mcu->RespLen = 0;
    Mcu->WaitingEvt = (ExpectEid != 0);

    NTSTATUS st = WfWfdmaSubmitTx(Mcu->Dma, &Mcu->Dma->TxCmd, pkt, totalLen);
    if (!NT_SUCCESS(st)) {
        Mcu->WaitingEvt = FALSE;
        KeReleaseMutex(&Mcu->CmdLock, FALSE);
        WifiLog("ERROR: INIT_CMD 0x%02X submit failed: 0x%08X", Cid, st);
        return st;
    }
    {
        ULONG cidx = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x08);
        ULONG didx = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x0C);
        WifiLog("INIT_CMD 0x%02X (seq=%u len=%lu) submitted: TxCmd CIDX=%lu DIDX=%lu", Cid, hdr->ucSeqNum, totalLen, cidx, didx);
    }

    if (ExpectEid != 0) {
        BOOLEAN got = FALSE;
        for (ULONG elapsed = 0; elapsed < TimeoutMs; elapsed += 2) {
            WfMcuPollAllRx(Mcu);
            if (!Mcu->WaitingEvt) {
                got = TRUE;
                break;
            }
            MtkDelayMs(2);
        }
        Mcu->WaitingEvt = FALSE;
        if (!got) {
            WifiLog("ERROR: INIT_CMD 0x%02X (seq=%u) timed out waiting EID=0x%02X (%lu ms)", Cid, hdr->ucSeqNum, ExpectEid, TimeoutMs);
            WfHwDumpDebug(Mcu->Hw, "INIT_CMD_TO");
            WfWfdmaDumpRings(Mcu->Dma, "INIT_CMD_TO");
            KeReleaseMutex(&Mcu->CmdLock, FALSE);
            return STATUS_IO_TIMEOUT;
        }
        if (OutBuf && OutCap > 0) {
            ULONG n = (Mcu->RespLen <= OutCap) ? Mcu->RespLen : OutCap;
            RtlCopyMemory(OutBuf, Mcu->RespBuf, n);
            if (OutLen) *OutLen = n;
        }
    }

    KeReleaseMutex(&Mcu->CmdLock, FALSE);
    return STATUS_SUCCESS;
}

static NTSTATUS WfMcuSendCmd(
    _Inout_ PWF_MCU_CTX Mcu,
    _In_ UCHAR Cid,
    _In_ UCHAR ExtCid,
    _In_ UCHAR SetQuery,
    _In_ UCHAR S2D,
    _In_reads_bytes_opt_(PayloadLen) const VOID *Payload,
    _In_ ULONG PayloadLen,
    _In_ UCHAR ExpectEid,
    _In_ ULONG TimeoutMs,
    _Out_writes_bytes_opt_(OutCap) PVOID OutBuf,
    _In_ ULONG OutCap,
    _Out_opt_ PULONG OutLen
) {
    if (sizeof(WF_CMD_HDR) + PayloadLen > WF_DMA_BUF_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }

    KeWaitForSingleObject(&Mcu->CmdLock, Executive, KernelMode, FALSE, NULL);

    UCHAR pkt[WF_DMA_BUF_SIZE];
    ULONG totalLen = (ULONG)sizeof(WF_CMD_HDR) + PayloadLen;
    RtlZeroMemory(pkt, sizeof(WF_CMD_HDR));

    WF_CMD_HDR *hdr = (WF_CMD_HDR *)pkt;
    hdr->Txd.DW0 = (totalLen & 0xFFFFUL) | (WF_INIT_PKT_FT_CMD << 23);
    hdr->Txd.DW1 = (WF_HEADER_FORMAT_COMMAND << 16);
    hdr->u2Length = (UINT16)(totalLen - sizeof(WF_MAC_TXD));
    hdr->u2PqId = 0; // CONNAC2x asicConnac2xFillCmdTxdInfo leaves u2PqId = 0
    hdr->ucCID = Cid;
    hdr->ucPktTypeID = WF_CMD_PKT_TYPE_ID;
    hdr->ucSetQuery = SetQuery;
    hdr->ucSeqNum = WfMcuNextSeq(Mcu);
    hdr->ucExtenCID = ExtCid;
    hdr->ucS2DIndex = S2D;

    if (Payload && PayloadLen > 0) {
        RtlCopyMemory(pkt + sizeof(WF_CMD_HDR), Payload, PayloadLen);
    }

    KeClearEvent(&Mcu->EvtArrived);
    Mcu->WaitIsInit = FALSE;
    Mcu->WaitEid = ExpectEid;
    Mcu->WaitSeq = hdr->ucSeqNum;
    Mcu->RespLen = 0;
    Mcu->WaitingEvt = (ExpectEid != 0);

    NTSTATUS st = WfWfdmaSubmitTx(Mcu->Dma, &Mcu->Dma->TxCmd, pkt, totalLen);
    if (!NT_SUCCESS(st)) {
        Mcu->WaitingEvt = FALSE;
        KeReleaseMutex(&Mcu->CmdLock, FALSE);
        WifiLog("ERROR: CMD 0x%02X/0x%02X submit failed: 0x%08X", Cid, ExtCid, st);
        return st;
    }

    if (ExpectEid != 0) {
        BOOLEAN got = FALSE;
        if (Mcu->Dma->IrqCount == 0) {
            for (ULONG elapsed = 0; elapsed < TimeoutMs; elapsed += 2) {
                WfMcuPollAllRx(Mcu);
                if (!Mcu->WaitingEvt) {
                    got = TRUE;
                    break;
                }
                MtkDelayMs(2);
            }
        } else {
            LARGE_INTEGER to;
            to.QuadPart = -(LONGLONG)TimeoutMs * 10000LL;
            NTSTATUS wst = KeWaitForSingleObject(&Mcu->EvtArrived, Executive, KernelMode, FALSE, &to);
            if (wst == STATUS_SUCCESS || !Mcu->WaitingEvt) {
                got = TRUE;
            } else {
                // One last direct poll in case IRQ didn't fire yet
                WfMcuPollAllRx(Mcu);
                got = !Mcu->WaitingEvt;
            }
        }
        if (!got) {
            Mcu->WaitingEvt = FALSE;
            KeReleaseMutex(&Mcu->CmdLock, FALSE);
            WifiLog("WARN: CMD 0x%02X/0x%02X (seq=%u) timeout waiting EID=0x%02X", Cid, ExtCid, hdr->ucSeqNum, ExpectEid);
            return STATUS_IO_TIMEOUT;
        }
        if (OutBuf && OutCap > 0) {
            ULONG n = (Mcu->RespLen <= OutCap) ? Mcu->RespLen : OutCap;
            RtlCopyMemory(OutBuf, Mcu->RespBuf, n);
            if (OutLen) *OutLen = n;
        }
    }

    KeReleaseMutex(&Mcu->CmdLock, FALSE);
    return STATUS_SUCCESS;
}

static NTSTATUS WfMcuSendRawMgmtEx(_Inout_ PWF_MCU_CTX Mcu, _In_reads_bytes_(FrameLen) const UCHAR *Frame, _In_ ULONG FrameLen, _In_ UCHAR QIdx) {
    UCHAR pkt[sizeof(WF_MAC_TXD) + 512];
    if (FrameLen < 24 || FrameLen > 512 || (sizeof(WF_MAC_TXD) + FrameLen) > WF_DMA_BUF_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }
    UCHAR *frameBuf = pkt + sizeof(WF_MAC_TXD);
    RtlCopyMemory(frameBuf, Frame, FrameLen);
    ULONG sn = (ULONG)(InterlockedIncrement(&Mcu->NextMgmtSn) & 0x0FFFUL);
    ULONG pid = (ULONG)(((InterlockedIncrement(&Mcu->NextMgmtPid) - 1) % 240) + 1);
    ((WF_DOT11_HDR *)frameBuf)->SeqCtrl = (UINT16)(sn << 4);

    WF_MAC_TXD txd;
    RtlZeroMemory(&txd, sizeof(txd));
    UINT16 fc = *(const UINT16 *)frameBuf;
    ULONG ftype = (fc >> 2) & 0x3UL;
    ULONG fsub  = (fc >> 4) & 0xFUL;
    ULONG rateCode = (Mcu->TargetBand == 2) ? 0x004BUL : 0x0000UL; // 6M OFDM on 5G, 1M CCK Long on 2.4G
    // DW0: ByteCnt = 32 + FrameLen, HeaderOffset = (8 + 24) >> 1 = 16, PKT_FT = 2 (LONG/MGMT), Q_IDX = QIdx
    txd.DW0 = ((32UL + FrameLen) & 0xFFFFUL) | (16UL << 16) | (2UL << 23) | (((ULONG)QIdx & 0x7FUL) << 25);
    // DW1: WLAN_IDX = 1, VTA/WLAN_IDX_VLD (bit 10) = 1, HDR_LEN = 24/2 = 12, NORMAL_802_11, Long TXD (bit 31)
    txd.DW1 = (1UL & 0x3FFUL) | (1UL << 10) | ((24UL / 2UL) << 11) | (WF_HEADER_FORMAT_802_11_NORMAL << 16) | (1UL << 31);
    // DW2: Subtype/Type, MAX_TX_TIME = 0x40, FIX_RATE (bit 31) = 1
    txd.DW2 = (fsub & 0xFUL) | ((ftype & 0x3UL) << 4) | (0x40UL << 16) | (1UL << 31);
    // DW3: REMAINING_TX_COUNT[15:11] = 31, SW_SN[27:16] = sn, SN_VLD[31] = 1 (matches nicTxSetMngPacket)
    txd.DW3 = (0x1FUL << 11) | ((sn & 0xFFFUL) << 16) | (1UL << 31);
    // DW5: PID[7:0] + TXS2H/M bit 9 (0x200, matches nic_txd_v2_compose)
    txd.DW5 = (pid & 0xFFUL) | (1UL << 9);
    // DW6: Fixed 20MHz BW (0x5000 from nic_txd_v2_compose) + basic rateCode in [29:16]
    txd.DW6 = ((rateCode & 0x3FFFUL) << 16) | 0x5000UL;
    // DW7: SPE_IDX = 24 (WF0+WF1 2T, bits [15:11]) + Subtype/Type [21:16]
    txd.DW7 = (24UL << 11) | ((fsub & 0xFUL) << 16) | ((ftype & 0x3UL) << 20);
    RtlCopyMemory(pkt, &txd, sizeof(txd));

    // Inline on HW_TX_RING_CMD (TX Ring 15), matching nicTxCmd -> halWpdmaWriteCmd -> halCopyPathCopyCmd
    ULONG totalLen = (ULONG)sizeof(WF_MAC_TXD) + FrameLen;
    BOOLEAN locked = FALSE;
    if (KeGetCurrentIrql() == PASSIVE_LEVEL) {
        KeWaitForSingleObject(&Mcu->CmdLock, Executive, KernelMode, FALSE, NULL);
        locked = TRUE;
    }
    NTSTATUS st = WfWfdmaSubmitTx(Mcu->Dma, &Mcu->Dma->TxCmd, pkt, totalLen);
    ULONG txCmdC = 0, txCmdD = 0;
    if (Mcu->Dma && Mcu->Dma->DmaBase) {
        txCmdC = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x08);
        txCmdD = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x0C);
    }
    if (locked) {
        KeReleaseMutex(&Mcu->CmdLock, FALSE);
    }
    WifiLog("TX_MGMT_CMD(sub=%lu q=%u sn=%lu pid=%lu total=%lu st=0x%08X TxCmd=%lu/%lu): DW0=%08X DW1=%08X DW2=%08X DW3=%08X DW5=%08X DW6=%08X DW7=%08X",
        fsub, QIdx, sn, pid, totalLen, st, txCmdC, txCmdD,
        txd.DW0, txd.DW1, txd.DW2, txd.DW3, txd.DW5, txd.DW6, txd.DW7);
    return st;
}

static NTSTATUS WfMcuSendRawMgmt(_Inout_ PWF_MCU_CTX Mcu, _In_reads_bytes_(FrameLen) const UCHAR *Frame, _In_ ULONG FrameLen) {
    return WfMcuSendRawMgmtEx(Mcu, Frame, FrameLen, Mcu->LastMgmtQIdx);
}

static NTSTATUS WfMcuTxData8023(
    _Inout_ PWF_MCU_CTX Mcu,
    _In_reads_bytes_(FrameLen) const UCHAR *EthFrame,
    _In_ ULONG FrameLen,
    _In_ BOOLEAN Encrypt
) {
    if (!Mcu->FwReady || FrameLen < 14 || FrameLen > WF_MAX_ETH_FRAME) {
        return STATUS_INVALID_PARAMETER;
    }
    WF_MAC_TXD txd;
    RtlZeroMemory(&txd, sizeof(txd));
    BOOLEAN isEapol = (EthFrame[12] == 0x88 && EthFrame[13] == 0x8E);
    // DW0: ByteCnt = 32 + FrameLen, HeaderOffset = (8 + 12) >> 1 = 10, PKT_FT = 0, AC0 Q = 0
    txd.DW0 = ((32UL + FrameLen) & 0xFFFFUL) | (10UL << 16) | (0UL << 23) | (0UL << 25);
    // DW1: WLAN_IDX = 1, VTA (bit 10) = 1, ETHERNET_II (bit 15) = 1, NON_802_11, Long TXD (bit 31)
    txd.DW1 = (1UL & 0x3FFUL) | (1UL << 10) | (1UL << 15) | (WF_HEADER_FORMAT_NON_802_11 << 16) | (1UL << 31);
    txd.DW2 = (2UL << 4) | (0x40UL << 16);
    txd.DW3 = (0x1FUL << 11); // REMAINING_TX_COUNT = 31
    if (Encrypt) {
        txd.DW3 |= (1UL << 1); // TXD_PROTECTED_FRAME (nic_txd_v2_fill_by_pkt_option)
    }
    txd.DW7 = (2UL << 20); // cut-through DW7 type=2
    if (isEapol) {
        ULONG rateCode = (Mcu->TargetBand == 2) ? 0x004BUL : 0x0000UL;
        txd.DW2 |= (1UL << 31); // FIX_RATE for reliable 4-way handshake
        txd.DW6 = ((rateCode & 0x3FFFUL) << 16) | 0x5000UL;
        txd.DW7 |= (24UL << 11); // SPE_IDX = 24 (WF0+WF1 2T)
        InterlockedIncrement(&Mcu->TxEapolCount);
        WifiLog("TX_EAPOL: len=%lu band=%u", FrameLen, Mcu->TargetBand);
    }
    NTSTATUS st = WfWfdmaSubmitCutThroughTx(Mcu->Dma, &Mcu->Dma->TxData0, (const UCHAR *)&txd, EthFrame, FrameLen);
    LONG tIdx = InterlockedIncrement(&Mcu->DiagTxIdx) - 1;
    if (tIdx >= 0 && tIdx < 8) {
        Mcu->DiagTxLen[tIdx] = FrameLen;
        Mcu->DiagTxEthType[tIdx] = (UINT16)(((UINT16)EthFrame[12] << 8) | (UINT16)EthFrame[13]);
        Mcu->DiagTxSt[tIdx] = (ULONG)st;
        if (Mcu->Dma && Mcu->Dma->DmaBase) {
            Mcu->DiagTxCidx[tIdx] = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_DATA0) + 0x08);
            Mcu->DiagTxDidx[tIdx] = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_DATA0) + 0x0C);
        }
        RtlZeroMemory(Mcu->DiagTxRaw[tIdx], 24);
        ULONG cpy = (FrameLen > 24) ? 24 : FrameLen;
        RtlCopyMemory(Mcu->DiagTxRaw[tIdx], EthFrame, cpy);
    }
    if (NT_SUCCESS(st)) {
        InterlockedIncrement64((volatile LONG64 *)&Mcu->TxPackets);
    }
    return st;
}

static ULONG WfMcuExtractPreCalNvram(_In_ PWF_MCU_CTX Mcu, _Out_writes_bytes_(MaxLen) PUCHAR OutBuf, _In_ ULONG MaxLen) {
    if (!Mcu || !OutBuf || MaxLen == 0 || Mcu->NvramLen < 262) {
        return 0;
    }
    ULONG totalSize = Mcu->NvramLen;
    if (Mcu->NvramBuf[256] == 0) {
        ULONG tlvTotal = 256UL + ((ULONG)Mcu->NvramBuf[260] | ((ULONG)Mcu->NvramBuf[261] << 8));
        if (tlvTotal <= Mcu->NvramLen) {
            totalSize = tlvTotal;
        }
    }
    ULONG outLen = 0;
    ULONG off = 256;
    RtlZeroMemory(OutBuf, MaxLen);
    while (off + 3 <= totalSize) {
        UCHAR tid = Mcu->NvramBuf[off];
        ULONG tlen = (ULONG)Mcu->NvramBuf[off + 1] | ((ULONG)Mcu->NvramBuf[off + 2] << 8);
        if (tid == 0 && tlen == 0) break;
        if (off + 3 + tlen > totalSize) break;
        BOOLEAN need = (tid == 7 || tid == 8 || tid == 9 || tid == 21 || ((tid & 0x80) != 0));
        if (need) {
            ULONG copyLen = 3 + tlen;
            if (outLen + copyLen <= MaxLen && outLen + copyLen <= 512) {
                RtlCopyMemory(OutBuf + outLen, Mcu->NvramBuf + off, copyLen);
                outLen += copyLen;
            }
        }
        off += 3 + tlen;
    }
    ULONG aligned = (outLen + 3UL) & ~3UL;
    if (aligned > MaxLen) aligned = MaxLen;
    if (aligned > 512) aligned = 512;
    return aligned;
}

static NTSTATUS WfMcuSendPhyAction(_Inout_ PWF_MCU_CTX Mcu, _In_ UINT16 Tag, _In_ UCHAR CalCmd) {
    UCHAR nvSlice[512];
    ULONG nvLen = WfMcuExtractPreCalNvram(Mcu, nvSlice, sizeof(nvSlice));

    WF_PHY_ACTION_COM_FEM comFem;
    RtlZeroMemory(&comFem, sizeof(comFem));
    WF_PHY_ACTION_LAA laa;
    RtlZeroMemory(&laa, sizeof(laa));

    UCHAR cmdBuf[800];
    RtlZeroMemory(cmdBuf, sizeof(cmdBuf));
    WF_PHY_ACTION_TLV_HDR *hdr = (WF_PHY_ACTION_TLV_HDR *)cmdBuf;
    hdr->u4MagicNum = WF_PHY_ACTION_MAGIC;
    hdr->ucVersion = WF_PHY_ACTION_VERSION;
    ULONG pos = sizeof(WF_PHY_ACTION_TLV_HDR);

    if (Tag == WF_PHY_ACTION_TAG_COM_FEM) {
        hdr->ucTagNums = 3;
        WF_PHY_ACTION_TLV *t0 = (WF_PHY_ACTION_TLV *)(cmdBuf + pos);
        t0->u2Tag = WF_PHY_ACTION_TAG_NVRAM;
        t0->u2Length = (UINT16)nvLen;
        pos += sizeof(WF_PHY_ACTION_TLV);
        if (nvLen > 0) { RtlCopyMemory(cmdBuf + pos, nvSlice, nvLen); pos += nvLen; }

        WF_PHY_ACTION_TLV *t1 = (WF_PHY_ACTION_TLV *)(cmdBuf + pos);
        t1->u2Tag = WF_PHY_ACTION_TAG_COM_FEM;
        t1->u2Length = (UINT16)sizeof(comFem);
        pos += sizeof(WF_PHY_ACTION_TLV);
        RtlCopyMemory(cmdBuf + pos, &comFem, sizeof(comFem));
        pos += sizeof(comFem);

        WF_PHY_ACTION_TLV *t2 = (WF_PHY_ACTION_TLV *)(cmdBuf + pos);
        t2->u2Tag = WF_PHY_ACTION_TAG_LAA;
        t2->u2Length = (UINT16)sizeof(laa);
        pos += sizeof(WF_PHY_ACTION_TLV);
        RtlCopyMemory(cmdBuf + pos, &laa, sizeof(laa));
        pos += sizeof(laa);
    } else if (Tag == WF_PHY_ACTION_TAG_CAL) {
        hdr->ucTagNums = 4;
        WF_PHY_ACTION_CAL cal;
        RtlZeroMemory(&cal, sizeof(cal));
        cal.ucCmd = CalCmd;
        cal.ucCalSaveResult = 1;
        cal.ucSkipCal = 0;
        cal.ucReserved = 0;

        WF_PHY_ACTION_TLV *t0 = (WF_PHY_ACTION_TLV *)(cmdBuf + pos);
        t0->u2Tag = WF_PHY_ACTION_TAG_CAL;
        t0->u2Length = (UINT16)sizeof(cal);
        pos += sizeof(WF_PHY_ACTION_TLV);
        RtlCopyMemory(cmdBuf + pos, &cal, sizeof(cal));
        pos += sizeof(cal);

        WF_PHY_ACTION_TLV *t1 = (WF_PHY_ACTION_TLV *)(cmdBuf + pos);
        t1->u2Tag = WF_PHY_ACTION_TAG_NVRAM;
        t1->u2Length = (UINT16)nvLen;
        pos += sizeof(WF_PHY_ACTION_TLV);
        if (nvLen > 0) { RtlCopyMemory(cmdBuf + pos, nvSlice, nvLen); pos += nvLen; }

        WF_PHY_ACTION_TLV *t2 = (WF_PHY_ACTION_TLV *)(cmdBuf + pos);
        t2->u2Tag = WF_PHY_ACTION_TAG_COM_FEM;
        t2->u2Length = (UINT16)sizeof(comFem);
        pos += sizeof(WF_PHY_ACTION_TLV);
        RtlCopyMemory(cmdBuf + pos, &comFem, sizeof(comFem));
        pos += sizeof(comFem);

        WF_PHY_ACTION_TLV *t3 = (WF_PHY_ACTION_TLV *)(cmdBuf + pos);
        t3->u2Tag = WF_PHY_ACTION_TAG_LAA;
        t3->u2Length = (UINT16)sizeof(laa);
        pos += sizeof(WF_PHY_ACTION_TLV);
        RtlCopyMemory(cmdBuf + pos, &laa, sizeof(laa));
        pos += sizeof(laa);
    } else {
        return STATUS_INVALID_PARAMETER;
    }

    hdr->u2BufLength = (UINT16)(pos - sizeof(WF_PHY_ACTION_TLV_HDR));
    UCHAR evtBuf[256] = { 0 };
    ULONG evtLen = 0;
    ULONG timeoutMs = (Tag == WF_PHY_ACTION_TAG_CAL) ? 8000 : 3000;
    NTSTATUS st = WfMcuSendInitCmd(
        Mcu,
        WF_INIT_CMD_PHY_ACTION,
        cmdBuf,
        pos,
        WF_INIT_EID_PHY_ACTION,
        timeoutMs,
        evtBuf,
        sizeof(evtBuf),
        &evtLen
    );
    if (NT_SUCCESS(st) && evtLen >= sizeof(WF_INIT_EVENT_HDR) + sizeof(WF_PHY_ACTION_TLV_HDR) + sizeof(WF_PHY_ACTION_TLV) + sizeof(WF_INIT_EVENT_PHY_ACTION_RSP)) {
        const WF_PHY_ACTION_TLV_HDR *eh = (const WF_PHY_ACTION_TLV_HDR *)(evtBuf + sizeof(WF_INIT_EVENT_HDR));
        const WF_PHY_ACTION_TLV *et = (const WF_PHY_ACTION_TLV *)(evtBuf + sizeof(WF_INIT_EVENT_HDR) + sizeof(WF_PHY_ACTION_TLV_HDR));
        const WF_INIT_EVENT_PHY_ACTION_RSP *er = (const WF_INIT_EVENT_PHY_ACTION_RSP *)(evtBuf + sizeof(WF_INIT_EVENT_HDR) + sizeof(WF_PHY_ACTION_TLV_HDR) + sizeof(WF_PHY_ACTION_TLV));
        WifiLog("PHY_ACTION(tag=%u cal=%u nv=%lu len=%lu) st=0x%08X rsp: magic=0x%08X rtag=%u ev=0x%02X ust=0x%02X emi=0x%08X/%lu",
            Tag, CalCmd, nvLen, pos, st, eh->u4MagicNum, et->u2Tag, er->ucEvent, er->ucStatus, er->u4EmiAddress, er->u4EmiLength);
    } else {
        WifiLog("WARN: PHY_ACTION(tag=%u cal=%u nv=%lu len=%lu) st=0x%08X evtLen=%lu",
            Tag, CalCmd, nvLen, pos, st, evtLen);
    }
    return st;
}

static NTSTATUS WfMcuSendDomainInfo(_Inout_ PWF_MCU_CTX Mcu) {
    WF_CMD_SET_DOMAIN_INFO_T dom;
    RtlZeroMemory(&dom, sizeof(dom));
    UINT16 cc = 0x5553; // "US"
    if (Mcu->NvramLen >= 12) {
        UCHAR c0 = Mcu->NvramBuf[10];
        UCHAR c1 = Mcu->NvramBuf[11];
        if (c0 >= 'A' && c0 <= 'Z' && c1 >= 'A' && c1 <= 'Z') {
            cc = (UINT16)(((UINT16)c0 << 8) | (UINT16)c1);
        }
    }
    dom.u2CountryCode = cc;
    dom.u2IsSetPassiveScan = 0;
    dom.rSubBand[0] = { 81,  1, 1, 1,   13, 0, { 0, 0 } }; // 2.4G ch 1-13
    dom.rSubBand[1] = { 115, 2, 4, 36,  4,  0, { 0, 0 } }; // 5G ch 36-48
    dom.rSubBand[2] = { 118, 2, 4, 52,  4,  1, { 0, 0 } }; // 5G ch 52-64 DFS
    dom.rSubBand[3] = { 121, 2, 4, 100, 11, 1, { 0, 0 } }; // 5G ch 100-140 DFS
    dom.rSubBand[4] = { 125, 2, 4, 149, 5,  0, { 0, 0 } }; // 5G ch 149-165
    dom.rSubBand[5] = { 0,   0, 0, 0,   0,  0, { 0, 0 } };
    dom.uc2G4Bandwidth = 0; // CONFIG_BW_20_40M
    dom.uc5GBandwidth = 2;  // CONFIG_BW_20_40_80_160M
    NTSTATUS st = WfMcuSendCmd(Mcu, WF_CMD_SET_DOMAIN_INFO, 0, 1, WF_S2D_CMD_H2N, &dom, sizeof(dom), 0, 0, NULL, 0, NULL);
    WifiLog("CMD_SET_DOMAIN_INFO(cc=%c%c 0x%04X passive=0 bw5g=2) st=0x%08X", (CHAR)(cc >> 8), (CHAR)(cc & 0xFF), cc, st);

    // Send passive/DFS subband info (matches rlmDomainSendPassiveScanInfoCmd)
    WF_CMD_SET_DOMAIN_INFO_T passDom;
    RtlZeroMemory(&passDom, sizeof(passDom));
    passDom.u2CountryCode = cc;
    passDom.u2IsSetPassiveScan = 1;
    passDom.rSubBand[0] = { 118, 2, 4, 52,  4,  1, { 0, 0 } }; // 5G ch 52-64 DFS
    passDom.rSubBand[1] = { 121, 2, 4, 100, 11, 1, { 0, 0 } }; // 5G ch 100-140 DFS
    passDom.uc2G4Bandwidth = 0;
    passDom.uc5GBandwidth = 2;
    NTSTATUS pSt = WfMcuSendCmd(Mcu, WF_CMD_SET_DOMAIN_INFO, 0, 1, WF_S2D_CMD_H2N, &passDom, sizeof(passDom), 0, 0, NULL, 0, NULL);
    WifiLog("CMD_SET_DOMAIN_INFO(cc=%c%c 0x%04X passive=1 bw5g=2) st=0x%08X", (CHAR)(cc >> 8), (CHAR)(cc & 0xFF), cc, pSt);
    return st;
}

static NTSTATUS WfMcuSendNvramFragments(_Inout_ PWF_MCU_CTX Mcu) {
    if (Mcu->NvramLen < 262) {
        WifiLog("WARN: NVRAM too short for fragments (%lu B)", Mcu->NvramLen);
        return STATUS_SUCCESS;
    }
    UCHAR frag[1500];
    ULONG start = 0;
    ULONG off = 256;
    ULONG count = 0;
    NTSTATUS lastSt = STATUS_SUCCESS;
    while (off + 3 <= Mcu->NvramLen) {
        UCHAR tid = Mcu->NvramBuf[off];
        ULONG tlen = (ULONG)Mcu->NvramBuf[off + 1] | ((ULONG)Mcu->NvramBuf[off + 2] << 8);
        if (tid == 0 && tlen == 0) break;
        if (off + 3 + tlen > Mcu->NvramLen) {
            WifiLog("WARN: NVRAM frag[%lu] tag=%u overruns buffer (off=%lu tlen=%lu max=%lu)", count, tid, off, tlen, Mcu->NvramLen);
            break;
        }
        off += 3 + tlen;
        ULONG fragSz = off - start;
        if (fragSz > sizeof(frag)) {
            WifiLog("ERROR: NVRAM frag[%lu] tag=%u size=%lu > 1500", count, tid, fragSz);
            lastSt = STATUS_BUFFER_OVERFLOW;
            break;
        }
        RtlZeroMemory(frag, sizeof(frag));
        RtlCopyMemory(frag, Mcu->NvramBuf + start, fragSz);
        lastSt = WfMcuSendCmd(Mcu, WF_CMD_SET_NVRAM_SETTINGS, 0, 1, WF_S2D_CMD_H2N, frag, sizeof(frag), 0, 0, NULL, 0, NULL);
        if (!NT_SUCCESS(lastSt)) {
            WifiLog("WARN: NVRAM frag[%lu] tag=%u sz=%lu failed: 0x%08X", count, tid, fragSz, lastSt);
            break;
        }
        start = off;
        count++;
        for (ULONG w = 0; w < 50; w += 2) {
            WfMcuPollAllRx(Mcu);
            ULONG c = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x08);
            ULONG d = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x0C);
            if (c == d) break;
            MtkDelayMs(2);
        }
    }
    WifiLog("NVRAM fragments uploaded: count=%lu bytes=%lu lastSt=0x%08X", count, start, lastSt);
    return lastSt;
}

static VOID WfMcuLogNicCapV2(_In_reads_bytes_(Len) const UCHAR *Buf, _In_ ULONG Len) {
    if (!Buf || Len < 16) return;
    WifiLogHex("NIC_CAP_V2[0..63]", Buf, (Len > 64) ? 64 : Len);
    if (Len > 64) {
        WifiLogHex("NIC_CAP_V2[64..127]", Buf + 64, (Len - 64 > 64) ? 64 : (Len - 64));
    }
    UINT16 totalElems = *(const UINT16 *)(Buf + 12);
    WifiLog("NIC_CAP_V2_TLVS: len=%lu totalElems=%u", Len, totalElems);
    ULONG off = 16;
    ULONG parsed = 0;
    while (off + 8 <= Len && parsed < totalElems) {
        UINT32 tag = *(const UINT32 *)(Buf + off);
        UINT32 tlen = *(const UINT32 *)(Buf + off + 4);
        if (off + 8 + tlen > Len) {
            WifiLog("NIC_CAP_V2_TLV[%lu]: tag=%u len=%u TRUNCATED (off=%lu max=%lu)", parsed, tag, tlen, off, Len);
            break;
        }
        WifiLog("NIC_CAP_V2_TLV[%lu]: tag=%u len=%u", parsed, tag, tlen);
        if ((tag == 8 || tag == 10 || tag == 20 || tag == 22) && tlen > 0) {
            CHAR lbl[48];
            RtlStringCbPrintfA(lbl, sizeof(lbl), "CAP_V2_TAG%u", tag);
            ULONG pos = 0;
            while (pos < tlen) {
                ULONG chunk = (tlen - pos > 64) ? 64 : (tlen - pos);
                WifiLogHex(lbl, Buf + off + 8 + pos, chunk);
                pos += chunk;
            }
        }
        off += 8 + tlen;
        parsed++;
    }
}

static NTSTATUS WfMcuPingAlive(_Inout_ PWF_MCU_CTX Mcu, _In_z_ const CHAR *Tag, _In_ ULONG TimeoutMs) {
    UCHAR tmp[1024] = { 0 };
    ULONG tmpLen = 0;
    NTSTATUS st = WfMcuSendCmd(Mcu, WF_CMD_GET_NIC_CAPABILITY_V2, 0, 0, WF_S2D_CMD_H2N, NULL, 0, WF_EVENT_NIC_CAPABILITY_V2, TimeoutMs, tmp, sizeof(tmp), &tmpLen);
    ULONG wmPc = (Mcu->Hw && Mcu->Hw->ConnSysBase) ? WfRd32(Mcu->Hw->ConnSysBase, WF_REG_DBG_WM_PC) : 0;
    ULONG wmLp = (Mcu->Hw && Mcu->Hw->ConnSysBase) ? WfRd32(Mcu->Hw->ConnSysBase, WF_REG_DBG_WM_GPR) : 0;
    ULONG txC = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x08);
    ULONG txD = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x0C);
    ULONG reC = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x08);
    ULONG reD = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x0C);
    WifiLog("ALIVE[%s]: st=0x%08X len=%lu wmPc=0x%08X wmLp=0x%08X TxCmd=%lu/%lu RxEvt=%lu/%lu",
        Tag, st, tmpLen, wmPc, wmLp, txC, txD, reC, reD);
    return st;
}

static NTSTATUS WfMcuSetDevInfoActive(_Inout_ PWF_MCU_CTX Mcu, _In_ BOOLEAN Active);

static NTSTATUS WfMcuBootFirmware(_Inout_ PWF_MCU_CTX Mcu) {
    WifiLog("Firmware boot start (RO-EMI + EMI-MPU DMA pool 0x88B00000, TX_RING_CMD=15, RX_RING_EVT=2)");

    // Exact wlanDownloadFW order: send pre-FW-start PHY_ACTION (COM_FEM + FORCE_CAL) first (non-fatal if ROM rejects)
    NTSTATUS paSt1 = WfMcuSendPhyAction(Mcu, WF_PHY_ACTION_TAG_COM_FEM, 0);
    if (!NT_SUCCESS(paSt1)) {
        WifiLog("WARN: PHY_ACTION(COM_FEM) failed 0x%08X (continuing FW boot)", paSt1);
    }
    NTSTATUS paSt2 = WfMcuSendPhyAction(Mcu, WF_PHY_ACTION_TAG_CAL, WF_PHY_ACTION_CAL_FORCE);
    if (!NT_SUCCESS(paSt2)) {
        WifiLog("WARN: PHY_ACTION(CAL) failed 0x%08X (continuing FW boot)", paSt2);
    }

    // Under MT6899 LK RO-EMI (CFG_WLAN_LK_FWDL_SUPPORT=1), gen4m never sets PDA_CONFG[31] (stays 0x40000002).
    // Send INIT_CMD_ID_FW_IMAGE_START (0x42, 72 B) directly — boots WM MCU from RO-EMI!
    UCHAR evtBuf[256] = { 0 };
    ULONG evtLen = 0;
    WF_INIT_CMD_WIFI_START startCmd;
    startCmd.u4Override = 0;
    startCmd.u4Address = 0;
    NTSTATUS st = WfMcuSendInitCmd(
        Mcu,
        WF_INIT_CMD_FW_IMAGE_START,
        &startCmd,
        sizeof(startCmd),
        WF_INIT_EID_CMD_RESULT,
        3000,
        evtBuf,
        sizeof(evtBuf),
        &evtLen
    );
    if (!NT_SUCCESS(st)) {
        return st;
    }
    if (evtLen >= sizeof(WF_INIT_EVENT_HDR) + sizeof(WF_INIT_EVENT_CMD_RESULT)) {
        const WF_INIT_EVENT_CMD_RESULT *res = (const WF_INIT_EVENT_CMD_RESULT *)(evtBuf + sizeof(WF_INIT_EVENT_HDR));
        WifiLog("FW_IMAGE_START result: ucStatus=%u ucCID=0x%02X evtLen=%lu", res->ucStatus, res->ucCID, evtLen);
        if (res->ucStatus != 0) {
            return STATUS_DEVICE_NOT_READY;
        }
    } else {
        WifiLogHex("FW_IMAGE_START raw evt", evtBuf, evtLen);
    }

    // 5. Poll CONN_ON_MISC (0x180600F0) bits [1:0] == 0x3 (WIFI_FUNC_NO_CR4_READY_BITS)
    BOOLEAN ready = FALSE;
    ULONG misc = 0;
    for (int i = 0; i < 5000; i++) {
        misc = WfRd32(Mcu->Hw->ConnSysBase, WF_REG_CONN_ON_MISC);
        if ((misc & WF_FUNC_NO_CR4_READY_BITS) == WF_FUNC_NO_CR4_READY_BITS) {
            ready = TRUE;
            WifiLog("WIFI_FUNC_READY! CONN_ON_MISC=0x%08X after %d ms", misc, i);
            break;
        }
        MtkDelayMs(1);
    }
    if (!ready) {
        WifiLog("ERROR: WIFI_FUNC_READY timeout (CONN_ON_MISC=0x%08X)", misc);
        WfHwDumpDebug(Mcu->Hw, "FW_RDY_TO");
        WfWfdmaDumpRings(Mcu->Dma, "FW_RDY_TO");
        return STATUS_DEVICE_NOT_READY;
    }

    Mcu->FwReady = TRUE;

    // 6. Query NIC Capability V1 (0x80 -> 0x01, matches wlanAdapterStart, non-fatal)
    UCHAR capBuf[1024] = { 0 };
    ULONG capLen = 0;
    NTSTATUS cap1St = WfMcuSendCmd(Mcu, WF_CMD_GET_NIC_CAPABILITY, 0, 0, WF_S2D_CMD_H2N, NULL, 0, WF_EVENT_NIC_CAPABILITY, 500, capBuf, sizeof(capBuf), &capLen);
    WifiLog("GET_NIC_CAPABILITY status=0x%08X len=%lu", cap1St, capLen);
    if (NT_SUCCESS(cap1St) && capLen > 12) {
        WifiLogHex("NIC_CAP_V1", capBuf, (capLen > 64) ? 64 : capLen);
    }

    // 6b. Query NIC Capability V2 (0x8A -> 0xEC)
    RtlZeroMemory(capBuf, sizeof(capBuf));
    capLen = 0;
    st = WfMcuSendCmd(Mcu, WF_CMD_GET_NIC_CAPABILITY_V2, 0, 0, WF_S2D_CMD_H2N, NULL, 0, WF_EVENT_NIC_CAPABILITY_V2, 2000, capBuf, sizeof(capBuf), &capLen);
    WifiLog("GET_NIC_CAPABILITY_V2 status=0x%08X len=%lu", st, capLen);
    if (NT_SUCCESS(st) && capLen > 12) {
        WfMcuLogNicCapV2(capBuf, capLen);
    }

    // 7. Basic Config (802.3 Ethernet mode)
    WF_CMD_BASIC_CONFIG bc;
    RtlZeroMemory(&bc, sizeof(bc));
    bc.ucNative80211 = 0;
    bc.u2RxLength = WF_DMA_BUF_SIZE;
    st = WfMcuSendCmd(Mcu, WF_CID_BASIC_CONFIG, 0, 1, WF_S2D_CMD_H2N, &bc, sizeof(bc), 0, 0, NULL, 0, NULL);
    WifiLog("CMD_BASIC_CONFIG (802.3, rxLen=%u) status=0x%08X", bc.u2RxLength, st);

    // 8. Upload full NVRAM fragments (22 x 1500B on rodin) BEFORE Domain Info (matches wlanAdapterStart)
    (VOID)WfMcuSendNvramFragments(Mcu);
    (VOID)WfMcuPingAlive(Mcu, "POST_NVRAM", 3000);

    // 9. Domain Info (regulatory subbands + passive/DFS table)
    (VOID)WfMcuSendDomainInfo(Mcu);

    // 10. RX Filter: NDIS-style accept flags (DIRECTED | MULTICAST | ALL_MULTICAST | BROADCAST)
    WF_CMD_RX_FILTER rf;
    RtlZeroMemory(&rf, sizeof(rf));
    rf.u4RxPacketFilter = WF_PARAM_PACKET_FILTER_SUPPORTED;
    st = WfMcuSendCmd(Mcu, WF_CMD_SET_RX_FILTER, 0, 1, WF_S2D_CMD_H2N, &rf, sizeof(rf), 0, 0, NULL, 0, NULL);
    WifiLog("CMD_SET_RX_FILTER(0x%08X) status=0x%08X", rf.u4RxPacketFilter, st);
    (VOID)WfMcuPingAlive(Mcu, "POST_RXFILT", 1500);

    // 11. Activate AIS BSS 0 before WiFiCx issues the first scan
    (VOID)WfMcuSetDevInfoActive(Mcu, TRUE);
    (VOID)WfMcuPingAlive(Mcu, "POST_BSSACT", 1500);

    return STATUS_SUCCESS;
}

static NTSTATUS WfMcuSetDevInfoActive(_Inout_ PWF_MCU_CTX Mcu, _In_ BOOLEAN Active) {
    if (Active && Mcu->DevInfoActive) {
        return STATUS_SUCCESS;
    }

    WF_CMD_BSS_ACTIVATE_CTRL act;
    RtlZeroMemory(&act, sizeof(act));
    act.ucBssIndex = 0;
    act.ucActive = Active ? 1 : 0;
    act.ucNetworkType = 0; // NETWORK_TYPE_AIS
    act.ucOwnMacAddrIndex = 0;
    RtlCopyMemory(act.aucBssMacAddr, Mcu->MacAddr, 6);
    act.ucBMCWlanIndex = 4; // secPrivacySeekForBcEntry starts at WTBL 4 (0..3 reserved for BIP/IGTK)
    act.ucMldLinkIdx = 0;

    NTSTATUS actSt = WfMcuSendCmd(Mcu, WF_CID_BSS_ACTIVATE_CTRL, 0, 1, WF_S2D_CMD_H2N, &act, sizeof(act), 0, 0, NULL, 0, NULL);
    if (NT_SUCCESS(actSt)) {
        Mcu->DevInfoActive = Active;
    }
    WifiLog("CMD_BSS_ACTIVATE_CTRL(bss=0, active=%u, bmc=4, MAC=%02X:%02X:%02X:%02X:%02X:%02X) st=0x%08X",
        Active ? 1 : 0,
        Mcu->MacAddr[0], Mcu->MacAddr[1], Mcu->MacAddr[2],
        Mcu->MacAddr[3], Mcu->MacAddr[4], Mcu->MacAddr[5], actSt);
    return actSt;
}

static NTSTATUS WfMcuStartScan(_Inout_ PWF_MCU_CTX Mcu, _In_reads_bytes_opt_(SsidLen) const UCHAR *Ssid, _In_ UCHAR SsidLen) {
    if (!Mcu->FwReady) return STATUS_DEVICE_NOT_READY;
    if (!Mcu->DevInfoActive) {
        (VOID)WfMcuSetDevInfoActive(Mcu, TRUE);
    }

    WF_CMD_SCAN_REQ_V2_T req;
    RtlZeroMemory(&req, sizeof(req));
    req.ucSeqNum = WfMcuNextSeq(Mcu);
    req.ucBssIndex = 0;
    req.ucScanType = 1; // active
    req.ucSSIDType = (SsidLen > 0) ? 0x05 : 0x01; // BIT(0) wildcard, BIT(2) specific
    req.ucNumProbeReq = 2;
    req.ucScnFuncMask = 0;
    req.auVersion[0] = 1;
    if (Ssid && SsidLen > 0 && SsidLen <= 32) {
        req.ucSSIDNum = 1;
        req.arSSID[0].u4SsidLen = SsidLen;
        RtlCopyMemory(req.arSSID[0].aucSsid, Ssid, SsidLen);
    }
    req.u2ProbeDelayTime = 0;
    req.u2ChannelDwellTime = 80;
    req.u2ChannelMinDwellTime = 35;
    req.u2TimeoutValue = 0;
    req.ucChannelType = 4; // SCAN_CHANNEL_SPECIFIED
    RtlFillMemory(req.aucBSSID, 6, 0xFF); // broadcast BSSID for wildcard scan
    req.ucScnSourceMask = 1; // ENUM_SCN_NORMAL = BIT(0)
    req.ucDfsChDwellTimeMs = 110;

    static const UCHAR kCh2G[] = { 1,2,3,4,5,6,7,8,9,10,11,12,13 };
    static const UCHAR kCh5G[] = { 36,40,44,48,52,56,60,64,100,104,108,112,116,120,124,128,132,136,140,144,149,153,157,161,165 };
    ULONG n = 0;
    ULONG nExt = 0;
    for (ULONG i = 0; i < sizeof(kCh2G); i++) {
        if (n < 32) {
            req.arChannelList[n].ucBand = 1;
            req.arChannelList[n].ucChannelNum = kCh2G[i];
            n++;
        } else if (nExt < 32) {
            req.arChannelListExtend[nExt].ucBand = 1;
            req.arChannelListExtend[nExt].ucChannelNum = kCh2G[i];
            nExt++;
        }
    }
    for (ULONG i = 0; i < sizeof(kCh5G); i++) {
        if (n < 32) {
            req.arChannelList[n].ucBand = 2;
            req.arChannelList[n].ucChannelNum = kCh5G[i];
            n++;
        } else if (nExt < 32) {
            req.arChannelListExtend[nExt].ucBand = 2;
            req.arChannelListExtend[nExt].ucChannelNum = kCh5G[i];
            nExt++;
        }
    }
    req.ucChannelListNum = (UCHAR)n;
    req.ucChannelListExtNum = (UCHAR)nExt;

    Mcu->ScanSeqNum = req.ucSeqNum;
    InterlockedExchange(&Mcu->ScanInProgress, 1);

    NTSTATUS st = WfMcuSendCmd(Mcu, WF_CMD_SCAN_REQ_V2, 0, 1, WF_S2D_CMD_H2N, &req, sizeof(req), 0, 0, NULL, 0, NULL);
    WifiLog("SCAN_REQ_V2 sent (seq=%u, len=%lu, chType=%u, ch=%lu, chExt=%lu, ver=%u, src=%u, st=0x%08X)",
        req.ucSeqNum, (ULONG)sizeof(req), req.ucChannelType, n, nExt, req.auVersion[0], req.ucScnSourceMask, st);
    return st;
}

static __forceinline UINT16 WfReadLe16(_In_reads_bytes_(2) const UCHAR *P) {
    return (UINT16)((UINT16)P[0] | ((UINT16)P[1] << 8));
}

static __forceinline UINT32 WfReadLe32(_In_reads_bytes_(4) const UCHAR *P) {
    return (UINT32)P[0] | ((UINT32)P[1] << 8) | ((UINT32)P[2] << 16) | ((UINT32)P[3] << 24);
}

static UCHAR WfMcuCenter80ForCh(_In_ UCHAR Ch) {
    if (Ch >= 36 && Ch <= 48) return 42;
    if (Ch >= 52 && Ch <= 64) return 58;
    if (Ch >= 100 && Ch <= 112) return 106;
    if (Ch >= 116 && Ch <= 128) return 122;
    if (Ch >= 132 && Ch <= 144) return 138;
    if (Ch >= 149 && Ch <= 161) return 155;
    return 0;
}

static UCHAR WfMcuDefaultSco5G(_In_ UCHAR Ch) {
    switch (Ch) {
    case 36: case 44: case 52: case 60:
    case 100: case 108: case 116: case 124:
    case 132: case 140: case 149: case 157:
        return 1; // SCA
    case 40: case 48: case 56: case 64:
    case 104: case 112: case 120: case 128:
    case 136: case 144: case 153: case 161:
        return 3; // SCB
    default:
        return 0; // SCN
    }
}

static VOID WfMcuParseIeBlock(_In_reads_bytes_(Len) const UCHAR *Ies, _In_ ULONG Len, _Inout_ WF_AP_CAP_INFO *Cap) {
    ULONG pos = 0;
    while (pos + 2 <= Len) {
        UCHAR eid = Ies[pos];
        UCHAR elen = Ies[pos + 1];
        if (pos + 2 + elen > Len) break;
        const UCHAR *eval = Ies + pos + 2;
        if (eid == 45 && elen >= 26 && !Cap->HasHt) {
            Cap->HasHt = TRUE;
            Cap->HtCapInfo = WfReadLe16(eval + 0);
            Cap->HtAmpduParam = eval[2];
            Cap->HtMcs0 = eval[3];
            Cap->HtMcs1 = eval[4];
            Cap->HtExtCap = WfReadLe16(eval + 19);
        } else if (eid == 61 && elen >= 6 && !Cap->HasHtOp) {
            Cap->HasHtOp = TRUE;
            Cap->HtOpInfo1 = eval[1];
            Cap->RfSco = eval[1] & 0x03;
            Cap->HtOpInfo2 = WfReadLe16(eval + 2);
            Cap->HtOpInfo3 = WfReadLe16(eval + 4);
        } else if (eid == 191 && elen >= 12 && !Cap->HasVht) {
            Cap->HasVht = TRUE;
            Cap->VhtCapInfo = WfReadLe32(eval + 0);
            Cap->VhtRxMcsMap = WfReadLe16(eval + 4);
            Cap->VhtRxHighest = WfReadLe16(eval + 6);
            Cap->VhtTxMcsMap = WfReadLe16(eval + 8);
            Cap->VhtTxHighest = WfReadLe16(eval + 10);
        } else if (eid == 192 && elen >= 5 && !Cap->HasVhtOp) {
            Cap->HasVhtOp = TRUE;
            Cap->VhtChWidth = eval[0];
            Cap->VhtSeg0 = eval[1];
            Cap->VhtBasicMcs = WfReadLe16(eval + 3);
        }
        pos += 2 + elen;
    }
}

static VOID WfMcuFinalizeApCap(_Inout_ WF_AP_CAP_INFO *Cap, _In_ UCHAR Channel, _In_ UCHAR Band) {
    if (Band == 1) {
        Cap->HasVht = FALSE;
        Cap->HasVhtOp = FALSE;
        Cap->VhtChWidth = 0;
        Cap->VhtSeg0 = 0;
    }
    if (Cap->RfSco != 1 && Cap->RfSco != 3) {
        Cap->RfSco = 0;
    }
    if (Band == 2 && Cap->HasVht) {
        UCHAR c80 = WfMcuCenter80ForCh(Channel);
        if (Cap->HasVhtOp && Cap->VhtChWidth >= 1 && c80 != 0) {
            Cap->VhtChWidth = 1; // Cap 160 MHz APs safely to 80 MHz
            Cap->VhtSeg0 = c80;
            if (Cap->RfSco == 0) {
                Cap->RfSco = WfMcuDefaultSco5G(Channel);
            }
        } else {
            Cap->VhtChWidth = 0;
            Cap->VhtSeg0 = 0;
        }
    }
    if (Cap->HasVht) {
        Cap->Nss = ((Cap->VhtTxMcsMap & 0x000C) != 0x000C && (Cap->VhtRxMcsMap & 0x000C) != 0x000C) ? 2 : 1;
    } else if (Cap->HasHt) {
        Cap->Nss = (Cap->HtMcs1 != 0) ? 2 : 1;
    } else {
        Cap->Nss = 1;
    }
    UCHAR p = (Band == 2) ? 0x0F : 0x07;
    if (Cap->HasHt) p |= 0x10;
    if (Band == 2 && Cap->HasVht) p |= 0x20;
    Cap->PhyTypeSet = p;

    if (Cap->HasVht && Cap->VhtChWidth == 1) {
        Cap->LinkSpeedKbps = (Cap->Nss >= 2) ? 866700U : 433300U;
    } else if (Cap->HasVht) {
        Cap->LinkSpeedKbps = (Cap->Nss >= 2) ? 400000U : 200000U;
    } else if (Cap->HasHt && Cap->RfSco != 0) {
        Cap->LinkSpeedKbps = (Cap->Nss >= 2) ? 300000U : 150000U;
    } else if (Cap->HasHt) {
        Cap->LinkSpeedKbps = (Cap->Nss >= 2) ? 144400U : 72200U;
    } else {
        Cap->LinkSpeedKbps = 54000U;
    }
}

static VOID WfMcuFillRlmParam(
    _Out_ WF_CMD_SET_BSS_RLM_PARAM *Rlm,
    _In_ UCHAR Channel,
    _In_ UCHAR Band,
    _In_opt_ const WF_AP_CAP_INFO *ApCap
) {
    RtlZeroMemory(Rlm, sizeof(*Rlm));
    Rlm->ucBssIndex = 0;
    Rlm->ucRfBand = Band;           // 1 = 2.4G, 2 = 5G
    Rlm->ucPrimaryChannel = Channel;
    Rlm->ucRfSco = 0;               // SCN (20 MHz primary)
    Rlm->ucUseShortSlotTime = 1;
    Rlm->ucVhtChannelWidth = 0;     // 20/40 MHz
    Rlm->ucTxNss = 1;
    Rlm->ucRxNss = 1;
    if (ApCap) {
        UCHAR nss = (ApCap->Nss >= 1) ? ApCap->Nss : 1;
        Rlm->ucRfSco = ApCap->RfSco;
        Rlm->ucHtOpInfo1 = ApCap->HtOpInfo1;
        Rlm->u2HtOpInfo2 = ApCap->HtOpInfo2;
        Rlm->u2HtOpInfo3 = ApCap->HtOpInfo3;
        Rlm->ucVhtChannelWidth = ApCap->VhtChWidth;
        Rlm->ucVhtChannelFrequencyS1 = ApCap->VhtSeg0;
        Rlm->u2VhtBasicMcsSet = ApCap->VhtBasicMcs;
        Rlm->ucTxNss = nss;
        Rlm->ucRxNss = nss;
    }
}

static NTSTATUS WfMcuSendSetBssInfo(
    _Inout_ PWF_MCU_CTX Mcu,
    _In_reads_bytes_(6) const UCHAR *Bssid,
    _In_reads_bytes_(SsidLen) const UCHAR *Ssid,
    _In_ UCHAR SsidLen,
    _In_ UCHAR Channel,
    _In_ UCHAR Band,
    _In_ UCHAR ConnState,
    _In_ UCHAR AuthMode,
    _In_ UCHAR EncStatus,
    _In_opt_ const WF_AP_CAP_INFO *ApCap
) {
    WF_CMD_SET_BSS_INFO info;
    RtlZeroMemory(&info, sizeof(info));
    info.ucBssIndex = 0;
    info.ucConnectionState = ConnState; // 0 = PARAM_MEDIA_STATE_CONNECTED, 1 = PARAM_MEDIA_STATE_DISCONNECTED
    info.ucCurrentOPMode = 0;           // OP_MODE_INFRASTRUCTURE
    UCHAR sl = (SsidLen > 32) ? 32 : SsidLen;
    info.ucSSIDLen = sl;
    if (Ssid && sl > 0) RtlCopyMemory(info.aucSSID, Ssid, sl);
    RtlCopyMemory(info.aucBSSID, Bssid, 6);
    info.ucIsQBSS = 1;
    info.u2OperationalRateSet = (Band == 2) ? 0x0FF0 : 0x0FFF;
    info.u2BSSBasicRateSet = (Band == 2) ? 0x0150 : 0x000F;
    info.ucStaRecIdxOfAP = (ConnState == 0) ? 0 : 0xFE;
    info.u2HwDefaultFixedRateCode = (Band == 2) ? 0x004B : 0x0000;
    info.ucNonHTBasicPhyType = (Band == 2) ? 0 : 1;
    info.ucAuthMode = AuthMode;
    info.ucEncStatus = EncStatus;
    info.ucPhyTypeSet = (ConnState == 0 && ApCap) ? ApCap->PhyTypeSet : ((Band == 2) ? 0x0F : 0x07);
    info.ucBMCWlanIndex = 4;
    info.ucDBDCBand = 4; // ENUM_BAND_AUTO
    info.ucNss = (ConnState == 0 && ApCap && ApCap->Nss >= 1) ? ApCap->Nss : 1;
    WfMcuFillRlmParam(&info.rBssRlmParam, Channel, Band, (ConnState == 0) ? ApCap : NULL);
    return WfMcuSendCmd(Mcu, WF_CID_SET_BSS_INFO, 0, 1, WF_S2D_CMD_H2N, &info, sizeof(info), 0, 0, NULL, 0, NULL);
}

static NTSTATUS WfMcuSendUpdateStaRec(
    _Inout_ PWF_MCU_CTX Mcu,
    _In_reads_bytes_(6) const UCHAR *Bssid,
    _In_ UCHAR Band,
    _In_ UCHAR StaState,
    _In_ UINT16 Aid,
    _In_ UINT16 CapInfo,
    _In_opt_ const WF_AP_CAP_INFO *ApCap
) {
    WF_CMD_UPDATE_STA_RECORD_T sr;
    RtlZeroMemory(&sr, sizeof(sr));
    sr.ucIndex = 0;
    sr.ucStaType = 0x41; // STA_TYPE_LEGACY_AP
    RtlCopyMemory(sr.aucMacAddr, Bssid, 6);
    sr.u2AssocId = Aid;
    sr.u2ListenInterval = 10;
    sr.ucBssIndex = 0;
    sr.ucDesiredPhyTypeSet = (Band == 2) ? 0x0F : 0x07;
    sr.u2DesiredNonHTRateSet = (Band == 2) ? 0x0FF0 : 0x0FFF;
    sr.u2BSSBasicRateSet = (Band == 2) ? 0x0150 : 0x000F;
    sr.ucIsQoS = 1;
    sr.ucStaState = StaState; // 0 = STA_STATE_1, 2 = STA_STATE_3
    sr.ucMcsSet = 0xFF;
    sr.aucRxMcsBitmask[0] = 0xFF;
    sr.aucRxMcsBitmask[1] = 0xFF;
    sr.ucNeedResp = 0;
    sr.ucWlanIndex = 1;
    sr.ucWlanIndex2 = 0xFF;
    sr.ucAmpduFactorOrOpMode = 3;
    sr.u2CapInfo = CapInfo;
    if (ApCap) {
        sr.ucDesiredPhyTypeSet = ApCap->PhyTypeSet;
        sr.aucRxMcsBitmask[0] = ApCap->HasHt ? ApCap->HtMcs0 : 0;
        sr.aucRxMcsBitmask[1] = (ApCap->HasHt && ApCap->Nss >= 2) ? ApCap->HtMcs1 : 0;
        sr.u2HtCapInfo = ApCap->HasHt ? (UINT16)(ApCap->HtCapInfo & 0x01EFU) : 0;
        sr.u2HtExtendedCap = ApCap->HasHt ? ApCap->HtExtCap : 0;
        sr.ucAmpduParam = ApCap->HasHt ? ApCap->HtAmpduParam : 0;
        if (ApCap->HasVht) {
            UCHAR nss = (ApCap->Nss >= 1) ? ApCap->Nss : 1;
            UINT16 mcsMask = (nss >= 2) ? 0xFFF0U : 0xFFFCU;
            UCHAR chBw = (ApCap->VhtChWidth == 1) ? 2 : ((ApCap->RfSco != 0) ? 1 : 0);
            sr.u4VhtCapInfo = ApCap->VhtCapInfo;
            sr.u2VhtRxMcsMap = (UINT16)(ApCap->VhtRxMcsMap | mcsMask);
            sr.u2VhtRxHighestSupportedDataRate = ApCap->VhtRxHighest;
            sr.u2VhtTxMcsMap = (UINT16)(ApCap->VhtTxMcsMap | mcsMask);
            sr.u2VhtTxHighestSupportedDataRate = ApCap->VhtTxHighest;
            sr.ucVhtOpMode = (UCHAR)((chBw & 0x03U) | (((nss - 1) & 0x07U) << 4));
        }
        if (ApCap->HasHt) {
            sr.fgTxAmpduEn = 1;
            sr.fgRxAmpduEn = 1;
            sr.ucTxBaSize = 64;
            sr.ucRxBaSize = 64;
            sr.fgTxAmsduInAmpdu = 1;
            sr.fgRxAmsduInAmpdu = 1;
            sr.u4MaxAmpduLen = 11454; // 0x2CBE
        }
    }
    NTSTATUS st = WfMcuSendCmd(Mcu, WF_CMD_UPDATE_STA_RECORD, 0, 1, WF_S2D_CMD_H2N, &sr, sizeof(sr), 0, 0, NULL, 0, NULL);
    WifiLog("CMD_UPDATE_STA_RECORD(state=%u aid=%u wtbl=1 band=%u phy=0x%02X ampdu=%u/%u ba=%u/%u cap=0x%04X) st=0x%08X",
        StaState, Aid, Band, sr.ucDesiredPhyTypeSet, sr.fgTxAmpduEn, sr.fgRxAmpduEn, sr.ucTxBaSize, sr.ucRxBaSize, CapInfo, st);
    return st;
}

static VOID WfMcuLogTxDoneDiag(_In_ PWF_MCU_CTX Mcu, _In_z_ const CHAR *Tag) {
    ULONG tcC = 0, tcD = 0, tpC = 0, tpD = 0, reC = 0, reD = 0, rtC = 0, rtD = 0;
    if (Mcu->Dma && Mcu->Dma->DmaBase) {
        tcC = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x08);
        tcD = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_CMD) + 0x0C);
        tpC = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_DATA_PRIO) + 0x08);
        tpD = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_DATA_PRIO) + 0x0C);
        reC = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x08);
        reD = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x0C);
        rtC = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_TXDONE0) + 0x08);
        rtD = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_TXDONE0) + 0x0C);
    }
    LONG cap = Mcu->LastTxDoneIdx;
    LONG tdCap = Mcu->LastTxDoneEvtIdx;
    LONG dbgCap = Mcu->LastFwDbgIdx;
    WifiLog("TXDONE_DIAG[%s]: TxCmd(15)=%lu/%lu TxPrio(2)=%lu/%lu RxEvt(2)=%lu/%lu RxTxDone0(1)=%lu/%lu total=%ld cap=%ld evt0F=%ld fwDbg=%ld",
        Tag, tcC, tcD, tpC, tpD, reC, reD, rtC, rtD, Mcu->RxTxDoneTotal, cap, tdCap, dbgCap);
    LONG tdShow = (tdCap > 8) ? 8 : tdCap;
    for (LONG i = 0; i < tdShow; i++) {
        ULONG tlen = Mcu->LastTxDoneEvtLens[i];
        const UCHAR *raw = Mcu->LastTxDoneEvtRaw[i];
        if (tlen >= 27) {
            UCHAR pid = raw[0x0C];
            UCHAR st = raw[0x0D];
            UINT16 sn = *(const UINT16 *)(raw + 0x0E);
            UCHAR widx = raw[0x10];
            UCHAR cnt = raw[0x11];
            UCHAR flag = raw[0x14];
            UCHAR tid = raw[0x15];
            UCHAR flush = raw[0x1A];
            WifiLog("TX_DONE_EVT[%s #%ld len=%lu]: pid=%u st=%u sn=%u widx=%u cnt=%u flag=0x%02X tid=%u flush=%u",
                Tag, i, tlen, pid, st, sn, widx, cnt, flag, tid, flush);
        }
        CHAR lbl[48];
        RtlStringCbPrintfA(lbl, sizeof(lbl), "TX_DONE_EVT_RAW[%s #%ld len=%lu]", Tag, i, tlen);
        ULONG hlen = (tlen > 32) ? 32 : tlen;
        if (hlen > 0) WifiLogHex(lbl, raw, hlen);
    }
    LONG dbgShow = (dbgCap > 8) ? 8 : dbgCap;
    for (LONG i = 0; i < dbgShow; i++) {
        WifiLog("FW_DBG_CAP[%s #%ld len=%lu]: %s", Tag, i, Mcu->LastFwDbgLens[i], Mcu->LastFwDbgStr[i]);
    }
    LONG show = (cap > 8) ? 8 : cap;
    for (LONG i = 0; i < show; i++) {
        CHAR lbl[48];
        RtlStringCbPrintfA(lbl, sizeof(lbl), "TXDONE[%s #%ld len=%lu]", Tag, i, Mcu->LastTxDoneLens[i]);
        ULONG hlen = Mcu->LastTxDoneLens[i];
        if (hlen > 32) hlen = 32;
        if (hlen > 0) WifiLogHex(lbl, Mcu->LastTxDoneRaw[i], hlen);
    }
}

static VOID WfMcuDumpPostConnDiag(_In_ PWF_MCU_CTX Mcu, _In_z_ const CHAR *Tag) {
    ULONG r0C = 0, r0D = 0, r1C = 0, r1D = 0, t0C = 0, t0D = 0, rtC = 0, rtD = 0, reC = 0, reD = 0;
    if (Mcu->Dma && Mcu->Dma->DmaBase) {
        r0C = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_DATA0) + 0x08);
        r0D = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_DATA0) + 0x0C);
        r1C = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_DATA1) + 0x08);
        r1D = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_DATA1) + 0x0C);
        t0C = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_DATA0) + 0x08);
        t0D = WfRd32(Mcu->Dma->DmaBase, WFDMA0_TX_RING_BASE(HW_TX_RING_DATA0) + 0x0C);
        rtC = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_TXDONE0) + 0x08);
        rtD = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_TXDONE0) + 0x0C);
        reC = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x08);
        reD = WfRd32(Mcu->Dma->DmaBase, WFDMA0_RX_RING_BASE(HW_RX_RING_EVT) + 0x0C);
    }
    LONG rxCap = Mcu->DiagRxIdx;
    LONG eaCap = Mcu->DiagEapolRxIdx;
    LONG txCap = Mcu->DiagTxIdx;
    WifiLog("CONN_DIAG[%s]: RxData0=%lu/%lu RxData1=%lu/%lu TxData0=%lu/%lu RxTxd=%lu/%lu RxEvt=%lu/%lu fifo=%lu rxDrop=%ld rxPop=%ld(last=%ld notif=%ld) txPop=%ld txSkip=%ld txTok(alloc=%ld freed=%ld free=%lu busy=%ld dup=%ld rep=v%lu/%lu/%lu) eapolRx=%ld eapolTx=%ld deauth=%ld(r=%u) diagRx=%ld diagTx=%ld",
        Tag, r0C, r0D, r1C, r1D, t0C, t0D, rtC, rtD, reC, reD,
        Mcu->RxCount, Mcu->RxFifoDropCount, Mcu->DiagRxPopCount, Mcu->DiagRxLastLen, Mcu->DiagRxNotifySeen,
        Mcu->DiagTxPopCount, Mcu->DiagTxSkipConn,
        Mcu->Dma ? Mcu->Dma->TxTokenAllocCount : 0,
        Mcu->Dma ? Mcu->Dma->TxTokenFreedCount : 0,
        Mcu->Dma ? WfWfdmaFreeTxTokenCount(Mcu->Dma) : 0,
        Mcu->Dma ? Mcu->Dma->TxTokenBusyCount : 0,
        Mcu->Dma ? Mcu->Dma->TxTokenDupFreeCount : 0,
        Mcu->LastMsduRepVer, Mcu->LastMsduRepCnt, Mcu->LastMsduRepFirstTok,
        Mcu->RxEapolCount, Mcu->TxEapolCount,
        Mcu->DiagDeauthCount, Mcu->DiagLastDeauthReason, rxCap, txCap);
    LONG rxShow = (rxCap > 16) ? 16 : rxCap;
    for (LONG i = 0; i < rxShow; i++) {
        WifiLog("  DRX[%s #%ld]: r=%lu len=%lu hdrOff=%lu pay=%lu ht=%u ch=%u fc=0x%04X DW=(%08X %08X %08X %08X)",
            Tag, i, Mcu->DiagRxRing[i], Mcu->DiagRxLen[i], Mcu->DiagRxHdrOff[i], Mcu->DiagRxPayLen[i],
            Mcu->DiagRxHdrTran[i], Mcu->DiagRxCh[i], Mcu->DiagRxFc[i],
            Mcu->DiagRxDw[i][0], Mcu->DiagRxDw[i][1], Mcu->DiagRxDw[i][2], Mcu->DiagRxDw[i][3]);
        CHAR lbl[48];
        RtlStringCbPrintfA(lbl, sizeof(lbl), "  DRX_PAY[%s #%ld]", Tag, i);
        ULONG sl = (Mcu->DiagRxPayLen[i] > 32) ? 32 : Mcu->DiagRxPayLen[i];
        if (sl > 0) WifiLogHex(lbl, Mcu->DiagRxSample[i], sl);
    }
    LONG eaShow = (eaCap > 8) ? 8 : eaCap;
    for (LONG i = 0; i < eaShow; i++) {
        CHAR lbl[48];
        RtlStringCbPrintfA(lbl, sizeof(lbl), "  DEAPOL_RX[%s #%ld ht=%u len=%lu]", Tag, i, Mcu->DiagEapolRxHdrTran[i], Mcu->DiagEapolRxLen[i]);
        ULONG el = (Mcu->DiagEapolRxLen[i] > 32) ? 32 : Mcu->DiagEapolRxLen[i];
        if (el > 0) WifiLogHex(lbl, Mcu->DiagEapolRxRaw[i], el);
    }
    LONG txShow = (txCap > 8) ? 8 : txCap;
    for (LONG i = 0; i < txShow; i++) {
        CHAR lbl[64];
        RtlStringCbPrintfA(lbl, sizeof(lbl), "  DTX[%s #%ld len=%lu eth=0x%04X st=0x%08X td0=%lu/%lu]",
            Tag, i, Mcu->DiagTxLen[i], Mcu->DiagTxEthType[i], Mcu->DiagTxSt[i], Mcu->DiagTxCidx[i], Mcu->DiagTxDidx[i]);
        ULONG tl = (Mcu->DiagTxLen[i] > 24) ? 24 : Mcu->DiagTxLen[i];
        if (tl > 0) WifiLogHex(lbl, Mcu->DiagTxRaw[i], tl);
    }
}

static NTSTATUS WfMcuConnectOpenOrWpa(
    _Inout_ PWF_MCU_CTX Mcu,
    _In_reads_bytes_(6) const UCHAR *Bssid,
    _In_ UCHAR Channel,
    _In_reads_bytes_(SsidLen) const UCHAR *Ssid,
    _In_ UCHAR SsidLen,
    _In_reads_bytes_opt_(RsnIeLen) const UCHAR *RsnIe,
    _In_ ULONG RsnIeLen
) {
    if (!Mcu->FwReady) return STATUS_DEVICE_NOT_READY;
    if (Mcu->WmBssConnected) {
        (VOID)WfMcuSendSetBssInfo(Mcu, Mcu->TargetBssid, NULL, 0, Mcu->TargetChannel, Mcu->TargetBand, 1, 0, 0, NULL);
        MtkDelayMs(10);
        (VOID)WfMcuPollAllRx(Mcu);
        WfWfdmaResetTxTokens(Mcu->Dma);
        Mcu->WmBssConnected = FALSE;
        Mcu->Connected = FALSE;
    }
    RtlZeroMemory(&Mcu->ApCap, sizeof(Mcu->ApCap));
    InterlockedExchange(&Mcu->TxTokensFreedPending, 0);
    Mcu->PairwiseKeyInstalled = FALSE;
    if (!Mcu->DevInfoActive) (VOID)WfMcuSetDevInfoActive(Mcu, TRUE);

    RtlCopyMemory(Mcu->TargetBssid, Bssid, 6);
    Mcu->TargetChannel = Channel;
    Mcu->TargetBand = (Channel > 14) ? 2 : 1;
    BOOLEAN isEncrypted = (RsnIe != NULL && RsnIeLen > 0);
    UCHAR authMode = isEncrypted ? 7 : 0;   // 7 = AUTH_MODE_WPA2PSK, 0 = OPEN
    UCHAR encStatus = isEncrypted ? ((RsnIeLen >= 14 && RsnIe[13] == 2) ? 4 : 6) : 0;  // 4 = TKIP, 6 = AES/CCMP, 0 = disabled
    UINT16 capInfo = isEncrypted ? 0x0411 : 0x0401;

    // Reset lockless post-connect diagnostics
    Mcu->PostConnActive = 0;
    Mcu->DiagRxIdx = 0;
    Mcu->DiagDeauthCount = 0;
    Mcu->DiagLastDeauthReason = 0;
    Mcu->DiagEapolRxIdx = 0;
    Mcu->DiagTxIdx = 0;
    Mcu->DiagRxPopCount = 0;
    Mcu->DiagRxLastLen = 0;
    Mcu->DiagRxNotifySeen = 0;
    Mcu->DiagTxPopCount = 0;
    Mcu->DiagTxSkipConn = 0;
    Mcu->RxEapolCount = 0;
    Mcu->TxEapolCount = 0;

    // 1. Request Channel Privilege so radio actually tunes to AP's channel
    WF_CMD_CH_PRIVILEGE chReq;
    RtlZeroMemory(&chReq, sizeof(chReq));
    chReq.ucBssIndex = 0;
    chReq.ucTokenID = ++Mcu->ChPrivToken;
    chReq.ucAction = 0; // CMD_CH_ACTION_REQ
    chReq.ucPrimaryChannel = Channel;
    chReq.ucRfSco = 0;  // SCN
    chReq.ucRfBand = Mcu->TargetBand;
    chReq.ucRfChannelWidth = 0; // 20 MHz
    chReq.ucReqType = 0; // CH_REQ_TYPE_JOIN
    chReq.u4MaxInterval = 2500;
    KeClearEvent(&Mcu->ChPrivEvent);
    NTSTATUS chSt = WfMcuSendCmd(Mcu, WF_CID_CH_PRIVILEGE, 0, 1, WF_S2D_CMD_H2N, &chReq, sizeof(chReq), 0, 0, NULL, 0, NULL);
    LARGE_INTEGER zeroTo;
    zeroTo.QuadPart = 0;
    NTSTATUS chWait = STATUS_TIMEOUT;
    for (int cw = 0; cw < 100; cw++) {
        WfMcuPollAllRx(Mcu);
        chWait = KeWaitForSingleObject(&Mcu->ChPrivEvent, Executive, KernelMode, FALSE, &zeroTo);
        if (chWait == STATUS_SUCCESS) break;
        MtkDelayMs(5);
    }
    WifiLog("CH_PRIVILEGE(REQ ch=%u band=%u tok=%u) send=0x%08X wait=0x%08X", Channel, Mcu->TargetBand, chReq.ucTokenID, chSt, chWait);

    // 2. Pre-Auth WM setup (STA_STATE_1 only — do NOT call CMD_SET_BSS_INFO before Auth/Assoc!)
    (VOID)WfMcuSendUpdateStaRec(Mcu, Bssid, Mcu->TargetBand, 0 /*STA_STATE_1*/, 0, capInfo, NULL);

    // 3. Send 802.11 Open Authentication Request
    UCHAR auth[30] = { 0 };
    WF_DOT11_HDR *ah = (WF_DOT11_HDR *)auth;
    ah->FrameControl = 0x00B0; // Mgmt Auth
    RtlCopyMemory(ah->Addr1, Bssid, 6);
    RtlCopyMemory(ah->Addr2, Mcu->MacAddr, 6);
    RtlCopyMemory(ah->Addr3, Bssid, 6);
    auth[24] = 0; auth[25] = 0; // Open system
    auth[26] = 1; auth[27] = 0; // Seq 1
    auth[28] = 0; auth[29] = 0; // Status 0

    KeClearEvent(&Mcu->AuthEvent);
    Mcu->LastAuthStatus = 0xFFFF;
    Mcu->LastTxDoneIdx = 0;
    Mcu->LastTxDoneEvtIdx = 0;
    Mcu->LastFwDbgIdx = 0;
    UCHAR authQIdx = 0; // TC4 DestPort=1, default msdu[0x50]==0 -> Q_IDX=0
    NTSTATUS st = WfMcuSendRawMgmtEx(Mcu, auth, sizeof(auth), authQIdx);
    if (!NT_SUCCESS(st)) goto abort_ch;

    for (int aw = 0; aw < 200; aw++) {
        WfMcuPollAllRx(Mcu);
        if (Mcu->LastAuthStatus != 0xFFFF) break;
        if (aw == 80) {
            authQIdx = 16; // ALTX0 (msdu[0x50]==1 -> (1 & 1) << 4)
            (VOID)WfMcuSendRawMgmtEx(Mcu, auth, sizeof(auth), authQIdx);
        }
        MtkDelayMs(10);
    }
    WfMcuLogTxDoneDiag(Mcu, "POST_AUTH");
    if (Mcu->LastAuthStatus != 0) {
        WifiLog("AUTH failed/timeout status=0x%X txDone=%ld lastTxf=(%08X %08X %08X %08X)",
            Mcu->LastAuthStatus, Mcu->RxTxDoneTotal,
            Mcu->LastTxFreeDw0, Mcu->LastTxFreeDw1, Mcu->LastTxFreeDw2, Mcu->LastTxFreeDw3);
        st = STATUS_CONNECTION_REFUSED;
        goto abort_ch;
    }
    Mcu->LastMgmtQIdx = authQIdx;
    WifiLog("AUTH_OK: status=0x%04X q=%u", Mcu->LastAuthStatus, authQIdx);

    // 4. Send 802.11 Association Request (SSID + rates + WMM + RSN + HT + VHT + ExtCap)
    UCHAR assoc[512] = { 0 };
    WF_DOT11_HDR *ash = (WF_DOT11_HDR *)assoc;
    ash->FrameControl = 0x0000; // Mgmt Assoc Req
    RtlCopyMemory(ash->Addr1, Bssid, 6);
    RtlCopyMemory(ash->Addr2, Mcu->MacAddr, 6);
    RtlCopyMemory(ash->Addr3, Bssid, 6);
    ULONG pos = 24;
    assoc[pos++] = isEncrypted ? 0x11 : 0x01; // Cap: ESS (+ Privacy if RSN)
    assoc[pos++] = 0x04;
    assoc[pos++] = 10; assoc[pos++] = 0; // Listen interval
    assoc[pos++] = 0; assoc[pos++] = SsidLen;
    if (SsidLen > 0) { RtlCopyMemory(assoc + pos, Ssid, SsidLen); pos += SsidLen; }
    if (Mcu->TargetBand == 2) {
        static const UCHAR kSuppRates5G[] = { 1, 8, 0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C };
        RtlCopyMemory(assoc + pos, kSuppRates5G, sizeof(kSuppRates5G));
        pos += sizeof(kSuppRates5G);
    } else {
        static const UCHAR kSuppRates2G[] = { 1, 8, 0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24 };
        RtlCopyMemory(assoc + pos, kSuppRates2G, sizeof(kSuppRates2G));
        pos += sizeof(kSuppRates2G);
        static const UCHAR kExtRates2G[] = { 50, 4, 0x30, 0x48, 0x60, 0x6C };
        RtlCopyMemory(assoc + pos, kExtRates2G, sizeof(kExtRates2G));
        pos += sizeof(kExtRates2G);
    }
    static const UCHAR kWmmIe[] = { 0xDD, 7, 0x00, 0x50, 0xF2, 0x02, 0x00, 0x01, 0x00 };
    RtlCopyMemory(assoc + pos, kWmmIe, sizeof(kWmmIe));
    pos += sizeof(kWmmIe);
    if (isEncrypted && pos + RsnIeLen <= sizeof(assoc)) {
        RtlCopyMemory(assoc + pos, RsnIe, RsnIeLen);
        pos += RsnIeLen;
    }
    static const UCHAR kHtCapIe[28] = {
        45, 26,
        0xEF, 0x01, // HtCapInfo: LDPC, 40MHz, SMPS off, SGI20/40, TxSTBC, RxSTBC 1-SS
        0x17,       // A-MPDU param: 64K max len, 4 us density
        0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, // 2x2 MCS 0..15
        0, 0,       // HtExtCap
        0, 0, 0, 0, // TxBfCap
        0           // AselCap
    };
    if (pos + sizeof(kHtCapIe) <= sizeof(assoc)) {
        RtlCopyMemory(assoc + pos, kHtCapIe, sizeof(kHtCapIe));
        pos += sizeof(kHtCapIe);
    }
    if (Mcu->TargetBand == 2) {
        static const UCHAR kVhtCapIe[14] = {
            191, 12,
            0xB2, 0x71, 0x80, 0x03, // VhtCapInfo: 0x038071B2 (11454 B, 80 MHz, LDPC, SGI80, STBC, SU-BFee, exp=7)
            0xFA, 0xFF,             // RxMcsMap: 2SS MCS 0-9
            0x11, 0x03,             // RxHighest: 785 Mbps
            0xFA, 0xFF,             // TxMcsMap: 2SS MCS 0-9
            0x11, 0x03              // TxHighest: 785 Mbps
        };
        if (pos + sizeof(kVhtCapIe) <= sizeof(assoc)) {
            RtlCopyMemory(assoc + pos, kVhtCapIe, sizeof(kVhtCapIe));
            pos += sizeof(kVhtCapIe);
        }
    }
    static const UCHAR kExtCapIe[10] = { 127, 8, 0, 0, 0x08, 0, 0, 0, 0, 0x40 };
    if (pos + sizeof(kExtCapIe) <= sizeof(assoc)) {
        RtlCopyMemory(assoc + pos, kExtCapIe, sizeof(kExtCapIe));
        pos += sizeof(kExtCapIe);
    }

    // Save Assoc Request so WiFiCx gets body (LastAssocReq + 24) for 4-way handshake
    ULONG saveReq = (pos > sizeof(Mcu->LastAssocReq)) ? sizeof(Mcu->LastAssocReq) : pos;
    RtlCopyMemory(Mcu->LastAssocReq, assoc, saveReq);
    Mcu->LastAssocReqLen = saveReq;

    KeClearEvent(&Mcu->AssocEvent);
    Mcu->LastAssocStatus = 0xFFFF;
    Mcu->LastAssocRespLen = 0;
    Mcu->LastTxDoneIdx = 0;
    Mcu->LastTxDoneEvtIdx = 0;
    Mcu->LastFwDbgIdx = 0;
    UCHAR assocQIdx = authQIdx;
    st = WfMcuSendRawMgmtEx(Mcu, assoc, pos, assocQIdx);
    if (!NT_SUCCESS(st)) goto abort_ch;

    for (int asw = 0; asw < 200; asw++) {
        WfMcuPollAllRx(Mcu);
        if (Mcu->LastAssocStatus != 0xFFFF) break;
        if (asw == 80) {
            assocQIdx = (authQIdx == 0) ? 16 : 0;
            (VOID)WfMcuSendRawMgmtEx(Mcu, assoc, pos, assocQIdx);
        }
        MtkDelayMs(10);
    }
    WfMcuLogTxDoneDiag(Mcu, "POST_ASSOC");
    if (Mcu->LastAssocRespLen > 24) {
        ULONG rbl = Mcu->LastAssocRespLen - 24;
        if (rbl > 128) rbl = 128;
        WifiLogHex("ASSOC_RESP_BODY", Mcu->LastAssocResp + 24, rbl);
    }
    if (Mcu->LastAssocStatus != 0) {
        WifiLog("ASSOC failed/timeout status=0x%X txDone=%ld lastTxf=(%08X %08X %08X %08X)",
            Mcu->LastAssocStatus, Mcu->RxTxDoneTotal,
            Mcu->LastTxFreeDw0, Mcu->LastTxFreeDw1, Mcu->LastTxFreeDw2, Mcu->LastTxFreeDw3);
        st = STATUS_CONNECTION_REFUSED;
        goto abort_ch;
    }
    Mcu->LastMgmtQIdx = assocQIdx;
    Mcu->PostConnActive = 1;
    WifiLog("ASSOC_OK: status=0x%04X len=%lu q=%u", Mcu->LastAssocStatus, Mcu->LastAssocRespLen, assocQIdx);

    // 5. Parse AP HT/VHT IEs from AssocResp (falling back to BssCache Beacon/ProbeResp)
    RtlZeroMemory(&Mcu->ApCap, sizeof(Mcu->ApCap));
    if (Mcu->LastAssocRespLen > 30) {
        WfMcuParseIeBlock(Mcu->LastAssocResp + 30, Mcu->LastAssocRespLen - 30, &Mcu->ApCap);
    }
    {
        KIRQL bOld;
        KeAcquireSpinLock(&Mcu->BssLock, &bOld);
        for (ULONG bi = 0; bi < Mcu->BssCount && bi < WF_MAX_BSS_CACHE; bi++) {
            if (Mcu->BssCache[bi].Valid &&
                RtlCompareMemory(Mcu->BssCache[bi].Bssid, Bssid, 6) == 6 &&
                Mcu->BssCache[bi].FrameLen > 36) {
                WfMcuParseIeBlock(Mcu->BssCache[bi].Frame + 36, Mcu->BssCache[bi].FrameLen - 36, &Mcu->ApCap);
                break;
            }
        }
        KeReleaseSpinLock(&Mcu->BssLock, bOld);
    }
    WfMcuFinalizeApCap(&Mcu->ApCap, Channel, Mcu->TargetBand);
    WifiLog("AP_CAP_NEG: phy=0x%02X nss=%u speed=%u ht=%u(cap=0x%04X ampdu=0x%02X mcs=%02X%02X sco=%u) vht=%u(cap=0x%08X bw=%u seg0=%u rxMcs=0x%04X txMcs=0x%04X)",
        Mcu->ApCap.PhyTypeSet, Mcu->ApCap.Nss, Mcu->ApCap.LinkSpeedKbps,
        Mcu->ApCap.HasHt ? 1 : 0, Mcu->ApCap.HtCapInfo, Mcu->ApCap.HtAmpduParam, Mcu->ApCap.HtMcs0, Mcu->ApCap.HtMcs1, Mcu->ApCap.RfSco,
        Mcu->ApCap.HasVht ? 1 : 0, Mcu->ApCap.VhtCapInfo, Mcu->ApCap.VhtChWidth, Mcu->ApCap.VhtSeg0, Mcu->ApCap.VhtRxMcsMap, Mcu->ApCap.VhtTxMcsMap);

    // 6. Extract AID, update WM STA_REC to STATE_3 (2), commit BSS_INFO (0 = CONNECTED) + RLM_PARAM
    UINT16 aid = 0;
    if (Mcu->LastAssocRespLen >= 30) {
        aid = (UINT16)(*(const UINT16 *)(Mcu->LastAssocResp + 28) & 0x3FFFU);
    }
    (VOID)WfMcuSendUpdateStaRec(Mcu, Bssid, Mcu->TargetBand, 2 /*STA_STATE_3*/, aid, capInfo, &Mcu->ApCap);
    NTSTATUS bssSt = WfMcuSendSetBssInfo(Mcu, Bssid, Ssid, SsidLen, Channel, Mcu->TargetBand, 0, authMode, encStatus, &Mcu->ApCap);
    if (NT_SUCCESS(bssSt)) {
        Mcu->WmBssConnected = TRUE;
    }
    WifiLog("CMD_SET_BSS_INFO(connected=0 band=%u ch=%u aid=%u phy=0x%02X nss=%u) st=0x%08X",
        Mcu->TargetBand, Channel, aid, Mcu->ApCap.PhyTypeSet, Mcu->ApCap.Nss, bssSt);

    WF_CMD_SET_BSS_RLM_PARAM rlm;
    WfMcuFillRlmParam(&rlm, Channel, Mcu->TargetBand, &Mcu->ApCap);
    (VOID)WfMcuSendCmd(Mcu, WF_CID_SET_BSS_RLM_PARAM, 0, 1, WF_S2D_CMD_H2N, &rlm, sizeof(rlm), 0, 0, NULL, 0, NULL);

    MtkDelayMs(10); // let WM commit STA_REC + BSS_INFO + RLM_PARAM before releasing temporary JOIN privilege

    // Abort temporary JOIN channel privilege (BSS is now connected on channel)
    chReq.ucAction = 1;
    (VOID)WfMcuSendCmd(Mcu, WF_CID_CH_PRIVILEGE, 0, 1, WF_S2D_CMD_H2N, &chReq, sizeof(chReq), 0, 0, NULL, 0, NULL);

    Mcu->Connected = TRUE;
    WifiLog("CONNECTED to %02X:%02X:%02X:%02X:%02X:%02X ch=%u aid=%u enc=%u!",
        Bssid[0], Bssid[1], Bssid[2], Bssid[3], Bssid[4], Bssid[5], Channel, aid, isEncrypted ? 1 : 0);
    return STATUS_SUCCESS;

abort_ch:
    chReq.ucAction = 1;
    (VOID)WfMcuSendCmd(Mcu, WF_CID_CH_PRIVILEGE, 0, 1, WF_S2D_CMD_H2N, &chReq, sizeof(chReq), 0, 0, NULL, 0, NULL);
    return st;
}

static UCHAR WfMapWdiCipherToMtk(_In_ ULONG WdiCipher) {
    switch (WdiCipher) {
    case 0x01: return WF_CIPHER_SUITE_WEP40;
    case 0x02: return WF_CIPHER_SUITE_TKIP;
    case 0x04: return WF_CIPHER_SUITE_CCMP;
    case 0x05: return WF_CIPHER_SUITE_WEP104;
    case 0x06: return WF_CIPHER_SUITE_BIP;
    case 0x08: return WF_CIPHER_SUITE_GCMP_128;
    case 0x09: return WF_CIPHER_SUITE_GCMP_256;
    case 0x0A: return WF_CIPHER_SUITE_CCMP_256;
    default:   return WF_CIPHER_SUITE_NONE;
    }
}

static NTSTATUS WfMcuAddRemoveKey(
    _Inout_ PWF_MCU_CTX Mcu,
    _In_ BOOLEAN Add,
    _In_ BOOLEAN IsPairwise,
    _In_reads_bytes_(6) const UCHAR *PeerMac,
    _In_ ULONG WdiCipherAlgo,
    _In_ UINT8 KeyId,
    _In_reads_bytes_opt_(KeyLen) const UCHAR *KeyBuf,
    _In_ ULONG KeyLen,
    _In_reads_bytes_opt_(RscLen) const UCHAR *Rsc,
    _In_ ULONG RscLen
) {
    if (!Mcu->FwReady) return STATUS_DEVICE_NOT_READY;
    WF_CMD_802_11_KEY cmd;
    RtlZeroMemory(&cmd, sizeof(cmd));
    cmd.ucAddRemove = Add ? 1 : 0;
    cmd.ucTxKey = IsPairwise ? 1 : 0;
    cmd.ucKeyType = IsPairwise ? 1 : 0;
    cmd.ucIsAuthenticator = 0;
    if (PeerMac) RtlCopyMemory(cmd.aucPeerAddr, PeerMac, 6);
    cmd.ucBssIdx = 0;
    cmd.ucAlgorithmId = WfMapWdiCipherToMtk(WdiCipherAlgo);
    cmd.ucKeyId = KeyId;
    cmd.ucWlanIndex = IsPairwise ? 1 : 4;
    if (Add && KeyBuf && KeyLen > 0) {
        ULONG cpy = (KeyLen > sizeof(cmd.aucKeyMaterial)) ? sizeof(cmd.aucKeyMaterial) : KeyLen;
        cmd.ucKeyLen = (UINT8)cpy;
        RtlCopyMemory(cmd.aucKeyMaterial, KeyBuf, cpy);
    }
    if (Add && Rsc && RscLen > 0) {
        ULONG rcpy = (RscLen > sizeof(cmd.aucKeyRsc)) ? sizeof(cmd.aucKeyRsc) : RscLen;
        RtlCopyMemory(cmd.aucKeyRsc, Rsc, rcpy);
    }
    NTSTATUS st = WfMcuSendCmd(Mcu, WF_CMD_ADD_REMOVE_KEY, 0, 1, WF_S2D_CMD_H2N, &cmd, sizeof(cmd), 0, 0, NULL, 0, NULL);
    if (NT_SUCCESS(st) && IsPairwise) {
        Mcu->PairwiseKeyInstalled = Add;
    }
    WifiLog("CMD_ADD_REMOVE_KEY(add=%u pw=%u alg=%u id=%u len=%u wtbl=%u) st=0x%08X",
        cmd.ucAddRemove, cmd.ucKeyType, cmd.ucAlgorithmId, cmd.ucKeyId, cmd.ucKeyLen, cmd.ucWlanIndex, st);
    return st;
}

static NTSTATUS WfMcuSetDefaultKeyId(_Inout_ PWF_MCU_CTX Mcu, _In_ UINT8 KeyId) {
    if (!Mcu->FwReady) return STATUS_DEVICE_NOT_READY;
    WF_CMD_DEFAULT_KEY_ID cmd;
    cmd.ucBssIdx = 0;
    cmd.ucKeyId = KeyId;
    cmd.ucUnicast = 1;
    cmd.ucMulticast = 1;
    NTSTATUS st = WfMcuSendCmd(Mcu, WF_CID_DEFAULT_KEY_ID, 0, 1, WF_S2D_CMD_H2N, &cmd, sizeof(cmd), 0, 0, NULL, 0, NULL);
    WifiLog("CMD_DEFAULT_KEY_ID(keyId=%u) st=0x%08X", KeyId, st);
    return st;
}

static VOID WfMcuDisconnect(_Inout_ PWF_MCU_CTX Mcu) {
    if (Mcu->Connected) {
        UCHAR deauth[26] = { 0 };
        WF_DOT11_HDR *dh = (WF_DOT11_HDR *)deauth;
        dh->FrameControl = 0x00C0; // Deauth
        RtlCopyMemory(dh->Addr1, Mcu->TargetBssid, 6);
        RtlCopyMemory(dh->Addr2, Mcu->MacAddr, 6);
        RtlCopyMemory(dh->Addr3, Mcu->TargetBssid, 6);
        deauth[24] = 3; // Leaving BSS
        (VOID)WfMcuSendRawMgmt(Mcu, deauth, sizeof(deauth));
    }
    if (Mcu->Connected || Mcu->WmBssConnected) {
        (VOID)WfMcuSendSetBssInfo(Mcu, Mcu->TargetBssid, NULL, 0, Mcu->TargetChannel, Mcu->TargetBand, 1, 0, 0, NULL);
        MtkDelayMs(10);
        (VOID)WfMcuPollAllRx(Mcu);
        WfWfdmaResetTxTokens(Mcu->Dma);
    }
    RtlZeroMemory(&Mcu->ApCap, sizeof(Mcu->ApCap));
    InterlockedExchange(&Mcu->TxTokensFreedPending, 0);
    Mcu->Connected = FALSE;
    Mcu->WmBssConnected = FALSE;
    Mcu->PairwiseKeyInstalled = FALSE;
    Mcu->PostConnActive = 0;
}

static VOID WfMcuInit(_Inout_ PWF_MCU_CTX Mcu, _In_ PWIFI_HW_REGS Hw, _In_ PWF_WFDMA_CTX Dma) {
    RtlZeroMemory(Mcu, sizeof(*Mcu));
    Mcu->Hw = Hw;
    Mcu->Dma = Dma;
    KeInitializeSpinLock(&Mcu->SeqLock);
    KeInitializeSpinLock(&Mcu->BssLock);
    KeInitializeSpinLock(&Mcu->RxFifoLock);
    KeInitializeMutex(&Mcu->CmdLock, 0);
    KeInitializeEvent(&Mcu->EvtArrived, NotificationEvent, FALSE);
    KeInitializeEvent(&Mcu->ChPrivEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Mcu->AuthEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Mcu->AssocEvent, NotificationEvent, FALSE);
    WfMcuLoadNvram(Mcu);
}

#ifdef __cplusplus
}
#endif

#endif // _MT6899_MCU_H_
