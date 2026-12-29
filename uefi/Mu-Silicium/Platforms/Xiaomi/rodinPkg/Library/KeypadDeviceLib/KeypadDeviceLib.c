#include <Uefi.h>

#include <Library/BaseMemoryLib.h>
#include <Library/BitmapLib.h>
#include <Library/KeypadDeviceLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>

//
// Hardware Definitions for Dimensity 8400 (MT6899) Keypad & MT6363 PMIC SPMI
//
#define KP_BASE                 0x1C00E000
#define KP_STA                  (KP_BASE + 0x0000)
#define KP_MEM1                 (KP_BASE + 0x0004)
#define KP_MEM2                 (KP_BASE + 0x0008)

#define SPMI_PMIF_BASE          0x1CC04000ULL
#define PMIF_ACC_OFF            0x0800
#define PMIF_RDATA_OFF          0x0814
#define PMIF_VLD_CLR_OFF        0x0824
#define PMIF_STA_OFF            0x0828

STATIC
UINT32
SpmiRead8 (
  IN UINT8  Slave,
  IN UINT16 Reg)
{
  UINTN Sta    = (UINTN)(SPMI_PMIF_BASE + PMIF_STA_OFF);
  UINTN Acc    = (UINTN)(SPMI_PMIF_BASE + PMIF_ACC_OFF);
  UINTN Rdata  = (UINTN)(SPMI_PMIF_BASE + PMIF_RDATA_OFF);
  UINTN VldClr = (UINTN)(SPMI_PMIF_BASE + PMIF_VLD_CLR_OFF);

  if ((MmioRead32 (Sta) & 0x0EU) == 0x0CU) {
    MmioWrite32 (VldClr, 1);
  }
  for (UINTN i = 0; i < 3000; i++) {
    if ((MmioRead32 (Sta) & 0x0EU) == 0) {
      break;
    }
  }
  MmioWrite32 (Acc, 0xC0000000U | ((UINT32)Slave << 24) | (UINT32)Reg);
  for (UINTN i = 0; i < 6000; i++) {
    if ((MmioRead32 (Sta) & 0x0EU) == 0x0CU) {
      UINT32 Val = MmioRead32 (Rdata) & 0xFFU;
      MmioWrite32 (VldClr, 1);
      for (UINTN j = 0; j < 1000; j++) {
        if ((MmioRead32 (Sta) & 0x0EU) == 0) {
          break;
        }
      }
      return Val;
    }
  }
  MmioWrite32 (VldClr, 1);
  return 0xFFFFFFFFU;
}

typedef struct {
  KEY_CONTEXT EfiKeyContext;
  UINT32      KeyId; // 0 = VolUp, 1 = VolDown, 2 = Power
} KEY_CONTEXT_PRIVATE;

UINTN gBitmapScanCodes[BITMAP_NUM_WORDS(0x18)]    = {0};
UINTN gBitmapUnicodeChars[BITMAP_NUM_WORDS(0x7f)] = {0};

EFI_KEY_DATA gKeyDataPowerDown      = {.Key = {.ScanCode = SCAN_RIGHT,}};
EFI_KEY_DATA gKeyDataPowerUp        = {.Key = {.ScanCode = SCAN_LEFT,}};
EFI_KEY_DATA gKeyDataPowerLongpress = {.Key = {.ScanCode = SCAN_ESC,}};

#define MS2NS(ms) (((UINT64)(ms)) * 1000000ULL)

STATIC
inline
VOID
KeySetState (
  UINT16  ScanCode,
  CHAR16  UnicodeChar,
  BOOLEAN Value)
{
  if (ScanCode && ScanCode < 0x18) {
    if (Value) {
      BitmapSet(gBitmapScanCodes, ScanCode);
    } else {
      BitmapClear(gBitmapScanCodes, ScanCode);
    }
  }

  if (UnicodeChar && UnicodeChar < 0x7f) {
    if (Value) {
      BitmapSet(gBitmapUnicodeChars, UnicodeChar);
    } else {
      BitmapClear(gBitmapUnicodeChars, UnicodeChar);
    }
  }
}

