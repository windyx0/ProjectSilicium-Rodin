#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/SerialPortLib.h>
#include <Library/SiliciumLogBuffer.h>
#include <Library/TimerLib.h>

#include "FrameBuffer.h"
#include "Font.h"

inline
STATIC
UINT8*
DrawPixel (
  IN UINT8  *Pixels,
  IN UINT32  PixelColor,
  IN UINT32  FontScale)
{
  // Repeat Action
  for (UINT8 i = 0; i < FontScale; i++) {
    // Save Pixel Color
    UINT32 Color = PixelColor;

    // Go theu each Byte
    for (UINT8 j = 0; j < FB_BPP; j++) {
      // Update Pixel Color
      *Pixels++ = (UINT8)Color;

      // Shift Pixel Color
      Color >>= 8;
    }
  }

  return Pixels;
}

inline
STATIC
UINT8*
DrawRow (
  IN UINT8  *Pixels,
  IN UINT32  RowData,
  IN UINT32  FontScale,
  IN UINTN   Stride)
{
  // Repeat Action
  for (UINT8 i = 0; i < FontScale; i++) {
    // Save Row Data
    UINT32 Data = RowData;

    // Go thru each Pixel
    for (UINT8 j = 0; j < FONT_WIDTH; j++) {
      // Set Pixel Color
      UINT32 PixelColor = (Data & 1) ? 0xFFFFFFFF : 0x00000000;
      
      // Draw Pixel Color
      Pixels = DrawPixel (Pixels, PixelColor, FontScale);

      // Shift Row
      Data >>= 1;
    }

    // Append Stride
    Pixels += Stride;
  }
  
  return Pixels;
}

VOID
DrawGlyph (
  IN UINT8  *Pixels,
  IN UINT64  Glyph,
  IN UINT32  FontScale)
{
  // Calculate Stride
  UINTN Stride = (FB_STRIDE - (FONT_WIDTH * FontScale)) * FB_BPP;

  // Split Glyph
  UINT32 TopGlyph    = (UINT32)(Glyph >> 32);
  UINT32 BottomGlyph = (UINT32)Glyph;

  // Set Inital Row Data
  UINT32 RowData = TopGlyph;

  // Go thru each Row
  for (UINT8 Row = 0; Row < 12; Row++) {
    // Switch Row Data
    if (Row == 6) {
      RowData = BottomGlyph;
    }

    // Draw Row
    Pixels = DrawRow (Pixels, RowData, FontScale, Stride);

    // Shift to next Row
    RowData >>= FONT_WIDTH;
  }
}

UINT8
GetFontScale ()
{
  // High-DPI scaling for rodin (1220x2712): font scale 3 gives clear, readable text
  return 3;
}

STATIC
VOID
ScrollScreenUp (
  IN EFI_PHYSICAL_ADDRESS FbBase
  )
{
  UINT8 FontScale = GetFontScale ();
  UINTN LineHeight = (FONT_HEIGHT - 4) * FontScale;
  UINTN LineBytes = FB_STRIDE * LineHeight * FB_BPP;
  UINTN RemainingBytes = (FB_HEIGHT - LineHeight) * FB_STRIDE * FB_BPP;

  CopyMem ((VOID *)(UINTN)FbBase, (VOID *)(UINTN)(FbBase + LineBytes), RemainingBytes);
  ZeroMem ((VOID *)(UINTN)(FbBase + RemainingBytes), LineBytes);
}

VOID
AdvanceNewLine (
  IN EFI_PHYSICAL_ADDRESS       FbBase,
  IN UINT64                     FbLength,
  IN EFI_FRAME_BUFFER_POSITION *CurrentPosition,
  IN EFI_FRAME_BUFFER_POSITION  MaxPosition)
{
  // Wait
  MicroSecondDelay (FB_DELAY_US);

  // Update Position
  CurrentPosition->XPos = 0;
  CurrentPosition->YPos += 1;

  // Verify Y Position
  while (CurrentPosition->YPos >= MaxPosition.YPos) {
    ScrollScreenUp (FbBase);
    CurrentPosition->YPos = MaxPosition.YPos - 1;
  }
}

#define SHARED_CURSOR_MAGIC 0x53494C49 // "SILI"

typedef struct {
  UINT32 Magic;
  EFI_FRAME_BUFFER_POSITION Pos;
} SHARED_CURSOR_STATE;

STATIC
EFI_FRAME_BUFFER_POSITION*
GetSharedCursor (
  IN EFI_PHYSICAL_ADDRESS FbBase,
  IN UINT64               FbLength
  )
{
  SHARED_CURSOR_STATE *State;

  if (FbBase == 0 || FbLength < 128) {
    STATIC EFI_FRAME_BUFFER_POSITION FallbackPos = {0, 0};
    return &FallbackPos;
  }

  State = (SHARED_CURSOR_STATE *)(UINTN)(FbBase + FbLength - 64);
  if (State->Magic != SHARED_CURSOR_MAGIC) {
    State->Magic    = SHARED_CURSOR_MAGIC;
    State->Pos.XPos = 0;
    State->Pos.YPos = 0;
  }
  return &State->Pos;
}

