#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/ArmLib.h>

#include <Guid/EventGroup.h>
#include <Protocol/Cpu.h>
#include <Protocol/DevicePath.h>
#include <Protocol/UfsHostController.h>
#include <Protocol/UfsHostControllerPlatform.h>

#define MT6899_UFSHCI_BASE     0x112B0000
#define MT6899_UFSHCI_CAP      0x0000
#define MT6899_UFSHCI_VER      0x0008
#define MT6899_UFSHCI_IS       0x0020
#define MT6899_UFSHCI_IE       0x0024
#define MT6899_UFSHCI_HCS      0x0030
#define MT6899_UFSHCI_HCE      0x0034
#define MT6899_UFSHCI_UECPA    0x0038
#define MT6899_UFSHCI_UECDL    0x003C
#define MT6899_UFSHCI_UECDME   0x0048
#define MT6899_UFSHCI_UTRLDBR  0x0058
#define MT6899_UFSHCI_UTRLCLR  0x005C
#define MT6899_UFSHCI_UTRLRSR  0x0060
#define MT6899_UFSHCI_UTMRLDBR 0x0078
#define MT6899_UFSHCI_UTMRLCLR 0x007C
#define MT6899_UFSHCI_UTMRLRSR 0x0080
#define MT6899_UFSHCI_UICCMD   0x0090
#define MT6899_UFSHCI_UICARG1  0x0094
#define MT6899_UFSHCI_UICARG2  0x0098
#define MT6899_UFSHCI_UICARG3  0x009C

#define MT6899_UFS_IS_UPMS     BIT4
#define MT6899_UFS_IS_UCCS     BIT10
#define MT6899_UFS_HCS_DP      BIT0
#define MT6899_UFS_HCS_UCRDY   BIT3

#define MT6899_UIC_DME_GET       0x01
#define MT6899_UIC_DME_SET       0x02
#define MT6899_UIC_DME_PEER_GET  0x03

#define PA_ACTIVETXDATALANES       0x1560
#define PA_CONNECTEDTXDATALANES    0x1561
#define PA_TXGEAR                  0x1568
#define PA_TXTERMINATION           0x1569
#define PA_HSSERIES                0x156A
#define PA_PWRMODE                 0x1571
#define PA_ACTIVERXDATALANES       0x1580
#define PA_CONNECTEDRXDATALANES    0x1581
#define PA_RXGEAR                  0x1583
#define PA_RXTERMINATION           0x1584
#define PA_MAXRXHSGEAR             0x1587
#define PA_PWRMODEUSERDATA0        0x15B0
#define PA_PWRMODEUSERDATA1        0x15B1
#define PA_PWRMODEUSERDATA2        0x15B2
#define PA_PWRMODEUSERDATA3        0x15B3
#define PA_PWRMODEUSERDATA4        0x15B4
#define PA_PWRMODEUSERDATA5        0x15B5
#define PA_TXHSADAPTTYPE           0x15D4
#define DME_FC0_PROTECTION_TIMEOUT 0xD041
#define DME_TC0_REPLAY_TIMEOUT     0xD042
#define DME_AFC0_REQ_TIMEOUT       0xD043

// MediaTek SiP SMC for UFS hardware control
#define MTK_SIP_UFS_CONTROL       0xC2000276
#define UFS_MTK_SIP_DEVICE_RESET  2

STATIC
VOID
ArmSmcCall (
  IN  UINT64  Fid,
  IN  UINT64  A1,
  IN  UINT64  A2,
  IN  UINT64  A3
  )
{
  register UINT64 r0 __asm__("x0") = Fid;
  register UINT64 r1 __asm__("x1") = A1;
  register UINT64 r2 __asm__("x2") = A2;
  register UINT64 r3 __asm__("x3") = A3;

  __asm__ volatile (
    "smc #0\n"
    : "+r"(r0), "+r"(r1), "+r"(r2), "+r"(r3)
    :
    : "memory", "x4", "x5", "x6", "x7", "x8", "x9", "x10",
      "x11", "x12", "x13", "x14", "x15", "x16", "x17"
  );
}

STATIC
VOID
Mt6899UfsDeviceReset (
  VOID
  )
{
  DEBUG ((EFI_D_ERROR, "[UFS] Device Reset: Asserting RST_N (SMC 0xC2000276)...\n"));
  ArmSmcCall (MTK_SIP_UFS_CONTROL, UFS_MTK_SIP_DEVICE_RESET, 0, 0);
  gBS->Stall (50); // 50 us active-low reset pulse

  DEBUG ((EFI_D_ERROR, "[UFS] Device Reset: Deasserting RST_N (SMC 0xC2000276)...\n"));
  ArmSmcCall (MTK_SIP_UFS_CONTROL, UFS_MTK_SIP_DEVICE_RESET, 1, 0);
  gBS->Stall (20000); // 20 ms post-reset recovery time

  DEBUG ((EFI_D_ERROR, "[UFS] Device Reset done\n"));
}

