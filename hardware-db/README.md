# Hardware Reference Database (`rodin` / MT6899)

Текстовые эталонные дампы платформы **Xiaomi POCO X7 Pro (`rodin`, Dimensity 8400-Ultra `MT6899`)** для помощи в будущих портах UEFI, Windows ARM64, Linux/postmarketOS и альтернативных ОС:

| Файл | Описание |
| :--- | :--- |
| `fdt.dts` | Декомпилированное Device Tree ядра MT6899 (`rodin`) |
| `iomem.txt` | Карта физических адресных окон `/proc/iomem` |
| `cpuinfo.txt` | Топология и аппаратные расширения CPU (8 ядер, SVE2/MTE/BTI и др.) |
| `cmdline.txt` | Аргументы командной строки ядра (калибровки `oled_wp`/`oled_lhbm` отредактированы) |
| `partitions.txt` | Имена и соответствия разделов `/dev/block/by-name/*` -> `sdc*` |
| `extracted_modules_list.txt` | Список модулей ядра с устройства |
| `android_gpu_ref.txt` | Референсные параметры Mali-G720 из Android |

Системная таблица адресов, прерываний и шин в удобном табличном виде находится в [../docs/HARDWARE_DATABASE_MT6899.md](../docs/HARDWARE_DATABASE_MT6899.md).
