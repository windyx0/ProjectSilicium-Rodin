#!/usr/bin/env python3
import argparse
import shutil
import struct
import sys
import uuid

DEFAULT_SRC_DISK = "4FEFA7FD-F00D-11EE-B977-806E6F6E6963"
DEFAULT_SRC_ESP  = "BB07B584-E164-4F5F-9A80-9E12E839734B"
DEFAULT_SRC_WIN  = "2C356C14-8D17-4013-8994-605C1DDCAF77"


def regf_checksum(hdr512: bytes) -> int:
    x = 0
    for i in range(0, 508, 4):
        x ^= struct.unpack_from("<I", hdr512, i)[0]
    if x == 0xFFFFFFFF:
        return 0xFFFFFFFE
    if x == 0:
        return 1
    return x


def replace_bytes(buf: bytearray, old_b: bytes, new_b: bytes, label: str, desc: str) -> int:
    if old_b == new_b:
        cnt = buf.count(old_b)
        print(f"[patch_bcd] {label}: {desc} без изменений (вхождений: {cnt})")
        return cnt
    cnt = 0
    pos = 0
    step = len(old_b)
    while True:
        idx = buf.find(old_b, pos)
        if idx < 0:
            break
        buf[idx:idx + step] = new_b
        cnt += 1
        pos = idx + step
    print(f"[patch_bcd] {label}: {desc} (замен: {cnt})")
    return cnt


def main() -> int:
    ap = argparse.ArgumentParser(description="Обновление GUID диска/ESP/Windows и локали загрузчика (ru-RU) в кусте Windows BCD")
    ap.add_argument("bcd_path", help="Путь к файлу куста BCD или SYSTEM")
    ap.add_argument("--disk-guid", required=True, help="Целевой GUID диска GPT")
    ap.add_argument("--esp-guid", required=True, help="Целевой PARTUUID раздела ESP")
    ap.add_argument("--win-guid", required=True, help="Целевой PARTUUID раздела Windows")
    ap.add_argument("--hive-type", default="bcd", choices=["bcd", "system"], help="Тип куста реестра (bcd или system)")
    ap.add_argument("--locale", default="ru-RU", choices=["ru-RU"], help="Локаль меню загрузки (только ru-RU)")
    ap.add_argument("--src-disk-guid", default=DEFAULT_SRC_DISK, help="Исходный GUID диска GPT")
    ap.add_argument("--src-esp-guid", default=DEFAULT_SRC_ESP, help="Исходный PARTUUID раздела ESP")
    ap.add_argument("--src-win-guid", default=DEFAULT_SRC_WIN, help="Исходный PARTUUID раздела Windows")
    args = ap.parse_args()

    for flag_name, raw_guid in (("--disk-guid", args.disk_guid), ("--esp-guid", args.esp_guid), ("--win-guid", args.win_guid)):
        if uuid.UUID(raw_guid).int == 0:
            if flag_name == "--disk-guid":
                print(
                    "[ОШИБКА] Недопустим нулевой --disk-guid (00000000-0000-0000-0000-000000000000): "
                    "Windows winload.efi отклоняет нулевой GUID диска GPT с ошибкой 0xC000000E (STATUS_NO_SUCH_DEVICE). "
                    "Сначала назначьте ненулевой Disk GUID в заголовке GPT (например: sgdisk --disk-guid=<uuid> /dev/block/sdc).",
                    file=sys.stderr,
                )
            else:
                print(f"[ОШИБКА] Недопустим нулевой {flag_name} ({raw_guid}).", file=sys.stderr)
            return 1

    with open(args.bcd_path, "rb") as f:
        raw = bytearray(f.read())

    if len(raw) < 4096 or raw[:4] != b"regf":
        print(f"[ОШИБКА] {args.bcd_path} не является корректным кустом реестра Windows (regf).", file=sys.stderr)
        return 1

    seq1, seq2 = struct.unpack_from("<II", raw, 4)
    stored_csum = struct.unpack_from("<I", raw, 508)[0]
    calc_csum = regf_checksum(bytes(raw[:512]))
    if stored_csum != calc_csum:
        print(f"[ОШИБКА] Несовпадение контрольной суммы входного BCD regf: в файле=0x{stored_csum:08X}, вычислено=0x{calc_csum:08X}", file=sys.stderr)
        return 1
    if seq1 != seq2:
        print(f"[ПРЕДУПРЕЖДЕНИЕ] В BCD seq1 ({seq1}) != seq2 ({seq2}); выполняется синхронизация seq2=seq1.", file=sys.stderr)
        struct.pack_into("<I", raw, 8, seq1)
        struct.pack_into("<I", raw, 508, regf_checksum(bytes(raw[:512])))

    c_disk = replace_bytes(raw, uuid.UUID(args.src_disk_guid).bytes_le, uuid.UUID(args.disk_guid).bytes_le,
                           "DISK_GUID", f"{args.src_disk_guid} -> {args.disk_guid}")
    c_esp  = replace_bytes(raw, uuid.UUID(args.src_esp_guid).bytes_le, uuid.UUID(args.esp_guid).bytes_le,
                           "ESP_GUID", f"{args.src_esp_guid} -> {args.esp_guid}")
    c_win  = replace_bytes(raw, uuid.UUID(args.src_win_guid).bytes_le, uuid.UUID(args.win_guid).bytes_le,
                           "WIN_GUID", f"{args.src_win_guid} -> {args.win_guid}")

    if args.hive_type == "bcd":
        if c_disk < 1 or c_esp < 1 or c_win < 1:
            print(f"[ОШИБКА] Неожиданное количество найденных GUID в BCD (disk={c_disk}, esp={c_esp}, win={c_win}); прерывание.", file=sys.stderr)
            return 1
        print("[patch_bcd] Локаль загрузчика: ru-RU")
    else:
        if c_win < 1:
            print(f"[ОШИБКА] В кусте SYSTEM ожидалось хотя бы 1 вхождение WIN_GUID (получено win={c_win}); прерывание.", file=sys.stderr)
            return 1

    new_csum = regf_checksum(bytes(raw[:512]))
    struct.pack_into("<I", raw, 508, new_csum)

    tmp_path = args.bcd_path + ".tmp"
    with open(tmp_path, "wb") as f:
        f.write(raw)
    shutil.move(tmp_path, args.bcd_path)
    print(f"[patch_bcd] Файл {args.bcd_path} успешно записан (контрольная сумма regf=0x{new_csum:08X}).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