STATIC
VOID
Mt6899UfsQuiesceController (
  VOID
  )
{
  UINT32 Timeout;
  UINT32 HceVal;
  UINT32 HcsVal;
  UINT32 DbrVal;

  HceVal = MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_HCE);
  HcsVal = MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_HCS);
  DEBUG ((EFI_D_ERROR, "[UFS] Mt6899 UFS Probe: HCE=0x%X, HCS=0x%X (DP=%d)\n",
    HceVal, HcsVal, HcsVal & 1));

  // If HCE is 0, enable it!
  if ((HceVal & 1) == 0) {
    DEBUG ((EFI_D_ERROR, "[UFS] HCE is 0! Enabling HCE (writing 1 to 0x34)...\n"));
    MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_HCE, 1);
    Timeout = 2000;
    while (((MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_HCE) & 1) == 0) && (Timeout > 0)) {
      gBS->Stall (1000);
      Timeout--;
    }
    DEBUG ((EFI_D_ERROR, "[UFS] HCE after enable: 0x%X\n",
      MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_HCE)));
  }

  // 1. Clear any active doorbells (active-low clear registers per UFSHCI spec)
  DbrVal = MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTRLDBR);
  if (DbrVal != 0) {
    DEBUG ((EFI_D_ERROR, "[UFS] Clearing UTRLDBR doorbells: 0x%X\n", DbrVal));
    MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTRLCLR, ~DbrVal);
  }
  DbrVal = MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTMRLDBR);
  if (DbrVal != 0) {
    DEBUG ((EFI_D_ERROR, "[UFS] Clearing UTMRLDBR doorbells: 0x%X\n", DbrVal));
    MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTMRLCLR, ~DbrVal);
  }

  // 2. Stop Transfer Request List Run-Stop (UTRLRSR)
  MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTRLRSR, 0);
  Timeout = 2000;
  while ((MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTRLRSR) & 1) && (Timeout > 0)) {
    gBS->Stall (1000);
    Timeout--;
  }

  // 3. Stop Task Management Request List Run-Stop (UTMRLRSR)
  MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTMRLRSR, 0);
  Timeout = 2000;
  while ((MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTMRLRSR) & 1) && (Timeout > 0)) {
    gBS->Stall (1000);
    Timeout--;
  }

  // 4. Clear all pending interrupt status flags
  MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_IS, 0xFFFFFFFF);

  ArmDataSynchronizationBarrier ();
  ArmDataMemoryBarrier ();

  DEBUG ((EFI_D_ERROR, "[UFS] Quiesce done. HCE=0x%X, HCS=0x%X\n",
    MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_HCE),
    MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_HCS)));
}

STATIC
BOOLEAN
Mt6899UfsWaitMask (
  IN UINT32  Offset,
  IN UINT32  Mask,
  IN UINT32  Expected,
  IN UINT32  StepUs,
  IN UINT32  TimeoutUs
  )
{
  UINT32  Elapsed = 0;

  while (Elapsed <= TimeoutUs) {
    if ((MmioRead32 (MT6899_UFSHCI_BASE + Offset) & Mask) == Expected) {
      return TRUE;
    }

    if (Elapsed == TimeoutUs) {
      break;
    }

    gBS->Stall (StepUs);
    Elapsed += StepUs;
  }

  return FALSE;
}

STATIC
BOOLEAN
Mt6899UfsExecUicCmd (
  IN  UINT32  Opcode,
  IN  UINT32  Arg1,
  IN  UINT32  Arg2,
  IN  UINT32  Arg3,
  OUT UINT32  *OutArg3 OPTIONAL
  )
{
  UINT32  Res;

  if (!Mt6899UfsWaitMask (MT6899_UFSHCI_HCS, MT6899_UFS_HCS_UCRDY, MT6899_UFS_HCS_UCRDY, 10, 200000)) {
    return FALSE;
  }

  MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_IS, MT6899_UFS_IS_UCCS);
  MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UICARG1, Arg1);
  MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UICARG2, Arg2);
  MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UICARG3, Arg3);
  ArmDataSynchronizationBarrier ();
  MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UICCMD, Opcode);

  if (!Mt6899UfsWaitMask (MT6899_UFSHCI_IS, MT6899_UFS_IS_UCCS, MT6899_UFS_IS_UCCS, 10, 200000)) {
    return FALSE;
  }

  Res = MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UICARG2) & 0xFF;
  if (OutArg3 != NULL) {
    *OutArg3 = MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UICARG3);
  }

  MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_IS, MT6899_UFS_IS_UCCS);
  return (Res == 0);
}

STATIC
BOOLEAN
Mt6899UfsDmeGet (
  IN  UINT32  AttrId,
  OUT UINT32  *Value
  )
{
  return Mt6899UfsExecUicCmd (MT6899_UIC_DME_GET, (AttrId << 16), 0, 0, Value);
}

STATIC
BOOLEAN
Mt6899UfsDmePeerGet (
  IN  UINT32  AttrId,
  OUT UINT32  *Value
  )
{
  return Mt6899UfsExecUicCmd (MT6899_UIC_DME_PEER_GET, (AttrId << 16), 0, 0, Value);
}

STATIC
BOOLEAN
Mt6899UfsDmeSet (
  IN UINT32  AttrId,
  IN UINT32  Value
  )
{
  return Mt6899UfsExecUicCmd (MT6899_UIC_DME_SET, (AttrId << 16), 0, Value, NULL);
}

