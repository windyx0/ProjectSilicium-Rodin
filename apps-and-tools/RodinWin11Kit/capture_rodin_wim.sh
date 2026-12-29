#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SERIAL="${ADB_SERIAL:-}"
OUT_DIR="${SCRIPT_DIR}"
TRANSPORT="adb" # adb | tcp | auto
WORK_DIR="${WORK_DIR:-/tmp}"
RAW_WIN="/tmp/rodin_win_cache.raw"
USE_RAW=""
PORT=19879

usage() {
    cat <<EOF
Использование: $0 [--serial <adb_serial_или_ip:port>] [--out <папка_вывода>] [--transport auto|tcp|adb] [--raw-file <путь>] [--use-raw <путь>]
Снимает с устройства POCO X7 Pro (rodin):
  1) boot_b_uefi.img      (/dev/block/by-name/boot_b, точный образ Android Boot v4 UEFI)
  2) esp_raw.img.gz       (сжатый посекторный образ /dev/block/by-name/esp)
  3) esp_files.tar.gz     (чистые файлы ESP без stock_boot.img, логов и старых копий BootManager)
  4) win11_rodin.wim      (LZX WIM через разреженный поток из /dev/block/by-name/win)
  5) SHA256SUMS.txt
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --serial|-s) SERIAL="$2"; shift 2 ;;
        --out|-o) OUT_DIR="$2"; shift 2 ;;
        --transport|-t) TRANSPORT="$2"; shift 2 ;;
        --raw-file) RAW_WIN="$2"; shift 2 ;;
        --use-raw) USE_RAW="$2"; RAW_WIN="$2"; shift 2 ;;
        --help|-h) usage; exit 0 ;;
        *) echo "[ОШИБКА] Неизвестный параметр: $1" >&2; usage; exit 1 ;;
    esac
done

detect_adb() {
    if [[ -n "${ADB_BIN:-}" ]]; then
        echo "$ADB_BIN"
    elif grep -qi microsoft /proc/version 2>/dev/null && [[ -x "/mnt/c/platform-tools/adb.exe" ]]; then
        echo "/mnt/c/platform-tools/adb.exe"
    elif command -v adb >/dev/null 2>&1; then
        command -v adb
    else
        echo "[ОШИБКА] Утилита adb не найдена!" >&2
        exit 1
    fi
}

ADB="$(detect_adb)"

adb_host_path() {
    if [[ "$ADB" == *.exe ]]; then
        wslpath -w "$1"
    else
        echo "$1"
    fi
}

for cmd in python3 gzip tar wimlib-imagex gcc; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        echo "[ОШИБКА] Отсутствует обязательная утилита на хосте: $cmd" >&2
        exit 1
    fi
done

