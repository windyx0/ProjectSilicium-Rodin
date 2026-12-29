#!/usr/bin/env python3
"""V4 compatibility update for ARM64 storufs.sys (10.0.26100.9278) on MediaTek MT6899 ACPI UFS.

1. UfsMapRegisters: skip QCOM-only FeatureFlags check so ACPI BAR maps cleanly.
2. HwFindAdapter: force 32-bit (<4GB) DMA to match GDV0._DMA (Dma32BitAddresses=1, Dma64BitAddresses=0).
3. UfsRegistryReadControllerSettings: set default FeatureFlags=0x1E and CommandTimeoutInMS=500.
4. UfsEnableHostController: preserve live UEFI HCE=1/HCS.DP=1 link instead of resetting HCE.
5. UfsStartAdapter: when HCS.DP=1, skip DME_LINKSTARTUP retries cleanly.
6. UfsSwitchPowerMode: switch cleanly to MediaTek FASTAUTO_MODE (0x44) with PA_NO_ADAPT (3), PA_PWRMODEUSERDATA0..5, and 500 ms wait.
"""

import hashlib
import os
import struct
import sys

INPUT_PATH = r"<USER_HOME>\Downloads\ProjectSilicium\storufs_orig.sys"
OUTPUT_PATH = r"<USER_HOME>\Downloads\ProjectSilicium\storufs_acpi_patched.sys"

EXPECTED_SHA256 = "0b4b46d22d8374d908e3b2cbf2ffaef1c3c118af018d2679a877cef4eb36ea5b"
EXPECTED_LEN = 125944

# (rva, expected_orig_insn, patched_insn, description)
PATCHES = [
    # 1. UfsMapRegisters: skip QCOM FeatureFlags bit 30 gate when x22 == 0 -> jump to 0x14000f044 when x22 != 0
    (0xF028, 0x36F000E8, 0xB50000F6, "UfsMapRegisters: cbnz x22, 0x14000f044"),

    # 2. HwFindAdapter: match GDV0._DMA (<4GB 32-bit DMA): Dma32BitAddresses (+0x57) = 1, Dma64BitAddresses (+0x90) = 0
    (0x61E8, 0x52800048, 0x39015E89, "HwFindAdapter: strb w9, [x20, #0x57] (Dma32BitAddresses=1)"),
    (0x61EC, 0x39024288, 0x3902429F, "HwFindAdapter: strb wzr, [x20, #0x90] (Dma64BitAddresses=0)"),

    # 3. UfsRegistryReadControllerSettings: default FeatureFlags = 0x1E while keeping registry override
    (0x795C, 0x35000140, 0x350000C0, "RegRead: cbnz w0, 0x140007974 (use 0x1E default if reg absent)"),
    (0x7964, 0x36C000E9, 0x14000007, "RegRead: b 0x140007980 (store reg FeatureFlags directly if present)"),
    (0x7974, 0x1A881128, 0x528003C8, "RegRead: mov w8, #0x1e (DisableAutoH8|DisablePoFx|DisableCrypto|LegacyDBR)"),

    # 4. UfsRegistryReadControllerSettings: default CommandTimeoutInMS = 500 ms instead of 10000 ms
    (0x7C3C, 0x5284E208, 0x52803E88, "RegRead: mov w8, #0x1f4 (default CommandTimeoutInMS=500)"),

    # 5. UfsEnableHostController: if HCS.DP == 1, preserve active HCE=1 without resetting controller
    (0x6BC4, 0xD00000A8, 0xD00000B7, "UfsEnableHostController: adrp x23, 0x14001c000"),
    (0x6BC8, 0xF940C908, 0xF940CAE8, "UfsEnableHostController: ldr x8, [x23, #0x190] (StorPortReadRegisterUlong)"),
    (0x6BD8, 0xD00000A8, 0x37000A00, "UfsEnableHostController: tbnz w0, #0, 0x140006d18 (HCS.DP==1)"),
    (0x6BDC, 0xF940B908, 0xF940BAE8, "UfsEnableHostController: ldr x8, [x23, #0x170] (StorPortWriteRegisterUlong)"),

    # 6. UfsStartAdapter: if HCS.DP == 1, skip DME_LINKSTARTUP retries
    (0x82E0, 0xB94E2E68, 0x900000B7, "UfsStartAdapter: adrp x23, 0x14001c000"),
    (0x82E4, 0x36F00068, 0x52800015, "UfsStartAdapter: mov w21, #0"),
    (0x82E8, 0xAA1303E0, 0x52800000, "UfsStartAdapter: mov w0, #0"),
    (0x82EC, 0x9400224D, 0x14000008, "UfsStartAdapter: b 0x14000830c"),

    # 7. UfsSwitchPowerMode: configure MediaTek FASTAUTO_MODE (0x44) with PA_NO_ADAPT, PA_PWRMODEUSERDATA0..5, and 500 ms wait
    (0xE2D4, 0xB9400683, 0x52800063, "UfsSwitchPowerMode: mov w3, #3 (PA_TXHSADAPTTYPE = PA_NO_ADAPT)"),
    (0xE318, 0x540002C3, 0xD503201F, "UfsSwitchPowerMode: nop (always set PA_PWRMODEUSERDATA0..5)"),
    (0xE468, 0x540003E0, 0xD503201F, "UfsSwitchPowerMode: nop (keep HS power mode parameters)"),
    (0xE4EC, 0x52800234, 0x52800894, "UfsSwitchPowerMode: mov w20, #0x44 (FASTAUTO_MODE)"),
    (0xE538, 0x5284E21A, 0x52800C9A, "UfsSwitchPowerMode: mov w26, #0x64 (500 ms timeout multiplier)"),
]


