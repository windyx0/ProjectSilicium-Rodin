#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SERIAL="${ADB_SERIAL:-}"
WIN_SIZE_GIB=80
SKIP_PARTITION=0
WIN_DEV=""
ESP_DEV=""
FLASH_SLOT="b"   # b | none
LOCALE="ru-RU"   # Только ru-RU
VERIFY_SUMS=1
DRY_RUN=0
PORT_WIN=19881
PORT_ESP=19882

usage() {
    cat <<EOF
Использование: $0 [ПАРАМЕТРЫ]
Устанавливает снятый образ Windows 11 ARM64 + Project Silicium UEFI на POCO X7 Pro (rodin) из Arch Linux.

Параметры:
  --serial <serial|ip:port>  Серийный номер ADB (необязательно, если подключено ровно 1 устройство)
  --win-size <GiB>           Размер раздела Windows при создании новых разделов (по умолчанию: 80)
  --skip-partition           Пропустить resize.f2fs + sgdisk; использовать существующие разделы 'esp' и 'win'
  --win-dev </dev/sdX>       Записать Windows WIM напрямую на блочное устройство USB Mass Storage (TWRP UMS)
  --esp-dev </dev/sdY>       Записать пропатченный ESP напрямую на блочное устройство (вместе с --win-dev)
  --flash-slot <b|none>      Прошить boot_b_uefi.img в boot_b (по умолчанию: b; boot_a НИКОГДА не изменяется)
  --locale <ru-RU>           Локаль диспетчера загрузки в BCD (только ru-RU, по умолчанию: ru-RU)
  --no-verify                Пропустить проверку SHA256SUMS.txt перед установкой
  --dry-run                  Показать планируемые действия без записи на телефон
  --help, -h                 Показать эту справку

Необходимые пакеты Arch Linux:
  sudo pacman -S android-tools wimlib ntfs-3g dosfstools mtools gptfdisk python gzip tar gcc
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --serial|-s) SERIAL="$2"; shift 2 ;;
        --win-size) WIN_SIZE_GIB="$2"; shift 2 ;;
        --skip-partition) SKIP_PARTITION=1; shift ;;
        --win-dev) WIN_DEV="$2"; shift 2 ;;
        --esp-dev) ESP_DEV="$2"; shift 2 ;;
        --flash-slot) FLASH_SLOT="$2"; shift 2 ;;
        --locale) LOCALE="$2"; shift 2 ;;
        --no-verify) VERIFY_SUMS=0; shift ;;
        --dry-run) DRY_RUN=1; shift ;;
        --help|-h) usage; exit 0 ;;
        *) echo "[ОШИБКА] Неизвестный параметр: $1" >&2; usage; exit 1 ;;
    esac
done

if [[ "$LOCALE" != "ru-RU" ]]; then
    echo "[ОШИБКА] Поддерживается только русская локаль (ru-RU), получено: '$LOCALE'." >&2
    exit 1
fi

echo "============================================================================"
echo "  Project Silicium — Установщик Windows 11 ARM64 для POCO X7 Pro (rodin)"
echo "  под Arch Linux (локаль: ru-RU)"
echo "============================================================================"

MISSING=()
for cmd in adb fastboot wimapply wimverify mkfs.ntfs ntfscat ntfscp mkfs.vfat mcopy mdir mmd sgdisk python3 gzip tar gcc sha256sum; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        MISSING+=("$cmd")
    fi