/**
  Switch UFSHCI 4.0 link after DME_LINKSTARTUP from PWM-G1 to High-Speed (HS-G3, 2 lanes, Rate B).
**/
STATIC
VOID
Mt6899UfsSwitchHighSpeed (
  VOID
  )
{
  UINT32   Ver;
  UINT32   Cap;
  UINT32   Hce;
  UINT32   Hcs;
  UINT32   Pwr;
  UINT32   RxG;
  UINT32   TxG;
  UINT32   ActTxL;
  UINT32   ActRxL;
  UINT32   ConnTx;
  UINT32   ConnRx;
  UINT32   HostMaxHs;
  UINT32   PeerMaxHs;
  UINT32   Series;
  UINT32   Lanes;
  UINT32   MaxG;
  UINT32   Gear;
  UINT32   Upmcrs;
  UINT32   PeerActTxL;
  BOOLEAN  DmeOk;
  BOOLEAN  Upms;

  Ver = MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_VER);
  Cap = MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_CAP);
  Hce = MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_HCE);
  Hcs = MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_HCS);

  if (((Hce & 1U) == 0U) ||
      ((Hcs & 0xFU) != 0xFU) ||
      (MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTRLDBR) != 0U) ||
      (MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTMRLDBR) != 0U)) {
    DEBUG ((DEBUG_ERROR, "[UFS] Skip HS switch: HCE=0x%X HCS=0x%X CAP=0x%X\n", Hce, Hcs, Cap));
    return;
  }

  Pwr       = 0;
  RxG       = 0;
  TxG       = 0;
  ActTxL    = 0;
  ActRxL    = 0;
  ConnTx    = 1;
  ConnRx    = 1;
  HostMaxHs = 1;
  PeerMaxHs = 1;

  Mt6899UfsDmeGet (PA_PWRMODE, &Pwr);
  Mt6899UfsDmeGet (PA_RXGEAR, &RxG);
  Mt6899UfsDmeGet (PA_TXGEAR, &TxG);
  Mt6899UfsDmeGet (PA_ACTIVETXDATALANES, &ActTxL);
  Mt6899UfsDmeGet (PA_ACTIVERXDATALANES, &ActRxL);
  Mt6899UfsDmeGet (PA_CONNECTEDTXDATALANES, &ConnTx);
  Mt6899UfsDmeGet (PA_CONNECTEDRXDATALANES, &ConnRx);
  Mt6899UfsDmeGet (PA_MAXRXHSGEAR, &HostMaxHs);
  if (!Mt6899UfsDmePeerGet (PA_MAXRXHSGEAR, &PeerMaxHs) || (PeerMaxHs == 0U)) {
    PeerMaxHs = HostMaxHs;
  }

  Lanes = ((ConnTx >= 2U) && (ConnRx >= 2U)) ? 2U : 1U;
  MaxG  = MIN (HostMaxHs, PeerMaxHs);
  if (MaxG > 3U) {
    MaxG = 3U;
  }
  if (MaxG < 1U) {
    MaxG = 1U;
  }

  if (((Pwr & 0x33U) == 0x11U) && (RxG >= MaxG) && (ActTxL >= Lanes) && (ActRxL >= Lanes)) {
    DEBUG ((
      EFI_D_ERROR,
      "[UFS] UFSHCI v%u.%u already HS-G%u x%u\n",
      (Ver >> 8) & 0xFFU,
      (Ver >> 4) & 0xFU,
      RxG,
      Lanes
      ));
    return;
  }

  for (Gear = MaxG; Gear >= 1U; Gear--) {
    Mt6899UfsDmeSet (PA_ACTIVETXDATALANES, Lanes);
    Mt6899UfsDmeSet (PA_ACTIVERXDATALANES, Lanes);
    Mt6899UfsDmeSet (PA_HSSERIES, 2U);
    Mt6899UfsDmeSet (PA_TXTERMINATION, 1U);
    Mt6899UfsDmeSet (PA_RXTERMINATION, 1U);
    Mt6899UfsDmeSet (PA_TXHSADAPTTYPE, 3U);
    Mt6899UfsDmeSet (PA_TXGEAR, Gear);
    Mt6899UfsDmeSet (PA_RXGEAR, Gear);

    Mt6899UfsDmeSet (PA_PWRMODEUSERDATA0, 0x1FFFU);
    Mt6899UfsDmeSet (PA_PWRMODEUSERDATA1, 0xFFFFU);
    Mt6899UfsDmeSet (PA_PWRMODEUSERDATA2, 0x7FFFU);
    Mt6899UfsDmeSet (PA_PWRMODEUSERDATA3, 0x1FFFU);
    Mt6899UfsDmeSet (PA_PWRMODEUSERDATA4, 0xFFFFU);
    Mt6899UfsDmeSet (PA_PWRMODEUSERDATA5, 0x7FFFU);
    Mt6899UfsDmeSet (DME_FC0_PROTECTION_TIMEOUT, 0x1FFFU);
    Mt6899UfsDmeSet (DME_TC0_REPLAY_TIMEOUT, 0xFFFFU);
    Mt6899UfsDmeSet (DME_AFC0_REQ_TIMEOUT, 0x7FFFU);

    MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_IS, MT6899_UFS_IS_UPMS);
    DmeOk = Mt6899UfsDmeSet (PA_PWRMODE, 0x11U);
    Upms  = Mt6899UfsWaitMask (MT6899_UFSHCI_IS, MT6899_UFS_IS_UPMS, MT6899_UFS_IS_UPMS, 100, 500000);
    MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_IS, MT6899_UFS_IS_UPMS);
    Upmcrs = (MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_HCS) >> 8) & 0x7U;

    if (DmeOk && Upms && (Upmcrs == 1U)) {
      Series     = 0;
      PeerActTxL = 0;
      Mt6899UfsDmeGet (PA_PWRMODE, &Pwr);
      Mt6899UfsDmeGet (PA_TXGEAR, &TxG);
      Mt6899UfsDmeGet (PA_RXGEAR, &RxG);
      Mt6899UfsDmeGet (PA_ACTIVETXDATALANES, &ActTxL);
      Mt6899UfsDmeGet (PA_ACTIVERXDATALANES, &ActRxL);
      Mt6899UfsDmeGet (PA_HSSERIES, &Series);
      Mt6899UfsDmePeerGet (PA_ACTIVETXDATALANES, &PeerActTxL);

      DEBUG ((
        EFI_D_ERROR,
        "[UFS] UFSHCI v%u.%u -> HS-G%u/%u x%u/%u Rate-%a active (pwr=0x%02X, maxHS=%u, peerL=%u)\n",
        (Ver >> 8) & 0xFFU,
        (Ver >> 4) & 0xFU,
        TxG,
        RxG,
        ActTxL,
        ActRxL,
        (Series == 2U) ? "B" : "A",
        Pwr,
        HostMaxHs,
        PeerActTxL
        ));
      break;
    }

    DEBUG ((
      DEBUG_ERROR,
      "[UFS] HS-G%u attempt failed (DmeOk=%d Upms=%d UPMCRS=%u UECPA=0x%X UECDL=0x%X UECDME=0x%X)\n",
      Gear,
      DmeOk,
      Upms,
      Upmcrs,
      MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UECPA),
      MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UECDL),
      MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UECDME)
      ));
  }
}

