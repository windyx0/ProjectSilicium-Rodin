#include <Uefi.h>
#include <Guid/Acpi.h>
#include <Library/ArmLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>

STATIC EFI_PHYSICAL_ADDRESS    mParkBase             = 0;
STATIC UINT8                   *mMemMapBuf           = NULL;
STATIC EFI_EXIT_BOOT_SERVICES  mOrigExitBootServices = NULL;
STATIC BOOLEAN                 mSmpFixDone           = FALSE;

STATIC
VOID
SmpPatchApicTable (
  VOID
  )
{
  UINT8   *Rsdp = NULL;
  UINT64  XsdtPa;
  UINT8   *Xsdt;
  UINT32  XsdtLen;
  UINTN   EntryCnt;

  for (UINTN i = 0; i < gST->NumberOfTableEntries; i++) {
    if (CompareGuid (&gST->ConfigurationTable[i].VendorGuid, &gEfiAcpi20TableGuid)) {
      Rsdp = (UINT8 *)gST->ConfigurationTable[i].VendorTable;
      break;
    }
  }

  if (Rsdp == NULL) {
    return;
  }

  XsdtPa = *(UINT64 *)(Rsdp + 24);
  if (XsdtPa == 0) {
    return;
  }

  Xsdt    = (UINT8 *)(UINTN)XsdtPa;
  XsdtLen = *(UINT32 *)(Xsdt + 4);
  if (XsdtLen < 36) {
    return;
  }

  EntryCnt = (XsdtLen - 36) / sizeof (UINT64);
  for (UINTN i = 0; i < EntryCnt; i++) {
    UINT64  TblPa = *(UINT64 *)(Xsdt + 36 + i * sizeof (UINT64));
    UINT8   *Tbl  = (UINT8 *)(UINTN)TblPa;
    UINT32  TblLen;
    UINTN   Off;
    UINT8   Sum;

    if ((TblPa == 0) || (*(UINT32 *)Tbl != 0x43495041U)) {
      continue;
    }

    TblLen = *(UINT32 *)(Tbl + 4);
    Off    = 44;
    while (Off + 2 <= TblLen) {
      UINT8  Type = Tbl[Off];
      UINT8  Len  = Tbl[Off + 1];

      if ((Len < 2) || (Off + Len > TblLen)) {
        break;
      }

      if ((Type == 0x0B) && (Len >= 80)) {
        UINT32  Uid = *(UINT32 *)(Tbl + Off + 8);
        if (Uid <= 7) {
          *(UINT64 *)(Tbl + Off + 24) = mParkBase + (UINT64)Uid * 0x1000ULL;
        }
      }

      Off += Len;
    }

    Tbl[9] = 0;
    Sum    = 0;
    for (UINTN k = 0; k < TblLen; k++) {
      Sum += Tbl[k];
    }

    Tbl[9] = (UINT8)(256U - Sum);
    break;
  }
}