STATIC
inline
BOOLEAN
KeyGetState (
  UINT16 ScanCode,
  CHAR16 UnicodeChar)
{
  if (ScanCode && ScanCode < 0x18) {
    if (!BitmapTest(gBitmapScanCodes, ScanCode)) {
      return FALSE;
    }
  }

  if (UnicodeChar && UnicodeChar < 0x7f) {
    if (!BitmapTest(gBitmapUnicodeChars, UnicodeChar)) {
      return FALSE;
    }
  }

  return TRUE;
}

STATIC
inline
VOID
LibKeyInitializeKeyContext (KEY_CONTEXT *Context)
{
  SetMem(&Context->KeyData, sizeof(Context->KeyData), 0);

  Context->Time      = 0;
  Context->State     = KEYSTATE_RELEASED;
  Context->Repeat    = FALSE;
  Context->Longpress = FALSE;
}

STATIC
inline
VOID
LibKeyUpdateKeyStatus (
  KEY_CONTEXT       *Context,
  KEYPAD_RETURN_API *KeypadReturnApi,
  BOOLEAN            IsPressed,
  UINT64             Delta)
{
  KeySetState (Context->KeyData.Key.ScanCode, Context->KeyData.Key.UnicodeChar, IsPressed);

  Context->Time += Delta;

  switch (Context->State) {
    case KEYSTATE_RELEASED:
      if (IsPressed) {
        Context->Time  = 0;
        Context->State = KEYSTATE_PRESSED;
      }
      break;

    case KEYSTATE_PRESSED:
      if (IsPressed) {
        if (Context->Repeat && Context->Time >= MS2NS(100)) {
          KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &Context->KeyData);
          Context->Time   = 0;
          Context->Repeat = TRUE;
        } else if (!Context->Longpress && Context->Time >= MS2NS(400)) {
          if (Context->KeyData.Key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
            if (KeyGetState (SCAN_DOWN, 0)) {
              KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &gKeyDataPowerDown);
            } else if (KeyGetState (SCAN_UP, 0)) {
              KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &gKeyDataPowerUp);
            } else {
              KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &gKeyDataPowerLongpress);
            }
          } else {
            if (!KeyGetState (0, CHAR_CARRIAGE_RETURN)) {
              KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &Context->KeyData);
              Context->Time   = 0;
              Context->Repeat = TRUE;
            }
          }
          Context->Longpress = TRUE;
        }
      } else {
        if (!Context->Longpress) {
          KeypadReturnApi->PushEfikeyBufTail (KeypadReturnApi, &Context->KeyData);
          Context->State = KEYSTATE_LONGPRESS_RELEASE;
        } else if (Context->Time >= MS2NS(10)) {
          Context->Time      = 0;
          Context->Repeat    = FALSE;
          Context->Longpress = FALSE;
          Context->State     = KEYSTATE_RELEASED;
        }
      }
      break;

    case KEYSTATE_LONGPRESS_RELEASE:
      Context->Time      = 0;
      Context->Repeat    = FALSE;
      Context->Longpress = FALSE;
      Context->State     = KEYSTATE_RELEASED;
      break;

    default:
      break;
  }
}

STATIC KEY_CONTEXT_PRIVATE KeyContextVolumeUp;
STATIC KEY_CONTEXT_PRIVATE KeyContextVolumeDown;
STATIC KEY_CONTEXT_PRIVATE KeyContextPower;

STATIC UINT32  gBaseMem1      = 0;
STATIC UINT32  gBaseMem2      = 0;
STATIC BOOLEAN gCalibrated    = FALSE;
STATIC BOOLEAN gSpmiKeysValid = FALSE;

RETURN_STATUS
EFIAPI
KeypadDeviceConstructor ()
{
  KeyContextVolumeUp.KeyId   = 0;
  KeyContextVolumeDown.KeyId = 1;
  KeyContextPower.KeyId      = 2;
  gCalibrated    = FALSE;
  gSpmiKeysValid = FALSE;

  DEBUG ((EFI_D_INFO, "KeypadDeviceLib: Dimensity 8400 Direct Hardware Initialized\n"));
  return RETURN_SUCCESS;
}

