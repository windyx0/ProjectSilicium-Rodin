path = r"D:\Downloads\ProjectSilicium\Mu-Silicium\Silicon\Silicium\SiliciumPkg\Drivers\SimpleFbDxe\SimpleFb.c"
with open(path, "r", encoding="utf-8") as f:
    text = f.read()

if "#include <Library/IoLib.h>" not in text:
    text = text.replace("#include <Library/DebugLib.h>", "#include <Library/DebugLib.h>\n#include <Library/IoLib.h>")

fix = """
  //
  // MediaTek OVL Alpha Blending Fix:
  // Windows Boot Manager and winload write BGRX with Alpha = 0x00.
  // By default, MediaTek OVL engine blends with per-pixel alpha, treating 0x00 as 100% transparent.
  // Setting BIT28 (OVL_CONST_BLEND) in layer pitch registers disables per-pixel alpha and forces
  // constant opaque blending, making Windows boot UI, spinners, recovery screens, and BSODs visible!
  //
  {
    EFI_MEMORY_REGION_DESCRIPTOR OvlRegion;
    if (!EFI_ERROR (LocateMemoryRegionByName ("Display OVL", &OvlRegion)) && OvlRegion.Address != 0) {
      DEBUG ((EFI_D_ERROR, "[Display] Found Display OVL at 0x%lx, enabling Constant Blending...\\n", OvlRegion.Address));
      #define MTK_OVL_CONST_BLEND BIT28
      for (UINTN ovl = 0; ovl < 4; ovl++) {
        UINTN Base = (UINTN)OvlRegion.Address + 0x2000 + (ovl * 0x1000);
        MmioOr32 (Base + 0x44, MTK_OVL_CONST_BLEND);
        MmioOr32 (Base + 0x64, MTK_OVL_CONST_BLEND);
      }
    }
  }

  return EFI_SUCCESS;
"""

old_lf = "  return EFI_SUCCESS;\n\ncleanup:"
old_crlf = "  return EFI_SUCCESS;\r\n\r\ncleanup:"

if old_crlf in text:
    text = text.replace(old_crlf, fix.replace("\n", "\r\n") + "\r\ncleanup:")
elif old_lf in text:
    text = text.replace(old_lf, fix + "\ncleanup:")

with open(path, "w", encoding="utf-8") as f:
    f.write(text)

print("SimpleFb.c patched successfully!")