STATIC
UINT32 *
SmpFindHalCpuStart (
  IN UINTN  MapSize,
  IN UINTN  DescSize
  )
{
  // Pass 1: fast check at page offset +0x0C0 across EfiLoaderCode & EfiLoaderData
  for (UINTN Off = 0; Off + DescSize <= MapSize; Off += DescSize) {
    EFI_MEMORY_DESCRIPTOR  *Desc = (EFI_MEMORY_DESCRIPTOR *)(mMemMapBuf + Off);
    UINTN                  Base;

    if ((Desc->Type != EfiLoaderCode) && (Desc->Type != EfiLoaderData)) {
      continue;
    }

    if ((Desc->PhysicalStart < 0x40000000ULL) || (Desc->PhysicalStart >= 0x400000000ULL)) {
      continue;
    }

    Base = (UINTN)Desc->PhysicalStart;
    for (UINT64 p = 0; p < Desc->NumberOfPages; p++) {
      UINT32  *W = (UINT32 *)(Base + (UINTN)(p << 12) + 0x0C0U);
      if ((W[0] == 0xD53B4221U) &&
          (W[1] == 0x37380041U) &&
          (W[2] == 0x14000000U) &&
          (W[3] == 0xD50341DFU))
      {
        return W;
      }
    }
  }

  // Pass 2: fallback 4-byte scan across EfiLoaderCode
  for (UINTN Off = 0; Off + DescSize <= MapSize; Off += DescSize) {
    EFI_MEMORY_DESCRIPTOR  *Desc = (EFI_MEMORY_DESCRIPTOR *)(mMemMapBuf + Off);
    UINT32                 *Start;
    UINTN                  WordCount;

    if ((Desc->Type != EfiLoaderCode) ||
        (Desc->PhysicalStart < 0x40000000ULL) ||
        (Desc->PhysicalStart >= 0x400000000ULL) ||
        (Desc->NumberOfPages == 0))
    {
      continue;
    }

    Start     = (UINT32 *)(UINTN)Desc->PhysicalStart;
    WordCount = (UINTN)(Desc->NumberOfPages << 10);
    if (WordCount < 4) {
      continue;
    }

    for (UINTN k = 0; k <= WordCount - 4; k++) {
      UINT32  *W = &Start[k];
      if ((W[0] == 0xD53B4221U) &&
          (W[1] == 0x37380041U) &&
          (W[2] == 0x14000000U) &&
          (W[3] == 0xD50341DFU))
      {
        return W;
      }
    }
  }

  return NULL;
}

STATIC
EFI_STATUS
EFIAPI
SmpFixExitBootServices (
  IN EFI_HANDLE  ImageHandle,
  IN UINTN       MapKey
  )
{
  if (!mSmpFixDone && (mParkBase != 0) && (mMemMapBuf != NULL)) {
    UINTN       MapSize  = 65536;
    UINTN       CurKey   = 0;
    UINTN       DescSize = 0;
    UINT32      DescVer  = 0;
    EFI_STATUS  Status;
    UINT32      *Target  = NULL;

    mSmpFixDone = TRUE;
    SmpPatchApicTable ();

    Status = gBS->GetMemoryMap (
                    &MapSize,
                    (EFI_MEMORY_DESCRIPTOR *)mMemMapBuf,
                    &CurKey,
                    &DescSize,
                    &DescVer
                    );
    if (!EFI_ERROR (Status) && (DescSize >= sizeof (EFI_MEMORY_DESCRIPTOR))) {
      Target = SmpFindHalCpuStart (MapSize, DescSize);
      if (Target != NULL) {
        Target[0] = 0xD53800A0U;                                                 // mrs  x0, MPIDR_EL1
        Target[1] = 0xD3483C00U;                                                 // ubfx x0, x0, #8, #8
        Target[2] = 0xD2A00002U | (((UINT32)(mParkBase >> 16) & 0xFFFFU) << 5);  // movz x2, #imm16, lsl #16
        Target[3] = 0x8B003040U;                                                 // add  x0, x2, x0, lsl #12
        WriteBackInvalidateDataCacheRange (Target, 16);
        InvalidateInstructionCacheRange (Target, 16);
      }
    }

    DEBUG ((EFI_D_ERROR, "[SMP_FIX] Base=0x%lX KernelPatch=0x%p\n", (UINT64)mParkBase, Target));
  }

  return mOrigExitBootServices (ImageHandle, MapKey);
}

#define MT6899_CSRAM_SYS_MAGIC  0x0011BC00
#define MT6899_CSRAM_SYS_EN     0x0011BC9C
#define MT6899_CSRAM_FREQ_MODE  0x0C0DD81C
#define MT6899_FDVFS_BASE       0x0C068200
#define MT6899_FDVFS_SIG        0x0C0DE474

#define REG_FREQ_LUT_TABLE      0x000
#define REG_FREQ_ENABLE         0x084
#define REG_FREQ_PERF_STATE     0x088
#define REG_FREQ_HW_STATE       0x08C