def compute_pe_checksum(buf: bytearray, cksum_off: int) -> int:
    """Compute standard PE32+ CheckSumMappedFile 16-bit folded checksum + length."""
    acc = 0
    padded_len = len(buf) + (len(buf) & 1)
    for i in range(0, padded_len, 2):
        if i == cksum_off or i == cksum_off + 2:
            continue
        lo = buf[i]
        hi = buf[i + 1] if (i + 1) < len(buf) else 0
        acc += lo | (hi << 8)
        acc = (acc & 0xFFFF) + (acc >> 16)
    acc = (acc & 0xFFFF) + (acc >> 16)
    return (acc + len(buf)) & 0xFFFFFFFF


def main() -> int:
    if not os.path.isfile(INPUT_PATH):
        print(f"ERROR: Input file not found: {INPUT_PATH}", file=sys.stderr)
        return 1

    raw = open(INPUT_PATH, "rb").read()
    orig_sha = hashlib.sha256(raw).hexdigest().lower()
    if orig_sha != EXPECTED_SHA256 or len(raw) != EXPECTED_LEN:
        print(
            f"ERROR: Unexpected storufs.sys! len={len(raw)} (expected {EXPECTED_LEN}), "
            f"sha256={orig_sha} (expected {EXPECTED_SHA256})",
            file=sys.stderr,
        )
        return 1

    data = bytearray(raw)
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe_off : pe_off + 4] != b"PE\x00\x00":
        print(f"ERROR: Invalid PE signature at 0x{pe_off:X}", file=sys.stderr)
        return 1

    opt_off = pe_off + 24
    opt_magic = struct.unpack_from("<H", data, opt_off)[0]
    if opt_magic != 0x020B:
        print(f"ERROR: Not PE32+ (magic=0x{opt_magic:04X})", file=sys.stderr)
        return 1

    cksum_off = opt_off + 64
    orig_cksum = struct.unpack_from("<I", data, cksum_off)[0]
    calc_orig_cksum = compute_pe_checksum(data, cksum_off)
    if calc_orig_cksum != orig_cksum:
        print(
            f"ERROR: PE checksum check failed on original binary: "
            f"calc=0x{calc_orig_cksum:08X} != header=0x{orig_cksum:08X}",
            file=sys.stderr,
        )
        return 1

    num_sec = struct.unpack_from("<H", data, pe_off + 6)[0]
    opt_size = struct.unpack_from("<H", data, pe_off + 20)[0]
    sec_table_off = opt_off + opt_size

    text_va = text_ra = text_rsz = None
    for idx in range(num_sec):
        s_off = sec_table_off + idx * 40
        sec_name = data[s_off : s_off + 8].rstrip(b"\x00").decode("ascii", errors="replace")
        if sec_name == ".text":
            _, text_va, text_rsz, text_ra = struct.unpack_from("<IIII", data, s_off + 8)
            break

    if text_va is None:
        print("ERROR: .text section not found", file=sys.stderr)
        return 1

    resolved_patches = []
    for rva, orig_insn, patch_insn, desc in PATCHES:
        foff = text_ra + (rva - text_va)
        if not (text_ra <= foff < text_ra + text_rsz):
            print(f"ERROR: Target offset 0x{foff:X} (RVA 0x{rva:X}) outside .text", file=sys.stderr)
            return 1
        found_insn = struct.unpack_from("<I", data, foff)[0]
        if found_insn != orig_insn:
            print(
                f"ERROR: Unexpected instruction at 0x{foff:X} (RVA 0x{rva:X}): "
                f"0x{found_insn:08X} != 0x{orig_insn:08X} ({desc})",
                file=sys.stderr,
            )
            return 1
        resolved_patches.append((foff, rva, orig_insn, patch_insn, desc))

    # 1. Apply all verified ARM64 instruction patches
    for foff, _, _, patch_insn, _ in resolved_patches:
        struct.pack_into("<I", data, foff, patch_insn)

    # 2. Strip invalid Authenticode Security Directory cleanly (ends at EOF)
    sec_dir_off = opt_off + 112 + 4 * 8
    cert_off, cert_sz = struct.unpack_from("<II", data, sec_dir_off)
    if cert_off == 0 or cert_off + cert_sz != len(data):
        print(
            f"ERROR: Security directory (0x{cert_off:X}, 0x{cert_sz:X}) does not reach EOF 0x{len(data):X}",
            file=sys.stderr,
        )
        return 1

    struct.pack_into("<II", data, sec_dir_off, 0, 0)
    del data[cert_off:]

    # 3. Recompute and write PE CheckSum
    new_cksum = compute_pe_checksum(data, cksum_off)
    struct.pack_into("<I", data, cksum_off, new_cksum)

    with open(OUTPUT_PATH, "wb") as f:
        f.write(data)

    patched_sha = hashlib.sha256(data).hexdigest().upper()
    print(f"Original : {INPUT_PATH}")
    print(f"  Size={len(raw)} bytes, CheckSum=0x{orig_cksum:08X}, SHA256={orig_sha.upper()}")
    print(f"Patched  : {OUTPUT_PATH}")
    for foff, rva, orig_insn, patch_insn, desc in resolved_patches:
        print(f"  FileOff=0x{foff:X} (RVA 0x{rva:X}): 0x{orig_insn:08X} -> 0x{patch_insn:08X} | {desc}")
    print(f"  Stripped Authenticode cert (0x{cert_off:X}..0x{cert_off + cert_sz:X})")
    print(f"  Size={len(data)} bytes, CheckSum=0x{new_cksum:08X}, SHA256={patched_sha}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
