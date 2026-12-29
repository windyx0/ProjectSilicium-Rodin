# Windows 11 ARM64 + Project Silicium UEFI на POCO X7 Pro (`rodin`) — Руководство для Arch Linux

Этот комплект содержит полный рабочий образ **Windows 11 ARM64 (только русский язык — `ru-RU`)** в формате `WIM` с уже установленными и подписанными драйверами для POCO X7 Pro (`rodin`), а также файлы раздела **ESP (`BootManager.efi`, `bootmgfw.efi`, `BCD`)** и образ **UEFI (`boot_b_uefi.img`)**.

### Установленные подписанные драйверы в образе
- **Дисплей `mt6899disp.sys`** — управление яркостью, 120 Гц, 4 ориентации экрана.
- **Сенсорный экран `mt6899touch.sys`** — быстрый опрос (~245 Гц).
- **Wi-Fi `mt6899wifi.sys`** — поддержка сетей 2.4 и 5 ГГц.
- **Батарея и быстрая зарядка `mt6899batt.sys`** — поддержка Xiaomi UltraCharge PPS.
- **Датчики и автоповорот `mt6899sens.sys`** — работа с SensorHub (SCP).
- **Накопитель UFS `storufs.sys`** — системный драйвер хранилища и тестовый сертификат.

> **Безопасность:** Установщик проверяет, что подключено именно устройство **`POCO X7 Pro (rodin)`**. Слот **`boot_a`** (оригинальный Android) **никогда не изменяется**.

---

## 1. Необходимые пакеты в Arch Linux

Установите все зависимости одной командой:

```bash
sudo pacman -S android-tools wimlib ntfs-3g dosfstools mtools gptfdisk python gzip tar gcc
```

---

## 2. Содержимое комплекта (`RodinWin11Kit/`)

- **`win11_rodin.wim`** — образ Windows 11 ARM64 без потерь (сжатие `LZX`), локаль **`ru-RU`**.
- **`esp_files.tar.gz`** — чистые файлы раздела EFI (`BootManager.efi`, `bootmgfw.efi`, `BCD`, `startup.nsh`, шрифты MUI и локаль `ru-RU`).
- **`esp_raw.img.gz`** — сжатая посекторная резервная копия исходного раздела `esp`.
- **`boot_b_uefi.img`** — образ UEFI для слота `boot_b`.
- **`install_rodin_win11_arch.sh`** — автоматический скрипт установки для Arch Linux (на русском языке).
- **`patch_bcd.py`** — автоматически обновляет в `BCD` и `SYSTEM\MountedDevices` GUID диска и разделов *нового* устройства (локаль загрузчика — только `ru-RU`).
- **`src/sparse_tool.c` и `bin/sparse_tool_arm64`** — потоковая передача только ненулевых блоков через `adb forward` TCP (без создания временных файлов на телефоне).
- **`capture_rodin_wim.sh` / `capture_rodin_wim.ps1`** — скрипты для повторного снятия актуального `.wim` / `esp` / `boot_b` через Linux / Arch / WSL2.
- **`SHA256SUMS.txt`** — контрольные суммы SHA-256 для проверки целостности комплекта.

---

## 3. Язык системы и загрузчика

И сама **Windows 11 ARM64**, и меню загрузки (**`BCD`**) используют **только русский язык (`ru-RU`)**. Сторонние языковые пакеты удалены; параметр `--locale` принимает исключительно `ru-RU`.

---

## 4. Установка на новый POCO X7 Pro (`rodin`) из Arch Linux

Один раз выдайте права на выполнение:

```bash
chmod +x install_rodin_win11_arch.sh patch_bcd.py capture_rodin_wim.sh bin/sparse_tool_arm64
```

### Сценарий A: Новое устройство (разделы `esp` и `win` ещё не созданы)
1. Разблокируйте загрузчик и загрузитесь в **TWRP / OrangeFox Recovery**, подключив телефон по USB к ПК с Arch Linux.
2. В TWRP размонтируйте раздел **Data** (*Mount → снять галочку Data* или выполните `adb shell umount /data`).
3. Убедитесь, что слоты **`/dev/block/sdc94`** и **`/dev/block/sdc95`** свободны: установщик проверяет оба слота до изменения GPT и **немедленно прерывает работу**, если хотя бы один занят (используйте `--skip-partition` для переустановки в существующие `esp`/`win` или удалите их заранее).
4. *(Необязательно)* Выполните пробный запуск без записи на устройство:
   ```bash
   ./install_rodin_win11_arch.sh --win-size 80 --dry-run
   ```