EFI_STATUS
EFIAPI
KeypadDeviceReset (KEYPAD_DEVICE_PROTOCOL *This)
{
  LibKeyInitializeKeyContext(&KeyContextVolumeUp.EfiKeyContext);
  KeyContextVolumeUp.EfiKeyContext.KeyData.Key.ScanCode   = SCAN_UP;

  LibKeyInitializeKeyContext(&KeyContextVolumeDown.EfiKeyContext);
  KeyContextVolumeDown.EfiKeyContext.KeyData.Key.ScanCode = SCAN_DOWN;

  LibKeyInitializeKeyContext(&KeyContextPower.EfiKeyContext);
  KeyContextPower.EfiKeyContext.KeyData.Key.UnicodeChar   = CHAR_CARRIAGE_RETURN;

  UINT32 InitPm1E = SpmiRead8 (4, 0x001E);
  gSpmiKeysValid  = (InitPm1E != 0xFFFFFFFFU && (InitPm1E & 0x1AU) != 0U);

  gBaseMem1   = MmioRead32(KP_MEM1);
  gBaseMem2   = MmioRead32(KP_MEM2);
  gCalibrated = TRUE;

  return EFI_SUCCESS;
}

EFI_STATUS
KeypadDeviceGetKeys (
  KEYPAD_DEVICE_PROTOCOL *This,
  KEYPAD_RETURN_API      *KeypadReturnApi,
  UINT64                  Delta)
{
  BOOLEAN VolUpPressed   = FALSE;
  BOOLEAN VolDownPressed = FALSE;
  BOOLEAN PowerPressed   = FALSE;

  if (!gCalibrated) {
    UINT32 InitPm1E = SpmiRead8 (4, 0x001E);
    gSpmiKeysValid  = (InitPm1E != 0xFFFFFFFFU && (InitPm1E & 0x1AU) != 0U);
    gBaseMem1       = MmioRead32(KP_MEM1);
    gBaseMem2       = MmioRead32(KP_MEM2);
    gCalibrated     = TRUE;
  }

  //
  // Check SoC Matrix Keypad MMIO (0x1C00E000) as fallback
  //
  UINT32 Mem1 = MmioRead32(KP_MEM1);
  UINT32 Mem2 = MmioRead32(KP_MEM2);
  UINT32 Delta1 = Mem1 ^ gBaseMem1;
  UINT32 Delta2 = Mem2 ^ gBaseMem2;

  // KP_MEM1: bit 0 = VolDown, bit 8 = Power, bit 17 = VolUp (hw-rstkey=0x11 in fdt.dts)
  // ONLY Delta is checked so idle state is strictly unpressed!
  if ((Delta1 & (1 << 0)) != 0) {
    VolDownPressed = TRUE;
  }
  if ((Delta1 & (1 << 8)) != 0) {
    PowerPressed = TRUE;
  }
  if ((Delta1 & (1 << 17)) != 0 || (Delta2 & (1 << 1)) != 0) {
    VolUpPressed = TRUE;
  }

  //
  // Check MT6363 PMIC keys over SPMI PMIF (Slave 4, Reg 0x001E, active-LOW)
  //
  if (gSpmiKeysValid) {
    UINT32 Pm1E = SpmiRead8 (4, 0x001E);
    if (Pm1E <= 0xFFU) {
      if ((Pm1E & 0x02U) == 0) {
        PowerPressed = TRUE;
      }
      if ((Pm1E & 0x08U) == 0) {
        VolDownPressed = TRUE;
      }
      if ((Pm1E & 0x10U) == 0) {
        VolUpPressed = TRUE;
      }
    }
  }

  //
  // Update Each Key Status
  //
  LibKeyUpdateKeyStatus(&KeyContextVolumeUp.EfiKeyContext, KeypadReturnApi, VolUpPressed, Delta);
  LibKeyUpdateKeyStatus(&KeyContextVolumeDown.EfiKeyContext, KeypadReturnApi, VolDownPressed, Delta);
  LibKeyUpdateKeyStatus(&KeyContextPower.EfiKeyContext, KeypadReturnApi, PowerPressed, Delta);

  return EFI_SUCCESS;
}