VOID
GetFbPositions (
  IN  EFI_PHYSICAL_ADDRESS        FbBase,
  IN  UINT64                      FbLength,
  IN  UINT8                       FontScale,
  OUT EFI_FRAME_BUFFER_POSITION **CurrentPosition,
  OUT EFI_FRAME_BUFFER_POSITION  *MaxPosition)
{
  EFI_FRAME_BUFFER_POSITION LocalMaxPosition;
  EFI_FRAME_BUFFER_POSITION *SharedPos;

  // Calculate Max Positions
  LocalMaxPosition.XPos = FB_WIDTH  / ((FONT_WIDTH  + 1) * FontScale);
  LocalMaxPosition.YPos = FB_HEIGHT / ((FONT_HEIGHT - 4) * FontScale);

  SharedPos = GetSharedCursor (FbBase, FbLength);

  if (SharedPos->XPos >= LocalMaxPosition.XPos) {
    SharedPos->XPos = 0;
  }
  while (SharedPos->YPos >= LocalMaxPosition.YPos) {
    ScrollScreenUp (FbBase);
    SharedPos->YPos = LocalMaxPosition.YPos - 1;
  }

  // Pass Positions
  *CurrentPosition = SharedPos;
  *MaxPosition     = LocalMaxPosition;
}

VOID
WriteFrameBuffer (
  IN EFI_PHYSICAL_ADDRESS FbBase,
  IN UINT64               FbLength,
  IN UINT8                Character)
{
  EFI_FRAME_BUFFER_POSITION *CurrentPosition;
  EFI_FRAME_BUFFER_POSITION  MaxPosition;
  UINT8                     *Pixels;

  // Set Glyph Font
  STATIC CONST UINT64 GlyphFont[] = GLYPH_FONT;

  // Set Glyph Font Scale
  UINT8 GlyphFontScale = GetFontScale ();

  // Get Frame Buffer Positions
  GetFbPositions (FbBase, FbLength, GlyphFontScale, &CurrentPosition, &MaxPosition);

  // Skip Invalid ACSII Characters
  if (Character >= 127) {
    return;
  }

  // Handle Control Characters
  if (Character < 32) {
    if (Character == '\n') {
      AdvanceNewLine (FbBase, FbLength, CurrentPosition, MaxPosition);
    } else if (Character == '\r') {
      CurrentPosition->XPos = 0;
    }

    return;
  }

  // Skip leading Spaces
  if (CurrentPosition->XPos == 0 && Character == ' ') {
    return;
  }

  // Translate ACSII Character
  UINT64 Glyph = GlyphFont[Character - 32];

  // Calculate Glyph Dimension
  UINTN GlyphWidth  = (FONT_WIDTH  + 1) * GlyphFontScale;
  UINTN GlyphHeight = (FONT_HEIGHT - 4) * GlyphFontScale;

  // Set Glyph Pixels
  Pixels  = (VOID *)FbBase;
  Pixels += (UINTN)CurrentPosition->YPos * GlyphHeight * (FB_STRIDE * FB_BPP);
  Pixels += (UINTN)CurrentPosition->XPos * GlyphWidth  * FB_BPP;

  // Draw Glyph
  DrawGlyph (Pixels, Glyph, GlyphFontScale);

  // Increase X Position
  CurrentPosition->XPos++;

  // Check Max X Position
  if (CurrentPosition->XPos >= MaxPosition.XPos) {
    AdvanceNewLine (FbBase, FbLength, CurrentPosition, MaxPosition);
  }
}

EFI_STATUS
GetFrameBufferMemory (
  OUT EFI_PHYSICAL_ADDRESS *Base,
  OUT UINT64               *Length)
{
  EFI_MEMORY_REGION_DESCRIPTOR FbRegion;

  ZeroMem (&FbRegion, sizeof (FbRegion));
  LocateMemoryRegionByName ("Display Reserved", &FbRegion);
  if (!FbRegion.Address && !FbRegion.Length) {
    LocateMemoryRegionByName ("Display_Reserved", &FbRegion);
  }

  if (!FbRegion.Address && !FbRegion.Length) {
    // Hardware fallback for MT6899 rodin OLED framebuffer
    *Base   = 0xFCC20000;
    *Length = 0x033D0000;
    return EFI_SUCCESS;
  }

  // Pass Frame Buffer Memory
  *Base   = FbRegion.Address;
  *Length = FbRegion.Length;

  return EFI_SUCCESS;
}

