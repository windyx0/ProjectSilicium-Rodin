import sys
import zipfile
from pathlib import Path

bin_path = Path(sys.argv[1])
ub_path = Path(sys.argv[2])
zip_out = Path(sys.argv[3])

ub_bytes = ub_path.read_bytes().replace(b"\r\n", b"\n")
bin_bytes = bin_path.read_bytes()

with zipfile.ZipFile(zip_out, "w", compression=zipfile.ZIP_DEFLATED) as z:
    info_ub = zipfile.ZipInfo("META-INF/com/google/android/update-binary")
    info_ub.external_attr = 0o755 << 16
    z.writestr(info_ub, ub_bytes)

    info_us = zipfile.ZipInfo("META-INF/com/google/android/updater-script")
    info_us.external_attr = 0o644 << 16
    z.writestr(info_us, b"# Dummy\n")

    info_bin = zipfile.ZipInfo("sipart")
    info_bin.external_attr = 0o755 << 16
    z.writestr(info_bin, bin_bytes)

print(f"ZIP_OK: {zip_out} ({zip_out.stat().st_size} bytes)")