done
if [[ ${#MISSING[@]} -gt 0 ]]; then
    echo "[ОШИБКА] Отсутствуют утилиты: ${MISSING[*]}" >&2
    echo "Установите их в Arch Linux командой:" >&2
    echo "  sudo pacman -S android-tools wimlib ntfs-3g dosfstools mtools gptfdisk python gzip tar gcc" >&2
    exit 1
fi

if [[ "$FLASH_SLOT" != "b" && "$FLASH_SLOT" != "none" ]]; then
    echo "[ОШИБКА] Параметр --flash-slot должен быть 'b' или 'none' (получено '$FLASH_SLOT')." >&2
    exit 1
fi

for req in "$SCRIPT_DIR/win11_rodin.wim" "$SCRIPT_DIR/esp_files.tar.gz" "$SCRIPT_DIR/boot_b_uefi.img" \
           "$SCRIPT_DIR/patch_bcd.py" "$SCRIPT_DIR/src/sparse_tool.c" "$SCRIPT_DIR/bin/sparse_tool_arm64"; do
    if [[ ! -f "$req" ]]; then
        echo "[ОШИБКА] Отсутствует обязательный файл комплекта: $req" >&2
        exit 1
    fi
done

if [[ "$VERIFY_SUMS" -eq 1 && -f "$SCRIPT_DIR/SHA256SUMS.txt" ]]; then
    echo "[*] Проверка контрольных сумм SHA256SUMS.txt..."
    (cd "$SCRIPT_DIR" && sha256sum -c SHA256SUMS.txt)
    echo "[*] Проверка внутренних хешей WIM..."
    wimverify "$SCRIPT_DIR/win11_rodin.wim"
fi

if [[ -z "$SERIAL" ]]; then
    mapfile -t devs < <(adb devices | awk 'NR>1 && $2=="device"{print $1}')
    if [[ ${#devs[@]} -eq 0 ]]; then
        echo "[ОШИБКА] Устройство ADB не найдено. Подключите телефон по USB (Recovery/Android) или передайте --serial." >&2
        exit 1
    elif [[ ${#devs[@]} -gt 1 ]]; then
        echo "[ОШИБКА] Найдено несколько устройств ADB: ${devs[*]}. Укажите --serial." >&2
        exit 1
    fi
    SERIAL="${devs[0]}"
fi

DEV_NAME="$(adb -s "$SERIAL" shell getprop ro.product.device </dev/null | tr -d '\r\n')"
if [[ "$DEV_NAME" != "rodin" ]]; then
    echo "[ОШИБКА] АВАРИЙНАЯ ОСТАНОВКА: подключено устройство '$DEV_NAME', ожидалось 'rodin' (POCO X7 Pro)!" >&2
    exit 1
fi

UID_VAL="$(adb -s "$SERIAL" shell "id -u" </dev/null | tr -d '\r\n' || true)"
if [[ "$UID_VAL" == "0" ]]; then
    ROOT_MODE="direct"
elif [[ "$(adb -s "$SERIAL" shell "su -c 'id -u'" </dev/null 2>/dev/null | tr -d '\r\n')" == "0" ]]; then
    ROOT_MODE="su"
else
    echo "[ОШИБКА] Требуется root-доступ на устройстве $SERIAL (используйте TWRP/OrangeFox Recovery или Android с root)." >&2
    exit 1
fi
echo "[OK] Устройство проверено: device=rodin serial=$SERIAL root=$ROOT_MODE"

run_root() {
    local cmd="$1"
    if [[ "$ROOT_MODE" == "direct" ]]; then
        printf '%s\n' "$cmd" | adb -s "$SERIAL" shell sh
    else
        printf '%s\n' "$cmd" | adb -s "$SERIAL" shell su
    fi
}

exec_root() {
    local cmd="$1"
    if [[ "$ROOT_MODE" == "direct" ]]; then
        adb -s "$SERIAL" exec-out "sh -c '$cmd'" </dev/null
    else
        adb -s "$SERIAL" exec-out "su -c '$cmd'" </dev/null
    fi
}

SAFE_SER="${SERIAL//[:\/]/_}"
STAMP="$(date +%Y%m%d_%H%M%S)"
BACKUP_DIR="$SCRIPT_DIR/backups/${SAFE_SER}_${STAMP}"
WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/rodin_install.XXXXXX")"
HOST_SPARSE="$WORK_DIR/sparse_tool_host"

cleanup() {
    adb -s "$SERIAL" forward --remove "tcp:$PORT_WIN" >/dev/null 2>&1 || true
    adb -s "$SERIAL" forward --remove "tcp:$PORT_ESP" >/dev/null 2>&1 || true
    run_root "rm -f /data/local/tmp/sparse_tool_arm64 /data/local/tmp/boot_b_uefi.img" >/dev/null 2>&1 || true
    rm -rf "$WORK_DIR"
}
trap cleanup EXIT

gcc -O2 -Wall -Wextra -Werror "$SCRIPT_DIR/src/sparse_tool.c" -o "$HOST_SPARSE"

stream_to_phone_blockdev() {
    local src_img="$1"
    local target_dev="$2"
    local port="$3"

    adb -s "$SERIAL" push "$SCRIPT_DIR/bin/sparse_tool_arm64" /data/local/tmp/sparse_tool_arm64 </dev/null >/dev/null
    run_root "chmod 755 /data/local/tmp/sparse_tool_arm64"

    adb -s "$SERIAL" forward --remove "tcp:$port" >/dev/null 2>&1 || true
    adb -s "$SERIAL" forward "tcp:$port" "tcp:$port" </dev/null >/dev/null

    run_root "rm -f /data/local/tmp/restore_${port}.log; /data/local/tmp/sparse_tool_arm64 restore-tcp $port $target_dev >/data/local/tmp/restore_${port}.log 2>&1" </dev/null &
    local srv_pid=$!
    sleep 1

    set +e
    "$HOST_SPARSE" dump "$src_img" | python3 -c "
import socket, sys, time
port = int(sys.argv[1])
s = None
for _ in range(20):
    try:
        s = socket.create_connection(('127.0.0.1', port), timeout=60)
        break
    except OSError:
        time.sleep(0.25)
if s is None:
    print(f'[ОШИБКА] Не удалось подключиться к restore-tcp на телефоне (порт {port})', file=sys.stderr)
    sys.exit(1)
src = sys.stdin.buffer
while True:
    chunk = src.read(1048576)
    if not chunk:
        break
    s.sendall(chunk)
s.shutdown(socket.SHUT_WR)
ack = s.recv(64)
s.close()
if not ack.startswith(b'OK'):
    print(f'[ОШИБКА] restore-tcp не подтвердил OK (получено {ack!r})', file=sys.stderr)
    sys.exit(1)
" "$port"
    local py_rc=$?
    wait "$srv_pid"
    local srv_rc=$?
    set -e

    local log_out
    log_out="$(run_root "cat /data/local/tmp/restore_${port}.log 2>/dev/null; rm -f /data/local/tmp/restore_${port}.log" || true)"
    if [[ -n "$log_out" ]]; then
        printf '%s\n' "$log_out"
    fi
    adb -s "$SERIAL" forward --remove "tcp:$port" >/dev/null 2>&1 || true

    if [[ "$py_rc" -ne 0 || "$srv_rc" -ne 0 ]]; then
        if printf '%s' "$log_out" | grep -q "Operation not permitted"; then
            echo "[ПОДСКАЗКА] Текущее ядро Android заблокировало прямую запись в блочное устройство (например, Baseband Guard / LSM). Перезагрузитесь в TWRP/OrangeFox Recovery и повторите запуск с --skip-partition, либо прошейте образы через FastbootD." >&2
        fi
        return 1
    fi
}

patch_win_system_hive() {
    local target_ntfs="$1"
    local sys_hive="$WORK_DIR/SYSTEM"
    echo "[*] Обновление GUID в кусте Windows SYSTEM\\MountedDevices под целевое устройство..."
    ntfscat "$target_ntfs" /Windows/System32/config/SYSTEM > "$sys_hive"
    python3 "$SCRIPT_DIR/patch_bcd.py" "$sys_hive" --hive-type system \
        --disk-guid "$DISK_GUID" --esp-guid "$ESP_GUID" --win-guid "$WIN_GUID"
    ntfscp "$target_ntfs" "$sys_hive" /Windows/System32/config/SYSTEM
    rm -f "$sys_hive"
}

echo ""
echo "=== [1/5] Резервное копирование GPT, boot_a, boot_b, misc ==="
if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "[ПРОБНЫЙ ЗАПУСК] Сохранение резервных копий GPT/boot_a/boot_b/misc в $BACKUP_DIR"
else
    mkdir -p "$BACKUP_DIR"
    exec_root "sgdisk --backup=/data/local/tmp/gpt_bak.bin /dev/block/sdc >/dev/null 2>&1 && cat /data/local/tmp/gpt_bak.bin && rm -f /data/local/tmp/gpt_bak.bin" > "$BACKUP_DIR/gpt_backup.bin"
    exec_root "cat /dev/block/by-name/boot_a" > "$BACKUP_DIR/boot_a.img"
    exec_root "cat /dev/block/by-name/boot_b" > "$BACKUP_DIR/boot_b.img"
    exec_root "cat /dev/block/by-name/misc" > "$BACKUP_DIR/misc.img"
    (cd "$BACKUP_DIR" && sha256sum gpt_backup.bin boot_a.img boot_b.img misc.img > SHA256SUMS.txt)
    echo "[OK] Резервные копии сохранены в $BACKUP_DIR"
fi

echo ""
echo "=== [2/5] Проверка таблицы разделов UFS (/dev/block/sdc) ==="
HAS_ESP="$(run_root 'test -e /dev/block/by-name/esp && echo 1 || echo 0' | tr -d '\r\n')"
HAS_WIN="$(run_root 'test -e /dev/block/by-name/win && echo 1 || echo 0' | tr -d '\r\n')"

if [[ "$SKIP_PARTITION" -eq 1 ]]; then
    if [[ "$HAS_ESP" != "1" || "$HAS_WIN" != "1" ]]; then
        echo "[ОШИБКА] Указан --skip-partition, но разделы /dev/block/by-name/esp или win отсутствуют!" >&2
        exit 1
    fi
    echo "[OK] Используются существующие разделы 'esp' и 'win' (--skip-partition)."
elif [[ -n "$WIN_DEV" ]]; then
    echo "[OK] Режим прямой записи на блочное устройство (--win-dev $WIN_DEV); изменение GPT телефона пропущено."
else
    SLOT_OUT="$(run_root '
S94_OCC=0; S94_NAME=""
S95_OCC=0; S95_NAME=""
P94=$(sgdisk --info=94 /dev/block/sdc 2>/dev/null || true)
if printf "%s\n" "$P94" | grep -q "Partition GUID code:"; then
    S94_OCC=1
    S94_NAME=$(printf "%s\n" "$P94" | sed -n "s/^Partition name: *//p" | tr -d "'\''")
elif [ -e /dev/block/sdc94 ]; then
    S94_OCC=1
    S94_NAME="block-node-present"
fi
P95=$(sgdisk --info=95 /dev/block/sdc 2>/dev/null || true)
if printf "%s\n" "$P95" | grep -q "Partition GUID code:"; then
    S95_OCC=1
    S95_NAME=$(printf "%s\n" "$P95" | sed -n "s/^Partition name: *//p" | tr -d "'\''")
elif [ -e /dev/block/sdc95 ]; then
    S95_OCC=1
    S95_NAME="block-node-present"
fi
printf "%s\n%s\n%s\n%s\n" "$S94_OCC" "$S94_NAME" "$S95_OCC" "$S95_NAME"
' | tr -d '\r')"
    mapfile -t SLOT_LINES <<< "$SLOT_OUT"
    S94_OCC="${SLOT_LINES[0]:-}"
    S94_NAME="${SLOT_LINES[1]:-}"
    S95_OCC="${SLOT_LINES[2]:-}"
    S95_NAME="${SLOT_LINES[3]:-}"

    if [[ "$S94_OCC" != "0" && "$S94_OCC" != "1" ]] || [[ "$S95_OCC" != "0" && "$S95_OCC" != "1" ]]; then
        echo "[ОШИБКА] Не удалось проверить, свободны ли разделы /dev/block/sdc94 и /dev/block/sdc95. Прерывание." >&2
        exit 1
    fi

    if [[ "$S94_OCC" == "1" || "$S95_OCC" == "1" ]]; then
        echo "[ОШИБКА] Слоты разделов sdc94 и/или sdc95 ЗАНЯТЫ! Прерывание." >&2
        if [[ "$S94_OCC" == "1" ]]; then
            echo "  - /dev/block/sdc94 занят (имя: '${S94_NAME:-unknown}')" >&2
        fi
        if [[ "$S95_OCC" == "1" ]]; then
            echo "  - /dev/block/sdc95 занят (имя: '${S95_NAME:-unknown}')" >&2
        fi
        echo "Сначала удалите эти разделы перед запуском установщика, например:" >&2
        echo "  sgdisk --delete=94 --delete=95 /dev/block/sdc" >&2
        echo "Или, если хотите переустановить систему на существующие разделы 'esp' и 'win', запустите с --skip-partition." >&2
        exit 1
    fi

    if [[ "$HAS_ESP" == "1" || "$HAS_WIN" == "1" ]]; then
        echo "[ОШИБКА] Раздел 'esp' или 'win' уже существует под другим номером! Удалите их или укажите --skip-partition. Прерывание." >&2
        exit 1
    fi
    echo "[OK] Слоты разделов sdc94 и sdc95 свободны."

    DATA_MOUNTED="$(run_root "mount | grep -E ' /data[[:space:]]' >/dev/null && echo 1 || echo 0" | tr -d '\r\n')"
    if [[ "$DATA_MOUNTED" == "1" ]]; then
        echo "[ОШИБКА] Раздел /data (userdata) сейчас примонтирован! Безопасное сжатие активного раздела F2FS невозможно." >&2
        echo "Перезагрузите телефон в TWRP / OrangeFox Recovery, размонтируйте /data и повторите запуск скрипта." >&2
        exit 1
    fi

    PART_INFO="$(run_root '
SEC_SZ=$(cat /sys/block/sdc/queue/logical_block_size)
P92=$(sgdisk --info=92 /dev/block/sdc 2>/dev/null)
P93=$(sgdisk --info=93 /dev/block/sdc 2>/dev/null)
echo "SEC_SZ=$SEC_SZ"
echo "$P92" | awk "/First sector:/{print \"U_START=\"\$3} /Last sector:/{print \"U_END=\"\$3} /Partition unique GUID:/{print \"U_GUID=\"\$4} /Partition name:/{print \"U_NAME=\"\$3}"
echo "$P93" | awk "/First sector:/{print \"F_START=\"\$3} /Partition name:/{print \"F_NAME=\"\$3}"
' | tr -d "\r'")"
    eval "$PART_INFO"

    if [[ "${SEC_SZ:-0}" != "4096" || "${U_NAME:-}" != "userdata" || "${F_NAME:-}" != "flashinfo" ]]; then
        echo "[ОШИБКА] Неожиданная разметка разделов на /dev/block/sdc ($PART_INFO)" >&2
        exit 1
    fi

    CUR_U_SECS=$(( U_END - U_START + 1 ))
    ESP_SECS=$(( (1024 * 1024 * 1024) / 4096 ))
    WIN_SECS=$(( (WIN_SIZE_GIB * 1024 * 1024 * 1024) / 4096 ))
    MAX_END=$(( F_START - 1 ))
    WIN_START=$(( (F_START - WIN_SECS) & ~7 ))
    ESP_START=$(( (WIN_START - ESP_SECS) & ~7 ))
    NEW_U_END=$(( ESP_START - 1 ))
    NEW_U_SECS=$(( NEW_U_END - U_START + 1 ))

    if (( NEW_U_SECS < 16777216 )); then # Минимум 64 GiB для userdata
        echo "[ОШИБКА] Указанный --win-size ${WIN_SIZE_GIB} GiB оставляет слишком мало места для userdata (< 64 GiB)!" >&2
        exit 1
    fi

    if (( NEW_U_SECS < CUR_U_SECS )); then
        UDATA_ACTION="shrink"
    elif (( NEW_U_SECS == CUR_U_SECS )); then
        UDATA_ACTION="keep"
    else
        UDATA_ACTION="expand"
    fi

    echo "Планируемая разметка /dev/block/sdc (секторы по 4096 Б):"
    echo "  92 userdata  : $U_START .. $NEW_U_END ($(( NEW_U_SECS * 4096 / 1024 / 1024 / 1024 )) GiB, действие=$UDATA_ACTION, GUID=$U_GUID)"
    echo "  94 esp       : $ESP_START .. $((WIN_START - 1)) (1024 MiB, EF00)"
    echo "  95 win       : $WIN_START .. $MAX_END (${WIN_SIZE_GIB} GiB, 0700)"
    echo "  93 flashinfo : без изменений ($F_START)"

    if [[ "$DRY_RUN" -eq 1 ]]; then
        echo "[ПРОБНЫЙ ЗАПУСК] Обновление GPT (действие с userdata=$UDATA_ACTION, новые sdc94 esp + sdc95 win) через fsck.f2fs/resize.f2fs/sgdisk."
    else
        read -r -p "Введите YES для применения изменений userdata ($UDATA_ACTION) и создания разделов esp+win: " confirm
        if [[ "$confirm" != "YES" ]]; then
            echo "Отменено пользователем."
            exit 1
        fi
        if [[ "$UDATA_ACTION" == "shrink" ]]; then
            run_root "
set -e
fsck.f2fs -f /dev/block/sdc92
resize.f2fs -t $NEW_U_SECS /dev/block/sdc92
fsck.f2fs -f /dev/block/sdc92
sgdisk --resize-table=128 /dev/block/sdc
sgdisk --delete=92 /dev/block/sdc
sgdisk --new=92:$U_START:$NEW_U_END --typecode=92:0700 --change-name=92:userdata --partition-guid=92:$U_GUID /dev/block/sdc
sgdisk --new=94:$ESP_START:$((WIN_START - 1)) --typecode=94:EF00 --change-name=94:esp /dev/block/sdc
sgdisk --new=95:$WIN_START:$MAX_END --typecode=95:0700 --change-name=95:win /dev/block/sdc
partprobe /dev/block/sdc 2>/dev/null || blockdev --rereadpt /dev/block/sdc 2>/dev/null || true
sleep 2
"
        elif [[ "$UDATA_ACTION" == "keep" ]]; then
            run_root "
set -e
sgdisk --resize-table=128 /dev/block/sdc
sgdisk --new=94:$ESP_START:$((WIN_START - 1)) --typecode=94:EF00 --change-name=94:esp /dev/block/sdc
sgdisk --new=95:$WIN_START:$MAX_END --typecode=95:0700 --change-name=95:win /dev/block/sdc
partprobe /dev/block/sdc 2>/dev/null || blockdev --rereadpt /dev/block/sdc 2>/dev/null || true
sleep 2
"
        else
            run_root "
set -e
sgdisk --resize-table=128 /dev/block/sdc
sgdisk --delete=92 /dev/block/sdc
sgdisk --new=92:$U_START:$NEW_U_END --typecode=92:0700 --change-name=92:userdata --partition-guid=92:$U_GUID /dev/block/sdc
sgdisk --new=94:$ESP_START:$((WIN_START - 1)) --typecode=94:EF00 --change-name=94:esp /dev/block/sdc
sgdisk --new=95:$WIN_START:$MAX_END --typecode=95:0700 --change-name=95:win /dev/block/sdc
partprobe /dev/block/sdc 2>/dev/null || blockdev --rereadpt /dev/block/sdc 2>/dev/null || true
sleep 2
fsck.f2fs -f /dev/block/sdc92
resize.f2fs -t $NEW_U_SECS /dev/block/sdc92
fsck.f2fs -f /dev/block/sdc92
"
        fi
        echo "[OK] Таблица разделов обновлена."
    fi
fi

echo ""
echo "=== [3/5] Развертывание Windows 11 ARM64 (win11_rodin.wim) ==="
if [[ "$DRY_RUN" -eq 1 ]] && [[ "$HAS_ESP" != "1" || "$HAS_WIN" != "1" ]]; then
    SEC_SZ="${SEC_SZ:-4096}"
    DISK_GUID="<target-disk-guid>"
    ESP_GUID="<new-esp-guid>"
    WIN_GUID="<new-win-guid>"
    ESP_START_SEC="${ESP_START:-0}"
    WIN_START_SEC="${WIN_START:-0}"
    ESP_BYTES=$((1024 * 1024 * 1024))
    WIN_BYTES=$((WIN_SIZE_GIB * 1024 * 1024 * 1024))
else
    TARGET_ENV="$(run_root '
SEC_SZ=$(cat /sys/block/sdc/queue/logical_block_size)
DISK_GUID=$(sgdisk --print /dev/block/sdc 2>/dev/null | awk "/Disk identifier \(GUID\):/{print \$4}")
P_ESP=$(readlink -f /dev/block/by-name/esp | sed "s/.*sdc//")
P_WIN=$(readlink -f /dev/block/by-name/win | sed "s/.*sdc//")
ESP_GUID=$(sgdisk --info=$P_ESP /dev/block/sdc 2>/dev/null | awk "/Partition unique GUID:/{print \$4}")
ESP_START_SEC=$(sgdisk --info=$P_ESP /dev/block/sdc 2>/dev/null | awk "/First sector:/{print \$3}")
ESP_BYTES=$(blockdev --getsize64 /dev/block/by-name/esp)
WIN_GUID=$(sgdisk --info=$P_WIN /dev/block/sdc 2>/dev/null | awk "/Partition unique GUID:/{print \$4}")
WIN_START_SEC=$(sgdisk --info=$P_WIN /dev/block/sdc 2>/dev/null | awk "/First sector:/{print \$3}")
WIN_BYTES=$(blockdev --getsize64 /dev/block/by-name/win)
echo "SEC_SZ=$SEC_SZ"
echo "DISK_GUID=$DISK_GUID"
echo "ESP_GUID=$ESP_GUID"
echo "ESP_START_SEC=$ESP_START_SEC"
echo "ESP_BYTES=$ESP_BYTES"
echo "WIN_GUID=$WIN_GUID"
echo "WIN_START_SEC=$WIN_START_SEC"
echo "WIN_BYTES=$WIN_BYTES"
' | tr -d '\r')"
    eval "$TARGET_ENV"
    for var_name in SEC_SZ DISK_GUID ESP_GUID ESP_START_SEC ESP_BYTES WIN_GUID WIN_START_SEC WIN_BYTES; do
        if [[ -z "${!var_name:-}" ]]; then
            echo "[ОШИБКА] Не удалось прочитать параметр '$var_name' целевого устройства /dev/block/sdc!" >&2
            exit 1
        fi
    done

    if [[ "${DISK_GUID,,}" == "00000000-0000-0000-0000-000000000000" ]]; then
        NEW_DISK_GUID="$(python3 -c 'import uuid; print(str(uuid.uuid4()).upper())')"
        echo "[ПРЕДУПРЕЖДЕНИЕ] У целевого /dev/block/sdc нулевой GPT Disk GUID (00000000-0000-0000-0000-000000000000)."
        echo "[*] Windows winload.efi завершается ошибкой 0xC000000E (STATUS_NO_SUCH_DEVICE) при нулевом Disk GUID."
        if [[ "$DRY_RUN" -eq 1 ]]; then
            echo "[ПРОБНЫЙ ЗАПУСК] Установка ненулевого Disk GUID=$NEW_DISK_GUID в заголовке GPT через sgdisk --disk-guid=$NEW_DISK_GUID /dev/block/sdc (GUID разделов не меняются)."
            DISK_GUID="$NEW_DISK_GUID"
        else
            echo "[*] Назначение ненулевого Disk GUID=$NEW_DISK_GUID в заголовке GPT (GUID разделов НЕ изменяются)..."
            run_root "sgdisk --disk-guid=$NEW_DISK_GUID /dev/block/sdc"
            DISK_GUID="$(run_root 'sgdisk --print /dev/block/sdc 2>/dev/null | awk "/Disk identifier \(GUID\):/{print \$4}"' | tr -d '\r\n')"
            if [[ -z "$DISK_GUID" || "${DISK_GUID,,}" == "00000000-0000-0000-0000-000000000000" ]]; then
                echo "[ОШИБКА] Не удалось записать ненулевой GPT Disk GUID на /dev/block/sdc! Запустите из TWRP/OrangeFox Recovery, если ядро Android блокирует запись в GPT." >&2
                exit 1
            fi
            echo "[OK] Disk GUID в заголовке GPT обновлен: $DISK_GUID."
        fi
    fi
fi
echo "[*] Геометрия целевого устройства: SEC_SZ=${SEC_SZ}Б ESP_START=${ESP_START_SEC} WIN_START=${WIN_START_SEC}"
echo "[*] Целевые GUID: DISK=$DISK_GUID ESP=$ESP_GUID WIN=$WIN_GUID"

if [[ -n "$WIN_DEV" ]]; then
    if [[ "$DRY_RUN" -eq 1 ]]; then
        echo "[ПРОБНЫЙ ЗАПУСК] Форматирование $WIN_DEV (NTFS, сектор ${SEC_SZ}Б, start=$WIN_START_SEC), запуск wimapply и обновление куста SYSTEM"
    else
        mkfs.ntfs -F -f -L Windows -s "$SEC_SZ" -c 4096 -p "$WIN_START_SEC" -H 255 -S 63 "$WIN_DEV"
        wimapply "$SCRIPT_DIR/win11_rodin.wim" 1 "$WIN_DEV"
        patch_win_system_hive "$WIN_DEV"
        sync
        echo "[OK] Windows 11 развернута напрямую на $WIN_DEV (4Kn NTFS + обновленный куст SYSTEM)"
    fi
else
    echo "[*] Размер целевого раздела 'win': $WIN_BYTES байт ($(( WIN_BYTES / 1024 / 1024 / 1024 )) GiB)"
    if [[ "$DRY_RUN" -eq 1 ]]; then
        echo "[ПРОБНЫЙ ЗАПУСК] Создание разреженного образа 4Kn NTFS ($WIN_BYTES Б, -s $SEC_SZ -p $WIN_START_SEC), wimapply, обновление куста SYSTEM и restore-tcp в /dev/block/by-name/win"
    else
        WIN_IMG="$WORK_DIR/win_deploy.raw"
        truncate -s "$WIN_BYTES" "$WIN_IMG"
        mkfs.ntfs -F -f -L Windows -s "$SEC_SZ" -c 4096 -p "$WIN_START_SEC" -H 255 -S 63 -q "$WIN_IMG"
        echo "[*] Применение WIM локально на Arch Linux..."
        wimapply "$SCRIPT_DIR/win11_rodin.wim" 1 "$WIN_IMG"
        patch_win_system_hive "$WIN_IMG"
        echo "[*] Потоковая передача разреженного образа NTFS в /dev/block/by-name/win..."
        stream_to_phone_blockdev "$WIN_IMG" "/dev/block/by-name/win" "$PORT_WIN"
        rm -f "$WIN_IMG"

        exec_root 'dd if=/dev/block/by-name/win bs=4096 count=1 2>/dev/null' | python3 -c "
import struct, sys
exp_bps = int(sys.argv[1])
exp_hid = int(sys.argv[2])
b = sys.stdin.buffer.read(512)
if len(b) < 512:
    print(f'[ОШИБКА] Короткое чтение загрузочного сектора NTFS ({len(b)} байт)', file=sys.stderr)
    sys.exit(1)
oem = b[3:11]
bps = struct.unpack_from('<H', b, 0x0B)[0]
hid = struct.unpack_from('<I', b, 0x1C)[0]
if oem != b'NTFS    ' or bps != exp_bps or hid != exp_hid:
    print(f'[ОШИБКА] Проверка NTFS BPB не пройдена: oem={oem!r} bps={bps} (ожидалось {exp_bps}) hid={hid} (ожидалось {exp_hid})', file=sys.stderr)
    sys.exit(1)
print(f'[OK] Загрузочный сектор NTFS проверен на устройстве (bps={bps}, hidden={hid}).')
" "$SEC_SZ" "$WIN_START_SEC"
    fi
fi

echo ""
echo "=== [4/5] Обновление GUID в BCD и развертывание ESP ==="
if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "[ПРОБНЫЙ ЗАПУСК] Распаковка esp_files.tar.gz, обновление BCD (локаль $LOCALE), добавление stock_boot.img, форматирование FAT32 (-S $SEC_SZ -s 1 -h $ESP_START_SEC) и запись ESP"
else
    ESP_STAGE="$WORK_DIR/esp_stage"
    mkdir -p "$ESP_STAGE"
    tar -xzf "$SCRIPT_DIR/esp_files.tar.gz" -C "$ESP_STAGE"
    cp -f "$BACKUP_DIR/boot_a.img" "$ESP_STAGE/stock_boot.img"
    python3 "$SCRIPT_DIR/patch_bcd.py" "$ESP_STAGE/EFI/Microsoft/Boot/BCD" \
        --disk-guid "$DISK_GUID" --esp-guid "$ESP_GUID" --win-guid "$WIN_GUID" --locale "$LOCALE"
    if [[ -f "$ESP_STAGE/EFI/Microsoft/Recovery/BCD" ]]; then
        python3 "$SCRIPT_DIR/patch_bcd.py" "$ESP_STAGE/EFI/Microsoft/Recovery/BCD" \
            --disk-guid "$DISK_GUID" --esp-guid "$ESP_GUID" --win-guid "$WIN_GUID" --locale "$LOCALE"
    fi

    ESP_IMG="$WORK_DIR/esp_deploy.img"
    truncate -s "$ESP_BYTES" "$ESP_IMG"
    if (( ESP_BYTES >= 272629760 )); then
        mkfs.vfat -F 32 -S "$SEC_SZ" -s 1 -h "$ESP_START_SEC" -n ESP "$ESP_IMG" >/dev/null
    else
        echo "[ПРЕДУПРЕЖДЕНИЕ] Размер ESP ($ESP_BYTES Б) < 260 MiB; форматирование FAT32 с размером сектора по умолчанию." >&2
        mkfs.vfat -F 32 -h "$ESP_START_SEC" -n ESP "$ESP_IMG" >/dev/null
    fi
    MTOOLS_SKIP_CHECK=1 mcopy -i "$ESP_IMG" -s -o "$ESP_STAGE"/* ::/
    MTOOLS_SKIP_CHECK=1 mdir -i "$ESP_IMG" ::/EFI/Microsoft/Boot/BCD >/dev/null

    if [[ -n "$ESP_DEV" ]]; then
        dd if="$ESP_IMG" of="$ESP_DEV" bs=4M conv=fsync status=progress
    else
        stream_to_phone_blockdev "$ESP_IMG" "/dev/block/by-name/esp" "$PORT_ESP"
    fi
    rm -f "$ESP_IMG"
    echo "[OK] Раздел ESP развернут с обновленными GUID в BCD (ru-RU) и stock_boot.img."
fi

echo ""
echo "=== [5/5] Прошивка UEFI (boot_b_uefi.img -> /dev/block/by-name/boot_b) ==="
if [[ "$FLASH_SLOT" == "none" ]]; then
    echo "[*] Прошивка UEFI в boot_b пропущена (--flash-slot none)."
elif [[ "$DRY_RUN" -eq 1 ]]; then
    echo "[ПРОБНЫЙ ЗАПУСК] Прошивка boot_b_uefi.img в /dev/block/by-name/boot_b и проверка SHA-256"
else
    UEFI_BYTES="$(stat -c %s "$SCRIPT_DIR/boot_b_uefi.img")"
    UEFI_SHA="$(sha256sum "$SCRIPT_DIR/boot_b_uefi.img" | awk '{print $1}')"
    adb -s "$SERIAL" push "$SCRIPT_DIR/boot_b_uefi.img" /data/local/tmp/boot_b_uefi.img </dev/null >/dev/null
    READBACK_SHA="$(run_root "
set -e
dd if=/data/local/tmp/boot_b_uefi.img of=/dev/block/by-name/boot_b bs=4096 conv=fsync
rm -f /data/local/tmp/boot_b_uefi.img
dd if=/dev/block/by-name/boot_b bs=4096 count=$((UEFI_BYTES / 4096)) 2>/dev/null | sha256sum | awk '{print \$1}'
" | tr -d '\r\n')"
    if [[ "$READBACK_SHA" != "$UEFI_SHA" ]]; then
        echo "[ОШИБКА] Несовпадение SHA-256 при обратной проверке boot_b! ожидалось=$UEFI_SHA получено=$READBACK_SHA" >&2
        exit 1
    fi
    echo "[OK] Раздел boot_b прошит и проверен ($READBACK_SHA). boot_a НЕ изменялся."
fi

echo ""
echo "============================================================================"
echo "  ГОТОВО! Windows 11 ARM64 (ru-RU) + Project Silicium UEFI установлены на rodin."
echo "============================================================================"
echo "  Телефон НЕ перезагружался автоматически."
echo "  Чтобы загрузить Windows 11 (слот B) прямо сейчас:"
echo "    - Из Android с root: adb -s $SERIAL shell \"su -c 'bootctl set-active-boot-slot 1 && reboot'\""
echo "    - Или из Fastboot:   fastboot set_active b && fastboot reboot"
echo "  Резервные копии исходных GPT/boot_a/boot_b/misc: $BACKUP_DIR"