STATIC
EFI_STATUS
EFIAPI
Mt6899UfsCallback (
  IN     EFI_HANDLE                            ControllerHandle,
  IN     EDKII_UFS_HC_PLATFORM_CALLBACK_PHASE  CallbackPhase,
  IN OUT VOID                                  *CallbackData
  )
{
  DEBUG ((EFI_D_ERROR, "[UFS] Mt6899UfsCallback: Phase %d\n", CallbackPhase));

  if (CallbackPhase == EdkiiUfsHcPreHce) {
    Mt6899UfsQuiesceController ();
  } else if (CallbackPhase == EdkiiUfsHcPreLinkStartup) {
    Mt6899UfsDeviceReset ();
  } else if (CallbackPhase == EdkiiUfsHcPostLinkStartup) {
    Mt6899UfsSwitchHighSpeed ();
  }

  return EFI_SUCCESS;
}

STATIC EDKII_UFS_HC_PLATFORM_PROTOCOL mUfsHcPlatform = {
  EDKII_UFS_HC_PLATFORM_PROTOCOL_VERSION, // Version 3
  NULL,                                   // OverrideHcInfo
  Mt6899UfsCallback,                      // Callback
  EdkiiUfsCardRefClkFreqObsolete,         // RefClkFreq
  TRUE,                                   // SkipHceReenable: Preserve active HCE
  FALSE                                   // SkipLinkStartup: FALSE -> Issue DME LinkStartup after device reset
};

#pragma pack(1)
typedef struct {
  VENDOR_DEVICE_PATH       Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} UFS_HC_DEVICE_PATH;
#pragma pack()

STATIC UFS_HC_DEVICE_PATH mUfsHcDevicePath = {
  {
    {
      HARDWARE_DEVICE_PATH,
      HW_VENDOR_DP,
      { (UINT8)(sizeof (VENDOR_DEVICE_PATH)), (UINT8)((sizeof (VENDOR_DEVICE_PATH)) >> 8) }
    },
    { 0x112B0000, 0x6899, 0x4D54, { 0x81, 0x83, 0x55, 0x46, 0x53, 0x48, 0x43, 0x49 } }
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    { (UINT8)(sizeof (EFI_DEVICE_PATH_PROTOCOL)), (UINT8)((sizeof (EFI_DEVICE_PATH_PROTOCOL)) >> 8) }
  }
};

