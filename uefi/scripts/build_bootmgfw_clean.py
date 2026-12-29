"""Build a clean, minimal-patch bootmgfw.efi for Xiaomi POCO X7 Pro (rodin / MT6899).

Removes all custom [SILICIUM] text hooks and colored 40x40 milestone squares from
bootmgfw_instrumented.efi by patching the clean stock binary with ONLY the two
required functional fixes plus updated PE CheckSum:
  1. VA 0x1003e248: mov w0, #0        (AllocateAnyPages for MT6899 DRAM layout)
  2. VA 0x1004ef18: mov w0, #0; ret   (Bypass BmpFwVerifySelfIntegrity)
"""
from pathlib import Path
import struct
import hashlib
import pefile


def va_to_off(pe: pefile.PE, base: int, va: int) -> int:
    rva = va - base
    for s in pe.sections:
        if s.VirtualAddress <= rva < s.VirtualAddress + s.Misc_VirtualSize:
            return s.PointerToRawData + (rva - s.VirtualAddress)
    raise ValueError(f"VA 0x{va:X} not mapped in any PE section")


def set_pe_checksum(buf: bytearray) -> int:
    e_lfanew = struct.unpack_from("<I", buf, 0x3C)[0]
    csum_off = e_lfanew + 24 + 64
    tmp = bytearray(buf)
    struct.pack_into("<I", tmp, csum_off, 0)
    total = 0
    for i in range(0, len(tmp), 2):
        word = tmp[i] | ((tmp[i + 1] if i + 1 < len(tmp) else 0) << 8)
        total += word
        total = (total & 0xFFFF) + (total >> 16)
    total = (total & 0xFFFF) + (total >> 16)
    total += len(tmp)
    csum = total & 0xFFFFFFFF
    struct.pack_into("<I", buf, csum_off, csum)
    return csum


def main() -> None:
    root = Path(__file__).resolve().parent.parent
    src = root / "bootmgfw.efi.stock_clean"
    if not src.is_file():
        raise FileNotFoundError(f"Clean stock bootmgfw.efi not found: {src}")
    dst = root / "bootmgfw_clean.efi"

    raw = src.read_bytes()
    pe = pefile.PE(data=raw)
    base = pe.OPTIONAL_HEADER.ImageBase
    data = bytearray(raw)

    patches = [
        (0x1003E248, bytes.fromhex("00008052"), "AllocatePages -> AllocateAnyPages (mov w0, #0)"),
        (0x1004EF18, bytes.fromhex("00008052c0035fd6"), "Bypass BmpFwVerifySelfIntegrity (mov w0, #0; ret)"),
    ]

    for va, patch_bytes, desc in patches:
        off = va_to_off(pe, base, va)
        orig = bytes(data[off : off + len(patch_bytes)])
        print(f"VA 0x{va:X} (off 0x{off:X}): {orig.hex()} -> {patch_bytes.hex()}  ({desc})")
        data[off : off + len(patch_bytes)] = patch_bytes

    new_csum = set_pe_checksum(data)
    dst.write_bytes(data)

    diffs = [i for i in range(len(raw)) if raw[i] != data[i]]
    sha = hashlib.sha256(data).hexdigest()
    print(f"Saved: {dst} ({len(data)} bytes)")
    print(f"Total changed bytes vs stock_clean: {len(diffs)}")
    print(f"New PE CheckSum: 0x{new_csum:08X}")
    print(f"SHA-256: {sha}")


if __name__ == "__main__":
    main()