5. Запустите установку (например, `80 GiB` под Windows и `1024 MiB` под ESP):
   ```bash
   ./install_rodin_win11_arch.sh --win-size 80
   ```
   Подтвердите операцию вводом `YES`, когда скрипт выведет новую таблицу разделов.

### Сценарий B: Переустановка (разделы `esp` и `win` уже существуют)
Рекомендуется запускать из **TWRP / OrangeFox Recovery** (кастомные ядра Android с *Baseband Guard* / LSM могут блокировать прямую запись в блочные устройства ошибкой `Operation not permitted`; в этом случае используйте Recovery или прошивку `esp`/`win` через FastbootD):
```bash
./install_rodin_win11_arch.sh --skip-partition
```

### Сценарий C: Режим USB Mass Storage в TWRP (прямая запись в блочное устройство)
Если разделы `esp` и `win` подключены в Arch как блочные устройства (например, `/dev/sdb94` и `/dev/sdb95`):
```bash
./install_rodin_win11_arch.sh --esp-dev /dev/sdb94 --win-dev /dev/sdb95
```

---

## 5. Что делает установщик по шагам

1. Проверяет `SHA256SUMS.txt` и внутреннюю целостность `win11_rodin.wim` (`wimverify`).
2. Подтверждает `ro.product.device == rodin` и наличие root-доступа.
3. Сохраняет резервные копии исходных GPT, `boot_a.img`, `boot_b.img` и `misc.img` устройства в `./backups/<serial>_<дата>/`.
4. Проверяет, что `/dev/block/sdc94` и `/dev/block/sdc95` свободны; затем запускает `fsck.f2fs`, изменяет размер `userdata` (`resize.f2fs`), расширяет GPT до 128 записей (`sgdisk`) и создаёт `esp` (`EF00`) + `win` (`0700`).
5. Локально создаёт разреженный образ NTFS 4Kn (с точной геометрией UFS: `-s 4096 -p WIN_START -H 255 -S 63`), разворачивает `win11_rodin.wim` через `wimapply`, обновляет `SYSTEM\MountedDevices` и передаёт образ через `sparse_tool` в `/dev/block/by-name/win`.
6. Если в заголовке GPT `/dev/block/sdc` задан нулевой `Disk GUID` (`00000000-0000-0000-0000-000000000000`), автоматически прописывает корректный ненулевой `Disk GUID` в заголовке GPT (не меняя GUID разделов), чтобы избежать ошибки `0xC000000E` в `winload.efi`; далее обновляет `Boot/BCD`, `Recovery/BCD` (локаль `ru-RU`) и `SYSTEM`, добавляет оригинальный `boot_a.img` *этого* телефона как `stock_boot.img` в ESP и записывает FAT32 4Kn (`-S 4096 -s 1 -h ESP_START`) в `/dev/block/by-name/esp`.
7. Прошивает `boot_b_uefi.img` в `/dev/block/by-name/boot_b` и проверяет `sha256sum` (`boot_a` никогда не изменяется).

---

## 6. Как загрузить Windows после установки

Скрипт не перезагружает телефон автоматически. Для загрузки слота **B** (UEFI / Windows 11):

- **Из Android (root):**
  ```bash
  adb shell "su -c 'bootctl set-active-boot-slot 1 && reboot'"
  ```
- **Из Fastboot:**
  ```bash
  fastboot set_active b && fastboot reboot
  ```

> В графическом меню **BootManager.efi** можно выбрать **Windows 11 ARM64**, **Android System** или **Android Recovery** (сенсорным экраном или кнопками громкости и питания).

---

## 7. Повторное снятие обновлённого WIM в будущем

```bash
./capture_rodin_wim.sh --serial <серийный_номер_или_ip:port> --out . --transport adb
```