STATIC
VOID
AppendToSharedLog (
  IN       EFI_PHYSICAL_ADDRESS FbBase,
  IN       UINT64               FbLength,
  IN CONST UINT8               *Buffer,
  IN       UINTN                NumberOfBytes
  )
{
  SILICIUM_LOG_BUFFER *Log;
  UINTN                i;

  if (FbBase == 0 || FbLength <= SILICIUM_LOG_TAIL_OFFSET || (SILICIUM_LOG_TAIL_OFFSET - 128) < sizeof (SILICIUM_LOG_BUFFER)) {
    return;
  }

  Log = (SILICIUM_LOG_BUFFER *)(UINTN)(FbBase + FbLength - SILICIUM_LOG_TAIL_OFFSET);
  if (Log->Magic != SILICIUM_LOG_MAGIC) {
    Log->Magic         = SILICIUM_LOG_MAGIC;
    Log->WriteOffset   = 0;
    Log->TotalBytes    = 0;
    Log->Wrapped       = 0;
    Log->FlushCallback = 0;
  }

  for (i = 0; i < NumberOfBytes; i++) {
    Log->Data[Log->WriteOffset++] = (CHAR8)Buffer[i];
    if (Log->WriteOffset >= SILICIUM_LOG_CAPACITY) {
      Log->WriteOffset = 0;
      Log->Wrapped     = 1;
    }
    Log->TotalBytes++;
  }
}

STATIC
BOOLEAN
StartsWithAscii (
  IN CONST UINT8  *Buffer,
  IN       UINTN   Length,
  IN CONST CHAR8  *Prefix
  )
{
  UINTN Index;

  for (Index = 0; Prefix[Index] != '\0'; Index++) {
    if ((Index >= Length) || (Buffer[Index] != (UINT8)Prefix[Index])) {
      return FALSE;
    }
  }

  return TRUE;
}

STATIC
BOOLEAN
IsSuppressedUsbScreenLog (
  IN CONST UINT8  *Buffer,
  IN       UINTN   NumberOfBytes
  )
{
  UINTN Offset;

  Offset = 0;
  while ((Offset < NumberOfBytes) &&
         ((Buffer[Offset] == '\r') || (Buffer[Offset] == '\n'))) {
    Offset++;
  }

  if (Offset >= NumberOfBytes) {
    return FALSE;
  }

  Buffer        += Offset;
  NumberOfBytes -= Offset;

  return StartsWithAscii (Buffer, NumberOfBytes, "[USB]")  ||
         StartsWithAscii (Buffer, NumberOfBytes, "[XHCI]") ||
         StartsWithAscii (Buffer, NumberOfBytes, "Xhc")    ||
         StartsWithAscii (Buffer, NumberOfBytes, "Usb")    ||
         StartsWithAscii (Buffer, NumberOfBytes, "USB");
}

UINTN
EFIAPI
SerialPortWrite (
  IN UINT8 *Buffer,
  IN UINTN  NumberOfBytes)
{
  EFI_STATUS           Status;
  EFI_PHYSICAL_ADDRESS FbBase;
  UINT64               FbLength;

  // Get Frame Buffer Memory
  Status = GetFrameBufferMemory (&FbBase, &FbLength);
  if (EFI_ERROR (Status)) {
    return 0;
  }

  // Get Interrupts State
  BOOLEAN InterruptState = ArmGetInterruptState ();

  // Disable Interrupts
  if (InterruptState) {
    ArmDisableInterrupts ();
  }

  // Capture every byte to shared RAM ring buffer before rendering glyphs
  AppendToSharedLog (FbBase, FbLength, Buffer, NumberOfBytes);

  // Write Debug Message to Frame Buffer (suppress noisy USB/xHCI lines on OLED)
  if (!IsSuppressedUsbScreenLog (Buffer, NumberOfBytes)) {
    for (UINTN i = 0; i < NumberOfBytes; i++) {
      WriteFrameBuffer (FbBase, FbLength, *Buffer++);
    }
  }

  // Enable Interrupts
  if (InterruptState) {
    ArmEnableInterrupts ();
  }

  // Ensure pixel stores have reached DRAM (Display buffer is WRITE_THROUGH)
  ArmDataSynchronizationBarrier ();

  return NumberOfBytes;
}

UINTN
EFIAPI
SerialPortRead (
  OUT UINT8 *Buffer,
  IN  UINTN  NumberOfBytes)
{
  return 0;
}

BOOLEAN
EFIAPI
SerialPortPoll ()
{
  return FALSE;
}

EFI_STATUS
EFIAPI
SerialPortSetControl (IN UINT32 Control)
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
SerialPortGetControl (OUT UINT32 *Control)
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
SerialPortSetAttributes (
  IN OUT UINT64             *BaudRate,
  IN OUT UINT32             *ReceiveFifoDepth,
  IN OUT UINT32             *Timeout,
  IN OUT EFI_PARITY_TYPE    *Parity,
  IN OUT UINT8              *DataBits,
  IN OUT EFI_STOP_BITS_TYPE *StopBits)
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
SerialPortInitialize ()
{
  return EFI_SUCCESS;
}