#define MAX_LUT_ENTRIES         32
#define DOMAIN_COUNT            3

STATIC CONST UINTN mDomainBase[DOMAIN_COUNT] = {
  0x0C0DD360,
  0x0C0DD480,
  0x0C0DD5A0
};

STATIC CONST UINT32 mStartCpu[DOMAIN_COUNT] = { 0, 4, 7 };
STATIC CONST UINT32 mEndCpu[DOMAIN_COUNT]   = { 3, 6, 7 };
STATIC CONST UINT32 mTargetKhz[DOMAIN_COUNT] = {
  2100000,
  3000000,
  3250000
}; // max OPP per domain (D0 2.1 GHz, D1 3.0 GHz, D2 3.25 GHz)

/**
  Initialize MT6899 CPUFreq HW domains and apply maximum target frequencies.

  @param[in] ImageHandle  The firmware allocated handle for the EFI image.
  @param[in] SystemTable  A pointer to the EFI System Table.

  @retval EFI_SUCCESS     Initialization completed.
**/
EFI_STATUS
EFIAPI
CpuFreqDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  UINT32  SysMagic;
  UINT32  SysEn;
  UINT32  FreqMode;
  UINT32  FdvfsSig;
  UINT32  DomainIdx;

  SysMagic = MmioRead32 (MT6899_CSRAM_SYS_MAGIC);
  SysEn    = MmioRead32 (MT6899_CSRAM_SYS_EN);
  FreqMode = MmioRead32 (MT6899_CSRAM_FREQ_MODE);
  FdvfsSig = MmioRead32 (MT6899_FDVFS_SIG);

  DEBUG ((
    EFI_D_ERROR,
    "[CPUFREQ] SysMagic=0x%08X SysEn=%u FreqMode=%u FdvfsSig=0x%08X\n",
    SysMagic,
    SysEn,
    FreqMode,
    FdvfsSig
    ));

  if ((SysMagic != 0x55AA55AA) || (SysEn == 0)) {
    DEBUG ((EFI_D_ERROR, "[CPUFREQ] CPUDVFS HW not ready, skipping\n"));
    return EFI_SUCCESS;
  }

  for (DomainIdx = 0; DomainIdx < DOMAIN_COUNT; DomainIdx++) {
    UINTN   Base;
    UINT32  Lut[MAX_LUT_ENTRIES];
    UINT32  LutCount;
    UINT32  PrevKhz;
    UINT32  Idx;
    UINT32  BestIdx;
    UINT32  BestKhz;
    UINT32  OldEn;
    UINT32  OldPerf;
    UINT32  OldHw;
    UINT32  Hw;
    UINT32  Timeout;
    UINT32  NewHw;
    UINT32  NewPerf;
    UINT32  FdvfsRb;

    Base     = mDomainBase[DomainIdx];
    LutCount = 0;
    PrevKhz  = 0;

    for (Idx = 0; Idx < MAX_LUT_ENTRIES; Idx++) {
      UINT32  Khz;

      Khz = (MmioRead32 (Base + REG_FREQ_LUT_TABLE + Idx * sizeof (UINT32)) & 0xFFF) * 1000;
      if ((Khz == 0) || ((Idx > 0) && (Khz == PrevKhz))) {
        break;
      }

      Lut[LutCount++] = Khz;
      PrevKhz         = Khz;
    }

    if (LutCount == 0) {
      DEBUG ((EFI_D_ERROR, "[CPUFREQ] D%u: empty LUT, skipping\n", DomainIdx));
      continue;
    }

    BestIdx = LutCount - 1;
    for (Idx = 0; Idx < LutCount; Idx++) {
      if (Lut[Idx] <= mTargetKhz[DomainIdx]) {
        BestIdx = Idx;
        break;
      }
    }
    BestKhz = Lut[BestIdx];

    OldEn   = MmioRead32 (Base + REG_FREQ_ENABLE);
    OldPerf = MmioRead32 (Base + REG_FREQ_PERF_STATE);
    OldHw   = MmioRead32 (Base + REG_FREQ_HW_STATE);

    DEBUG ((
      EFI_D_ERROR,
      "[CPUFREQ] D%u: LUT=%u (%u..%u MHz) En=%u Perf=%u Hw=0x%X -> [%u]=%u MHz\n",
      DomainIdx,
      LutCount,
      Lut[LutCount - 1] / 1000,
      Lut[0] / 1000,
      OldEn,
      OldPerf,
      OldHw,
      BestIdx,
      BestKhz / 1000
      ));

    if ((OldHw & 0x3) != 0x3) {
      MmioWrite32 (Base + REG_FREQ_ENABLE, 1);
      ArmDataSynchronizationBarrier ();

      Timeout = 50;
      while (Timeout > 0) {
        Hw = MmioRead32 (Base + REG_FREQ_HW_STATE);
        if ((Hw & 0x3) == 0x3) {
          break;
        }
        gBS->Stall (1000);
        Timeout--;
      }
    }

    Hw = MmioRead32 (Base + REG_FREQ_HW_STATE);
    if ((Hw & 0x1) == 0) {
      DEBUG ((EFI_D_ERROR, "[CPUFREQ] D%u: Hw=0x%X not enabled, skipping\n", DomainIdx, Hw));
      continue;
    }

    if ((FreqMode != 0) && (FdvfsSig == 0xABCD0001)) {
      UINT32  Steps;
      UINT32  Cpu;

      Steps = (BestKhz + 25999) / 26000;
      for (Cpu = mStartCpu[DomainIdx]; Cpu <= mEndCpu[DomainIdx]; Cpu++) {
        MmioWrite32 (MT6899_FDVFS_BASE + Cpu * sizeof (UINT32), Steps);
      }
    } else if (FreqMode != 0) {
      MmioWrite32 (Base + REG_FREQ_PERF_STATE, BestKhz);
    } else {
      MmioWrite32 (Base + REG_FREQ_PERF_STATE, BestIdx);
    }
    ArmDataSynchronizationBarrier ();

    gBS->Stall (5000);
    NewHw   = MmioRead32 (Base + REG_FREQ_HW_STATE);
    NewPerf = MmioRead32 (Base + REG_FREQ_PERF_STATE);
    FdvfsRb = (FdvfsSig == 0xABCD0001) ? MmioRead32 (MT6899_FDVFS_BASE + mStartCpu[DomainIdx] * sizeof (UINT32)) : 0;

    DEBUG ((
      EFI_D_ERROR,
      "[CPUFREQ] D%u after: Hw=0x%X Perf=%u Fdvfs=%u\n",
      DomainIdx,
      NewHw,
      NewPerf,
      FdvfsRb
      ));
  }

  {
    EFI_PHYSICAL_ADDRESS  RawBase = 0x7FFFFFFFULL;
    EFI_STATUS            AllocStatus;
    EFI_STATUS            PoolStatus;

    AllocStatus = gBS->AllocatePages (AllocateMaxAddress, EfiReservedMemoryType, 24, &RawBase);
    PoolStatus  = gBS->AllocatePool (EfiBootServicesData, 65536, (VOID **)&mMemMapBuf);
    if (!EFI_ERROR (AllocStatus) && !EFI_ERROR (PoolStatus) && (mMemMapBuf != NULL)) {
      mParkBase = (RawBase + 0xFFFFULL) & ~0xFFFFULL;
      ZeroMem ((VOID *)(UINTN)mParkBase, 8 * 0x1000);
      WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)mParkBase, 8 * 0x1000);

      mOrigExitBootServices = gBS->ExitBootServices;
      gBS->ExitBootServices = SmpFixExitBootServices;
      gBS->Hdr.CRC32        = 0;
      gBS->CalculateCrc32 (gBS, gBS->Hdr.HeaderSize, &gBS->Hdr.CRC32);
    }
  }

  return EFI_SUCCESS;
}