if [[ -z "$USE_RAW" ]]; then
    if [[ ! -x "$SCRIPT_DIR/bin/sparse_tool_arm64" ]] && [[ ! -f "$SCRIPT_DIR/bin/sparse_tool_arm64" ]]; then
        echo "[ОШИБКА] Отсутствует файл $SCRIPT_DIR/bin/sparse_tool_arm64" >&2
        exit 1
    fi

    if [[ -z "$SERIAL" ]]; then
        mapfile -t devs < <("$ADB" devices | awk 'NR>1 && $2=="device"{print $1}')
        if [[ ${#devs[@]} -eq 0 ]]; then
            echo "[ОШИБКА] Устройство ADB не подключено. Передайте --serial <серийный_номер_или_ip:port>." >&2
            exit 1
        elif [[ ${#devs[@]} -gt 1 ]]; then
            echo "[ОШИБКА] Найдено несколько устройств ADB: ${devs[*]}. Укажите --serial." >&2
            exit 1
        fi
        SERIAL="${devs[0]}"
    fi

    echo "[*] Используется ADB: $ADB (цель: $SERIAL)"
    DEV_NAME="$("$ADB" -s "$SERIAL" shell getprop ro.product.device </dev/null | tr -d '\r\n')"
    if [[ "$DEV_NAME" != "rodin" ]]; then
        echo "[ОШИБКА] Аварийная остановка: ожидалось ro.product.device=rodin, получено '$DEV_NAME'" >&2
        exit 1
    fi

    UID_VAL="$("$ADB" -s "$SERIAL" shell "id -u" </dev/null | tr -d '\r\n' || true)"
    if [[ "$UID_VAL" == "0" ]]; then
        ROOT_MODE="direct"
    elif [[ "$("$ADB" -s "$SERIAL" shell "su -c 'id -u'" </dev/null 2>/dev/null | tr -d '\r\n')" == "0" ]]; then
        ROOT_MODE="su"
    else
        echo "[ОШИБКА] Требуется root-доступ на устройстве ($SERIAL)" >&2
        exit 1
    fi
    echo "[OK] Устройство проверено: device=rodin, root=$ROOT_MODE"
fi

run_root() {
    local cmd="$1"
    if [[ "$ROOT_MODE" == "direct" ]]; then
        printf '%s\n' "$cmd" | "$ADB" -s "$SERIAL" shell sh
    else
        printf '%s\n' "$cmd" | "$ADB" -s "$SERIAL" shell su
    fi
}

exec_root() {
    local cmd="$1"
    if [[ "$ROOT_MODE" == "direct" ]]; then
        "$ADB" -s "$SERIAL" exec-out "sh -c '$cmd'" </dev/null
    else
        "$ADB" -s "$SERIAL" exec-out "su -c '$cmd'" </dev/null
    fi
}

mkdir -p "$OUT_DIR"
HOST_SPARSE="/tmp/sparse_tool_host_$$"
EXCL_INI="/tmp/wim_exclude_$$.ini"
CAPTURE_OK=0
cleanup() {
    rm -f "$HOST_SPARSE" "$EXCL_INI"
    if [[ "$CAPTURE_OK" -ne 1 && -f "$RAW_WIN" && -z "$USE_RAW" ]]; then
        echo "[ИНФО] Распакованный NTFS-образ сохранен в $RAW_WIN для повтора с --use-raw." >&2
    fi
    if [[ -n "${SERIAL:-}" ]]; then
        run_root "umount /data/local/tmp/cap_esp 2>/dev/null || true; rm -f /data/local/tmp/sparse_tool_arm64" >/dev/null 2>&1 || true
    fi
}
trap cleanup EXIT

if [[ -z "$USE_RAW" ]]; then
gcc -O2 -Wall -Wextra -Werror "$SCRIPT_DIR/src/sparse_tool.c" -o "$HOST_SPARSE"

echo ""
echo "=== [1/4] Снятие образа загрузчика UEFI (boot_b -> boot_b_uefi.img) ==="
BOOT_INFO="$(run_root '
BDEV=$(readlink -f /dev/block/by-name/boot_b)
dd if="$BDEV" bs=4096 count=1 2>/dev/null | od -An -tx4 -N 16
' | tr '\r\n' '  ')"
UEFI_LEN="$(python3 - "$BOOT_INFO" << 'PYEOF'
import sys
toks = sys.argv[1].split()
words = [int(t, 16) for t in toks[:4]]
if len(words) < 4 or words[0] != 0x52444E41 or words[1] != 0x2144494F:
    sys.exit(2)
ksize = words[2]
print(4096 + ((ksize + 4095) // 4096) * 4096)
PYEOF
)"
echo "[*] Точный размер UEFI-образа boot_b: $UEFI_LEN байт"
exec_root "dd if=/dev/block/by-name/boot_b bs=4096 count=$((UEFI_LEN / 4096)) 2>/dev/null" > "$OUT_DIR/boot_b_uefi.img"
ACTUAL_BOOT_LEN="$(stat -c %s "$OUT_DIR/boot_b_uefi.img")"
if [[ "$ACTUAL_BOOT_LEN" != "$UEFI_LEN" ]]; then
    echo "[ОШИБКА] Несовпадение размера boot_b_uefi.img ($ACTUAL_BOOT_LEN != $UEFI_LEN)" >&2
    exit 1
fi
PHONE_BOOT_SHA="$(run_root "dd if=/dev/block/by-name/boot_b bs=4096 count=$((UEFI_LEN / 4096)) 2>/dev/null | sha256sum" | awk '{print $1}')"
HOST_BOOT_SHA="$(sha256sum "$OUT_DIR/boot_b_uefi.img" | awk '{print $1}')"
if [[ "$PHONE_BOOT_SHA" != "$HOST_BOOT_SHA" ]]; then
    echo "[ОШИБКА] Несовпадение SHA256 для boot_b! телефон=$PHONE_BOOT_SHA хост=$HOST_BOOT_SHA" >&2
    exit 1
fi
echo "[OK] boot_b_uefi.img проверен ($HOST_BOOT_SHA)"

echo ""
echo "=== [2/4] Снятие ESP (/dev/block/by-name/esp -> esp_files.tar.gz и esp_raw.img.gz) ==="
exec_root "dd if=/dev/block/by-name/esp bs=4M 2>/dev/null | gzip -1" > "$OUT_DIR/esp_raw.img.gz"
gzip -t "$OUT_DIR/esp_raw.img.gz"
run_root '
mkdir -p /data/local/tmp/cap_esp
umount /data/local/tmp/cap_esp 2>/dev/null || true
mount -t vfat -o ro /dev/block/by-name/esp /data/local/tmp/cap_esp
'
exec_root 'tar -C /data/local/tmp/cap_esp --exclude=stock_boot.img --exclude=*RECYCLE* --exclude="System Volume Information" --exclude=silicium_uefi.log --exclude=BootManager.efi.old --exclude=BootManager.efi.pre_ios27 --exclude=EFI/UniXNU -czf - . 2>/dev/null' > "$OUT_DIR/esp_files.tar.gz"
run_root 'umount /data/local/tmp/cap_esp'
tar -tzf "$OUT_DIR/esp_files.tar.gz" >/dev/null
echo "[OK] esp_files.tar.gz и esp_raw.img.gz проверены"

echo ""
echo "=== [3/4] Потоковая передача /dev/block/by-name/win через sparse_tool_arm64 ==="
WIN_BYTES="$(run_root 'blockdev --getsize64 /dev/block/by-name/win' | tr -d '\r\n')"
echo "[*] Размер раздела win на устройстве: $WIN_BYTES байт"

"$ADB" -s "$SERIAL" push "$(adb_host_path "$SCRIPT_DIR/bin/sparse_tool_arm64")" /data/local/tmp/sparse_tool_arm64 </dev/null >/dev/null
run_root 'chmod 755 /data/local/tmp/sparse_tool_arm64'

PHONE_IP="$(run_root "ip -4 addr show wlan0 2>/dev/null | awk '/inet /{print \$2}' | cut -d/ -f1" | tr -d '\r\n' || true)"
USE_TCP=0
if [[ "$TRANSPORT" == "tcp" ]] || [[ "$TRANSPORT" == "auto" ]]; then
    if [[ -n "$PHONE_IP" ]] && run_root "test -x /data/adb/ksu/bin/busybox" 2>/dev/null; then
        run_root "pkill -9 -f 'nc -l -p $PORT' 2>/dev/null || true; printf 'PONG\n' | /data/adb/ksu/bin/busybox nc -l -p $PORT" </dev/null >/dev/null 2>&1 &
        PROBE_PID=$!
        sleep 1
        if python3 -c "import socket; s=socket.create_connection(('$PHONE_IP',$PORT),2); d=s.recv(16); s.close(); assert b'PONG' in d" 2>/dev/null; then
            USE_TCP=1
        else
            kill "$PROBE_PID" 2>/dev/null || true
            run_root "pkill -9 -f 'nc -l -p $PORT' 2>/dev/null || true" >/dev/null 2>&1 || true
        fi
        wait $PROBE_PID 2>/dev/null || true
    fi
fi

if [[ "$USE_TCP" -eq 1 ]]; then
    echo "[*] Транспорт: прямой LAN TCP ($PHONE_IP:$PORT) с gzip -1 и разреженным фильтром"
    run_root "/data/local/tmp/sparse_tool_arm64 dump /dev/block/by-name/win | gzip -1 | /data/adb/ksu/bin/busybox nc -l -p $PORT" </dev/null &
    SERVER_PID=$!
    sleep 1
    python3 - <<PYEOF | gzip -d | "$HOST_SPARSE" unpack "$RAW_WIN"
import socket, sys
s = socket.create_connection(("$PHONE_IP", $PORT), timeout=30)
out = sys.stdout.buffer
while True:
    data = s.recv(1048576)
    if not data:
        break
    out.write(data)
out.flush()
s.close()
PYEOF
    wait $SERVER_PID
else
    echo "[*] Транспорт: ADB exec-out с gzip -1 и разреженным фильтром"
    exec_root '/data/local/tmp/sparse_tool_arm64 dump /dev/block/by-name/win 2>/data/local/tmp/sparse_dump.log | gzip -1 2>/dev/null' | gzip -d | "$HOST_SPARSE" unpack "$RAW_WIN"
    run_root 'cat /data/local/tmp/sparse_dump.log 2>/dev/null; rm -f /data/local/tmp/sparse_dump.log' || true
fi

RAW_SIZE="$(stat -c %s "$RAW_WIN")"
if [[ "$RAW_SIZE" != "$WIN_BYTES" ]]; then
    echo "[ОШИБКА] Несовпадение размера распакованного образа ($RAW_SIZE != $WIN_BYTES)" >&2
    exit 1
fi
NTFS_SIG="$(dd if="$RAW_WIN" bs=1 skip=3 count=8 2>/dev/null || true)"
if [[ "$NTFS_SIG" != "NTFS    " ]]; then
    echo "[ОШИБКА] Некорректная сигнатура NTFS в распакованном образе: '$NTFS_SIG'" >&2
    exit 1
fi
echo "[OK] Распакован корректный разреженный образ NTFS ($RAW_SIZE байт)"
else
    echo "[*] Повторное использование существующего NTFS-образа: $RAW_WIN"
    if [[ ! -f "$RAW_WIN" ]]; then
        echo "[ОШИБКА] Файл --use-raw не найден: $RAW_WIN" >&2
        exit 1
    fi
    NTFS_SIG="$(dd if="$RAW_WIN" bs=1 skip=3 count=8 2>/dev/null || true)"
    if [[ "$NTFS_SIG" != "NTFS    " ]]; then
        echo "[ОШИБКА] Некорректная сигнатура NTFS в $RAW_WIN: '$NTFS_SIG'" >&2
        exit 1
    fi
fi

echo ""
echo "=== [4/4] Создание WIM (LZX) без потерь и проверка целостности ==="
cat > "$EXCL_INI" << 'EOF'
[ExclusionList]
/pagefile.sys
/hiberfil.sys
/swapfile.sys
/$Recycle.Bin
/System Volume Information
/found.*
/DumpStack.log
/DumpStack.log.tmp
/ProgramData/Microsoft/Windows/WER
/ProgramData/Microsoft/Windows Defender/Support
/Windows/System32/LogFiles/WMI
/Windows/Minidump
/Windows/LiveKernelReports
/Windows/MEMORY.DMP
/Windows/Temp
/Windows/mt6899*.log
EOF

rm -f "$OUT_DIR/win11_rodin.wim"
wimlib-imagex capture "$RAW_WIN" "$OUT_DIR/win11_rodin.wim" "Windows 11 ARM64 POCO X7 Pro (rodin)" \
    --compress=LZX --check --config="$EXCL_INI"

echo "[*] Проверка целостности win11_rodin.wim..."
wimlib-imagex verify "$OUT_DIR/win11_rodin.wim"
wimlib-imagex info "$OUT_DIR/win11_rodin.wim"
CAPTURE_OK=1
if [[ -z "$USE_RAW" ]]; then
    rm -f "$RAW_WIN"
fi

echo ""
echo "=== Запись SHA256SUMS.txt ==="
(
    cd "$OUT_DIR"
    sha256sum boot_b_uefi.img esp_files.tar.gz esp_raw.img.gz win11_rodin.wim bin/sparse_tool_arm64 > SHA256SUMS.txt
)
cat "$OUT_DIR/SHA256SUMS.txt"
echo "[ГОТОВО] Снятие образа успешно завершено в $OUT_DIR"