STATIC
EFI_STATUS
EFIAPI
Mt6899UfsGetMmioBar (
  IN     EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  OUT    UINTN                              *MmioBar
  )
{
  if (MmioBar == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  *MmioBar = MT6899_UFSHCI_BASE;
  return EFI_SUCCESS;
}

#define MAX_UFS_BUFFERS     64
#define MAX_WC_POOL         8
#define MT6899_BOUNCE_SIZE  SIZE_4MB
#define MAX_UFS_MAP_SLOTS   8

STATIC EFI_CPU_ARCH_PROTOCOL  *mCpu = NULL;

STATIC struct {
  VOID     *HostAddress;
  UINTN    Length;
  BOOLEAN  IsWc;
} mAllocatedBuffers[MAX_UFS_BUFFERS];
STATIC UINTN mAllocatedBufferCount = 0;

STATIC struct {
  VOID   *HostAddress;
  UINTN  Pages;
} mWcPool[MAX_WC_POOL];
STATIC UINTN mWcPoolCount = 0;

STATIC EFI_PHYSICAL_ADDRESS  mStaticBounceAddr  = 0;
STATIC BOOLEAN               mStaticBounceInUse = FALSE;

STATIC
EFI_CPU_ARCH_PROTOCOL *
Mt6899GetCpuProtocol (
  VOID
  )
{
  if (mCpu == NULL) {
    gBS->LocateProtocol (&gEfiCpuArchProtocolGuid, NULL, (VOID **)&mCpu);
  }

  return mCpu;
}

STATIC
EFI_STATUS
EFIAPI
Mt6899UfsAllocateBuffer (
  IN     EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  IN     EFI_ALLOCATE_TYPE                  Type,
  IN     EFI_MEMORY_TYPE                    MemoryType,
  IN     UINTN                              Pages,
  OUT    VOID                             **HostAddress,
  IN     UINT64                             Attributes
  )
{
  EFI_STATUS             Status;
  EFI_PHYSICAL_ADDRESS   PhysicalAddress;
  EFI_CPU_ARCH_PROTOCOL  *Cpu;
  UINTN                  Index;
  BOOLEAN                IsWc;

  if (HostAddress == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if ((MemoryType == EfiBootServicesData) && (Pages > 0) && (Pages <= 4)) {
    for (Index = 0; Index < mWcPoolCount; Index++) {
      if (mWcPool[Index].Pages == Pages) {
        *HostAddress = mWcPool[Index].HostAddress;
        mWcPool[Index] = mWcPool[mWcPoolCount - 1];
        mWcPoolCount--;

        ZeroMem (*HostAddress, EFI_PAGES_TO_SIZE (Pages));
        ArmDataSynchronizationBarrier ();

        if (mAllocatedBufferCount < MAX_UFS_BUFFERS) {
          mAllocatedBuffers[mAllocatedBufferCount].HostAddress = *HostAddress;
          mAllocatedBuffers[mAllocatedBufferCount].Length      = EFI_PAGES_TO_SIZE (Pages);
          mAllocatedBuffers[mAllocatedBufferCount].IsWc        = TRUE;
          mAllocatedBufferCount++;
        }

        return EFI_SUCCESS;
      }
    }
  }

  PhysicalAddress = 0xFFFFFFFF;
  Status = gBS->AllocatePages (AllocateMaxAddress, MemoryType, Pages, &PhysicalAddress);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  *HostAddress = (VOID *)(UINTN)PhysicalAddress;
  ZeroMem (*HostAddress, EFI_PAGES_TO_SIZE (Pages));

  //
  // For ARM64: Set the allocated DMA descriptor memory pages to Normal Non-Cacheable (WC)
  //
  IsWc = FALSE;
  Cpu  = Mt6899GetCpuProtocol ();
  if (Cpu != NULL) {
    Status = Cpu->SetMemoryAttributes (Cpu, PhysicalAddress, EFI_PAGES_TO_SIZE (Pages), EFI_MEMORY_WC);
    if (!EFI_ERROR (Status)) {
      IsWc = TRUE;
    }
  }

  // Also clean & invalidate data cache on this buffer
  WriteBackInvalidateDataCacheRange (*HostAddress, EFI_PAGES_TO_SIZE (Pages));
  ArmDataSynchronizationBarrier ();

  // Track allocated buffer for Mt6899UfsFlush
  if (mAllocatedBufferCount < MAX_UFS_BUFFERS) {
    mAllocatedBuffers[mAllocatedBufferCount].HostAddress = *HostAddress;
    mAllocatedBuffers[mAllocatedBufferCount].Length      = EFI_PAGES_TO_SIZE (Pages);
    mAllocatedBuffers[mAllocatedBufferCount].IsWc        = IsWc;
    mAllocatedBufferCount++;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Mt6899UfsFreeBuffer (
  IN  EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  IN  UINTN                              Pages,
  IN  VOID                              *HostAddress
  )
{
  EFI_CPU_ARCH_PROTOCOL *Cpu;
  UINTN                 Index;
  BOOLEAN               IsWc;

  if (HostAddress == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  IsWc = FALSE;
  for (Index = 0; Index < mAllocatedBufferCount; Index++) {
    if (mAllocatedBuffers[Index].HostAddress == HostAddress) {
      IsWc = mAllocatedBuffers[Index].IsWc;
      mAllocatedBuffers[Index] = mAllocatedBuffers[mAllocatedBufferCount - 1];
      mAllocatedBufferCount--;
      break;
    }
  }

  if (IsWc && (Pages > 0) && (Pages <= 4) && (mWcPoolCount < MAX_WC_POOL)) {
    mWcPool[mWcPoolCount].HostAddress = HostAddress;
    mWcPool[mWcPoolCount].Pages       = Pages;
    mWcPoolCount++;
    return EFI_SUCCESS;
  }

  // Restore WB attribute before freeing
  if (IsWc) {
    Cpu = Mt6899GetCpuProtocol ();
    if (Cpu != NULL) {
      Cpu->SetMemoryAttributes (Cpu, (EFI_PHYSICAL_ADDRESS)(UINTN)HostAddress, EFI_PAGES_TO_SIZE (Pages), EFI_MEMORY_WB);
    }
  }

  return gBS->FreePages ((EFI_PHYSICAL_ADDRESS)(UINTN)HostAddress, Pages);
}

#pragma pack(1)
typedef struct {
  EDKII_UFS_HOST_CONTROLLER_OPERATION Operation;
  VOID                                *HostAddress;
  UINTN                               NumberOfBytes;
  EFI_PHYSICAL_ADDRESS                BounceAddress;
  UINTN                               BouncePages;
  BOOLEAN                             InUse;
  BOOLEAN                             IsPoolAlloc;
  BOOLEAN                             UsesStaticBounce;
} MT6899_UFS_MAP_INFO;
#pragma pack()

STATIC MT6899_UFS_MAP_INFO mMapSlots[MAX_UFS_MAP_SLOTS];

STATIC
EFI_STATUS
EFIAPI
Mt6899UfsMap (
  IN     EDKII_UFS_HOST_CONTROLLER_PROTOCOL   *This,
  IN     EDKII_UFS_HOST_CONTROLLER_OPERATION  Operation,
  IN     VOID                                 *HostAddress,
  IN OUT UINTN                                *NumberOfBytes,
  OUT    EFI_PHYSICAL_ADDRESS                 *DeviceAddress,
  OUT    VOID                                 **Mapping
  )
{
  MT6899_UFS_MAP_INFO   *MapInfo;
  EFI_PHYSICAL_ADDRESS  BounceAddress;
  UINTN                 BouncePages;
  VOID                  *DmaAddress;
  EFI_STATUS            Status;
  UINTN                 SlotIndex;
  BOOLEAN               IsPoolAlloc;
  BOOLEAN               UsesStaticBounce;
  UINTN                 AlignedLen;

  if (HostAddress == NULL || NumberOfBytes == NULL || DeviceAddress == NULL || Mapping == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  MapInfo     = NULL;
  IsPoolAlloc = FALSE;
  for (SlotIndex = 0; SlotIndex < MAX_UFS_MAP_SLOTS; SlotIndex++) {
    if (!mMapSlots[SlotIndex].InUse) {
      MapInfo = &mMapSlots[SlotIndex];
      break;
    }
  }

  if (MapInfo == NULL) {
    MapInfo = AllocatePool (sizeof (MT6899_UFS_MAP_INFO));
    if (MapInfo == NULL) {
      return EFI_OUT_OF_RESOURCES;
    }
    IsPoolAlloc = TRUE;
  }

  BounceAddress    = 0;
  BouncePages      = 0;
  DmaAddress       = HostAddress;
  UsesStaticBounce = FALSE;

  // Ensure UFS DMA uses < 4 GB physical memory in case caller buffer lies above 4 GB
  if (*NumberOfBytes > 0 &&
      ((EFI_PHYSICAL_ADDRESS)(UINTN)HostAddress + *NumberOfBytes) > BASE_4GB) {
    if (!mStaticBounceInUse && (*NumberOfBytes <= MT6899_BOUNCE_SIZE)) {
      if (mStaticBounceAddr == 0) {
        EFI_PHYSICAL_ADDRESS  Addr = BASE_4GB - 1;
        Status = gBS->AllocatePages (
                        AllocateMaxAddress,
                        EfiBootServicesData,
                        EFI_SIZE_TO_PAGES (MT6899_BOUNCE_SIZE),
                        &Addr
                        );
        if (!EFI_ERROR (Status)) {
          mStaticBounceAddr = Addr;
          WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)mStaticBounceAddr, MT6899_BOUNCE_SIZE);
          ArmDataSynchronizationBarrier ();
        }
      }

      if (mStaticBounceAddr != 0) {
        mStaticBounceInUse = TRUE;
        UsesStaticBounce   = TRUE;
        BounceAddress      = mStaticBounceAddr;
        BouncePages        = EFI_SIZE_TO_PAGES (*NumberOfBytes);
        DmaAddress         = (VOID *)(UINTN)BounceAddress;
      }
    }

    if (!UsesStaticBounce) {
      BouncePages   = EFI_SIZE_TO_PAGES (*NumberOfBytes);
      BounceAddress = BASE_4GB - 1;
      Status = gBS->AllocatePages (
                      AllocateMaxAddress,
                      EfiBootServicesData,
                      BouncePages,
                      &BounceAddress
                      );
      if (EFI_ERROR (Status)) {
        if (IsPoolAlloc) {
          FreePool (MapInfo);
        }
        return Status;
      }

      DmaAddress = (VOID *)(UINTN)BounceAddress;
    }

    if (Operation == EdkiiUfsHcOperationBusMasterRead ||
        Operation == EdkiiUfsHcOperationBusMasterCommonBuffer) {
      CopyMem (DmaAddress, HostAddress, *NumberOfBytes);
    }
  }

  *DeviceAddress = (EFI_PHYSICAL_ADDRESS)(UINTN)DmaAddress;

  MapInfo->Operation        = Operation;
  MapInfo->HostAddress      = HostAddress;
  MapInfo->NumberOfBytes    = *NumberOfBytes;
  MapInfo->BounceAddress    = BounceAddress;
  MapInfo->BouncePages      = BouncePages;
  MapInfo->InUse            = TRUE;
  MapInfo->IsPoolAlloc      = IsPoolAlloc;
  MapInfo->UsesStaticBounce = UsesStaticBounce;

  if (Operation == EdkiiUfsHcOperationBusMasterRead ||
      Operation == EdkiiUfsHcOperationBusMasterCommonBuffer) {
    // Flush dirty CPU cache lines to physical memory so device DMA reads correct data
    WriteBackDataCacheRange (DmaAddress, *NumberOfBytes);
    ArmDataSynchronizationBarrier ();
  } else if (Operation == EdkiiUfsHcOperationBusMasterWrite) {
    if (UsesStaticBounce) {
      AlignedLen = ALIGN_VALUE (*NumberOfBytes, 64);
      if (AlignedLen > MT6899_BOUNCE_SIZE) {
        AlignedLen = MT6899_BOUNCE_SIZE;
      }
      InvalidateDataCacheRange (DmaAddress, AlignedLen);
    } else {
      // Clean & Invalidate CPU cache lines so CPU doesn't retain old data when device writes
      WriteBackInvalidateDataCacheRange (DmaAddress, *NumberOfBytes);
    }
    ArmDataSynchronizationBarrier ();
  }

  *Mapping = (VOID *)MapInfo;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Mt6899UfsUnmap (
  IN  EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  IN  VOID                               *Mapping
  )
{
  MT6899_UFS_MAP_INFO *MapInfo;
  VOID                *DmaAddress;
  UINTN               AlignedLen;

  if (Mapping == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  MapInfo    = (MT6899_UFS_MAP_INFO *)Mapping;
  DmaAddress = (MapInfo->BouncePages > 0) ? (VOID *)(UINTN)MapInfo->BounceAddress : MapInfo->HostAddress;

  if (MapInfo->Operation == EdkiiUfsHcOperationBusMasterWrite ||
      MapInfo->Operation == EdkiiUfsHcOperationBusMasterCommonBuffer) {
    if (MapInfo->UsesStaticBounce && (MapInfo->Operation == EdkiiUfsHcOperationBusMasterWrite)) {
      AlignedLen = ALIGN_VALUE (MapInfo->NumberOfBytes, 64);
      if (AlignedLen > MT6899_BOUNCE_SIZE) {
        AlignedLen = MT6899_BOUNCE_SIZE;
      }
      InvalidateDataCacheRange (DmaAddress, AlignedLen);
    } else {
      // Clean & Invalidate CPU cache so CPU reads new data written by UFS DMA controller without losing adjacent cache line data
      WriteBackInvalidateDataCacheRange (DmaAddress, MapInfo->NumberOfBytes);
    }
    ArmDataSynchronizationBarrier ();
    if (MapInfo->BouncePages > 0 && MapInfo->NumberOfBytes > 0) {
      CopyMem (MapInfo->HostAddress, DmaAddress, MapInfo->NumberOfBytes);
    }
  }

  if (MapInfo->UsesStaticBounce) {
    mStaticBounceInUse = FALSE;
  } else if (MapInfo->BouncePages > 0) {
    gBS->FreePages (MapInfo->BounceAddress, MapInfo->BouncePages);
  }

  if (MapInfo->IsPoolAlloc) {
    FreePool (MapInfo);
  } else {
    MapInfo->InUse = FALSE;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Mt6899UfsFlush (
  IN  EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This
  )
{
  UINTN Index;

  // Flush every allocated DMA buffer (TRL, TMRL, Descriptors, UPIUs) to physical DRAM
  for (Index = 0; Index < mAllocatedBufferCount; Index++) {
    if ((mAllocatedBuffers[Index].HostAddress != NULL) && (mAllocatedBuffers[Index].Length > 0)) {
      WriteBackInvalidateDataCacheRange (mAllocatedBuffers[Index].HostAddress, mAllocatedBuffers[Index].Length);
    }
  }

  ArmDataSynchronizationBarrier ();
  ArmDataMemoryBarrier ();
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Mt6899UfsMmioRead (
  IN     EDKII_UFS_HOST_CONTROLLER_PROTOCOL        *This,
  IN     EDKII_UFS_HOST_CONTROLLER_PROTOCOL_WIDTH  Width,
  IN     UINT64                                    Offset,
  IN     UINTN                                     Count,
  IN OUT VOID                                      *Buffer
  )
{
  UINTN   Address;
  UINTN   Index;
  UINT8   *Buf8;
  UINT16  *Buf16;
  UINT32  *Buf32;
  UINT64  *Buf64;

  if (Buffer == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Address = MT6899_UFSHCI_BASE + (UINTN)Offset;
  Buf8    = (UINT8 *)Buffer;
  Buf16   = (UINT16 *)Buffer;
  Buf32   = (UINT32 *)Buffer;
  Buf64   = (UINT64 *)Buffer;

  for (Index = 0; Index < Count; Index++) {
    switch (Width) {
    case EfiUfsHcWidthUint8:
      Buf8[Index] = MmioRead8 (Address + Index * sizeof (UINT8));
      break;
    case EfiUfsHcWidthUint16:
      Buf16[Index] = MmioRead16 (Address + Index * sizeof (UINT16));
      break;
    case EfiUfsHcWidthUint32:
      Buf32[Index] = MmioRead32 (Address + Index * sizeof (UINT32));
      break;
    case EfiUfsHcWidthUint64:
      Buf64[Index] = MmioRead64 (Address + Index * sizeof (UINT64));
      break;
    default:
      return EFI_INVALID_PARAMETER;
    }
  }

  ArmDataMemoryBarrier ();
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Mt6899UfsMmioWrite (
  IN     EDKII_UFS_HOST_CONTROLLER_PROTOCOL        *This,
  IN     EDKII_UFS_HOST_CONTROLLER_PROTOCOL_WIDTH  Width,
  IN     UINT64                                    Offset,
  IN     UINTN                                     Count,
  IN OUT VOID                                      *Buffer
  )
{
  UINTN   Address;
  UINTN   Index;
  UINT8   *Buf8;
  UINT16  *Buf16;
  UINT32  *Buf32;
  UINT64  *Buf64;

  if (Buffer == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Address = MT6899_UFSHCI_BASE + (UINTN)Offset;
  Buf8    = (UINT8 *)Buffer;
  Buf16   = (UINT16 *)Buffer;
  Buf32   = (UINT32 *)Buffer;
  Buf64   = (UINT64 *)Buffer;

  //
  // Memory barriers to ensure all data and descriptors are flushed to physical RAM
  // before the register write reaches the controller (e.g. Doorbell registers)
  //
  ArmDataSynchronizationBarrier ();
  ArmDataMemoryBarrier ();

  for (Index = 0; Index < Count; Index++) {
    switch (Width) {
    case EfiUfsHcWidthUint8:
      MmioWrite8 (Address + Index * sizeof (UINT8), Buf8[Index]);
      break;
    case EfiUfsHcWidthUint16:
      MmioWrite16 (Address + Index * sizeof (UINT16), Buf16[Index]);
      break;
    case EfiUfsHcWidthUint32:
      MmioWrite32 (Address + Index * sizeof (UINT32), Buf32[Index]);
      break;
    case EfiUfsHcWidthUint64:
      MmioWrite64 (Address + Index * sizeof (UINT64), Buf64[Index]);
      break;
    default:
      return EFI_INVALID_PARAMETER;
    }
  }

  ArmDataSynchronizationBarrier ();
  return EFI_SUCCESS;
}

STATIC EDKII_UFS_HOST_CONTROLLER_PROTOCOL mUfsHostController = {
  Mt6899UfsGetMmioBar,
  Mt6899UfsAllocateBuffer,
  Mt6899UfsFreeBuffer,
  Mt6899UfsMap,
  Mt6899UfsUnmap,
  Mt6899UfsFlush,
  Mt6899UfsMmioRead,
  Mt6899UfsMmioWrite
};

STATIC EFI_EVENT mUfsExitBootServicesEvent = NULL;

/**
  Quiesce UFSHCI interrupt enable, run-stop bits, and pending status before OS handoff.
**/
STATIC
VOID
EFIAPI
Mt6899UfsExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if ((MmioRead32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_HCE) & 1) != 0) {
    MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_IE, 0);
    MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTRLRSR, 0);
    MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_UTMRLRSR, 0);
    MmioWrite32 (MT6899_UFSHCI_BASE + MT6899_UFSHCI_IS, 0xFFFFFFFF);
    ArmDataSynchronizationBarrier ();
  }
}

EFI_STATUS
EFIAPI
UfsPlatformDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  EFI_STATUS Status;
  EFI_HANDLE Handle;

  DEBUG ((EFI_D_ERROR, "\n[UFS] UfsPlatformDxeInitialize START\n"));

  // Quiesce LK DMA and clear pending doorbells before installing protocols
  Mt6899UfsQuiesceController ();

  // Reset UFS storage device and re-establish UniPro data link
  mUfsHcPlatform.SkipLinkStartup = FALSE;
  mUfsHcPlatform.SkipHceReenable = TRUE;
  DEBUG ((EFI_D_ERROR, "[UFS] MediaTek UFS: Device Reset & UniPro LinkStartup enabled (SkipLinkStartup=FALSE)\n"));

  Handle = NULL;
  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Handle,
                  &gEdkiiUfsHostControllerProtocolGuid,
                  &mUfsHostController,
                  &gEdkiiUfsHcPlatformProtocolGuid,
                  &mUfsHcPlatform,
                  &gEfiDevicePathProtocolGuid,
                  &mUfsHcDevicePath,
                  NULL
                  );

  if (!EFI_ERROR (Status)) {
    gBS->CreateEventEx (
           EVT_NOTIFY_SIGNAL,
           TPL_NOTIFY,
           Mt6899UfsExitBootServices,
           NULL,
           &gEfiEventExitBootServicesGuid,
           &mUfsExitBootServicesEvent
           );
  }

  DEBUG ((EFI_D_ERROR, "[UFS] MT6899 UfsPlatformDxe: installed UFS HC: %r, Handle=%p\n", Status, Handle));
  return Status;
}
