#include "gpt.hpp"
#include "planner.hpp"
#include "relocator.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace sipart;

std::string default_backup_path() {
    std::time_t now = std::time(nullptr);
    char buf[128];
    struct tm tmv{};
    localtime_r(&now, &tmv);
    std::snprintf(buf, sizeof(buf), "/tmp/sipart_gpt_%04d%02d%02d_%02d%02d%02d.bak",
                  tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                  tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    return std::string(buf);
}

std::string read_line_trimmed(const char* prompt) {
    std::printf("%s", prompt);
    std::fflush(stdout);
    std::string line;
    if (!std::getline(std::cin, line)) return "";
    while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front()))) line.erase(line.begin());
    while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
    return line;
}

void print_ascii_bar(const DiskContext& disk, const GptTable& table, const ArenaInfo& arena) {
    if (!arena.valid) return;
    constexpr int kWidth = 44;
    const uint64_t arena_sec = arena.arena_end_lba - arena.arena_start_lba + 1;
    const char chars[5] = {'D', 'E', 'W', 'I', 'U'};
    std::string bar(kWidth, '.');

    for (size_t i = 0; i < 5; ++i) {
        const auto& sp = spec_for(static_cast<PartKey>(i));
        const auto& e = table.entries[sp.slot_1based - 1];
        if (is_entry_empty(e)) continue;
        int s = static_cast<int>(((e.first_lba - arena.arena_start_lba) * kWidth) / arena_sec);
        int end = static_cast<int>(((e.last_lba - arena.arena_start_lba + 1) * kWidth) / arena_sec);
        if (end <= s) end = s + 1;
        s = std::max(0, std::min(kWidth - 1, s));
        end = std::max(s + 1, std::min(kWidth, end));
        for (int j = s; j < end; ++j) bar[j] = chars[i];
    }

    std::printf("  [%s]\n", bar.c_str());
    std::printf("  D=userdata  E=esp  W=win  I=ios  U=ubuntu  .=свободно\n");
    std::printf("  Зона: %s (LBA %llu..%llu)\n",
                format_bytes_human(arena_sec * disk.sector_size).c_str(),
                static_cast<unsigned long long>(arena.arena_start_lba),
                static_cast<unsigned long long>(arena.arena_end_lba));
}

void print_status(const DiskContext& disk, const GptTable& table) {
    ArenaInfo arena = detect_arena(disk, table);
    std::printf("========================================================\n");
    std::printf("  SiPart v1.0 — Менеджер разделов rodin (MT6899 / OFOX)\n");
    std::printf("========================================================\n");
    std::printf("Устройство : %s (%s)\n", disk.path.c_str(), disk.is_block_device ? "block" : "image");
    std::printf("Размер     : %s (%llu секторов по %u B)\n",
                format_bytes_human(disk.disk_bytes).c_str(),
                static_cast<unsigned long long>(disk.disk_sectors),
                disk.sector_size);
    std::printf("Disk GUID  : %s\n", format_guid(table.primary.disk_guid).c_str());
    std::printf("GPT        : Primary OK | Backup %s\n", table.backup_valid ? "OK" : "ТРЕБУЕТ ВОССТ.");
    std::printf("--------------------------------------------------------\n");
    std::printf("%-4s %-10s %-11s %-11s %10s\n", "Слот", "Имя", "First LBA", "Last LBA", "Размер");
    std::printf("--------------------------------------------------------\n");

    for (const auto& sp : managed_specs()) {
        const auto& e = table.entries[sp.slot_1based - 1];
        if (is_entry_empty(e)) {
            std::printf("#%-3d %-10s %-11s %-11s %10s\n", sp.slot_1based, sp.name, "-", "-", "(нет)");
        } else {
            uint64_t bytes = (e.last_lba - e.first_lba + 1) * disk.sector_size;
            std::printf("#%-3d %-10s %-11llu %-11llu %10s\n",
                        sp.slot_1based, sp.name,
                        static_cast<unsigned long long>(e.first_lba),
                        static_cast<unsigned long long>(e.last_lba),
                        format_bytes_human(bytes).c_str());
        }
    }
    std::printf("--------------------------------------------------------\n");
    if (arena.valid) {
        if (arena.blackbox_slot > 0) {
            std::printf("Защищено   : #1..#%d (конец blackbox: LBA %llu)\n",
                        arena.blackbox_slot,
                        static_cast<unsigned long long>(arena.blackbox_end_lba));
        }
        if (arena.flashinfo_slot > 0) {
            uint64_t fib = (arena.flashinfo_end_lba - arena.flashinfo_start_lba + 1) * disk.sector_size;
            std::printf("Защищено   : #%d flashinfo (%s, LBA %llu..%llu)\n",
                        arena.flashinfo_slot,
                        format_bytes_human(fib).c_str(),
                        static_cast<unsigned long long>(arena.flashinfo_start_lba),
                        static_cast<unsigned long long>(arena.flashinfo_end_lba));
        }
        print_ascii_bar(disk, table, arena);
    } else {
        std::printf("ОШИБКА АРЕНЫ: %s\n", arena.error.c_str());
    }

    if (disk.is_block_device) {
        ActiveMountReport mr = check_managed_mounts(disk.path);
        if (mr.blocked) {
            std::printf("Монтирования: БЛОКИРОВАНО (разделы заняты):\n");
            for (const auto& r : mr.reasons) std::printf("  - %s\n", r.c_str());
        } else {
            std::printf("Монтирования: чисто (можно безопасно менять разделы)\n");
        }
    }
    std::printf("========================================================\n");
}

void print_plan(const DiskContext& disk, const ResizePlan& plan) {
    std::printf("\n--- ПЛАН ИЗМЕНЕНИЙ (ДО -> ПОСЛЕ) ---\n");
    std::printf("%-4s %-10s %10s -> %-10s %-16s\n", "Слот", "Имя", "Было", "Стало", "Действие");
    std::printf("--------------------------------------------------------\n");
    for (size_t i = 0; i < 5; ++i) {
        const auto& pp = plan.parts[i];
        std::string old_s = pp.had_old
            ? format_bytes_human((pp.old_last_lba - pp.old_first_lba + 1) * disk.sector_size)
            : "(нет)";
        std::string new_s = pp.has_new
            ? format_bytes_human((pp.new_last_lba - pp.new_first_lba + 1) * disk.sector_size)
            : "(удалён)";
        std::printf("#%-3d %-10s %10s -> %-10s %s\n",
                    pp.spec->slot_1based, pp.spec->name,
                    old_s.c_str(), new_s.c_str(),
                    action_label_ru(pp.action).c_str());
    }
    if (plan.free_tail_sectors > 0) {
        std::printf("Свободный хвост: %s\n", format_bytes_human(plan.free_tail_sectors * disk.sector_size).c_str());
    }
    std::printf("Защищённые слоты (#1..#91, #93 flashinfo): НЕИЗМЕННЫ (байт-в-байт)\n");

    if (!plan.moves.empty()) {
        std::printf("\nПеренос данных (--preserve-data):\n");
        for (const auto& mv : plan.moves) {
            std::printf("  [%s] LBA %llu -> %llu (%s, %s)\n",
                        mv.name.c_str(),
                        static_cast<unsigned long long>(mv.src_lba),
                        static_cast<unsigned long long>(mv.dst_lba),
                        format_bytes_human(mv.sectors * disk.sector_size).c_str(),
                        mv.backward ? "назад" : "вперёд");
        }
    }

    if (!plan.warnings.empty()) {
        std::printf("\nПредупреждения:\n");
        for (const auto& w : plan.warnings) {
            std::printf("  ! %s\n", w.c_str());
        }
    }
}

bool execute_plan(
    const std::string& device_path,
    uint32_t forced_ss,
    const PlanRequest& req,
    const std::string& backup_path,
    bool auto_yes
) {
    DiskContext ro_disk;
    std::string err;
    if (!ro_disk.open(device_path, false, forced_ss, err)) {
        std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
        return false;
    }

    GptTable current;
    if (!ro_disk.read_gpt(current, err)) {
        std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
        return false;
    }

    ResizePlan plan = build_plan(ro_disk, current, req);
    if (!plan.ok) {
        std::fprintf(stderr, "[ОШИБКА ПЛАНА] %s\n", plan.error.c_str());
        return false;
    }

    print_plan(ro_disk, plan);

    if (ro_disk.is_block_device) {
        std::vector<int> modified_slots;
        for (size_t i = 0; i < 5; ++i) {
            const auto& pp = plan.parts[i];
            if (pp.action != PartAction::UNCHANGED && pp.action != PartAction::ABSENT) {
                modified_slots.push_back(pp.spec->slot_1based);
            }
        }
        ActiveMountReport mr = check_slots_mounted(device_path, modified_slots);
        if (mr.blocked) {
            std::fprintf(stderr, "\n[БЛОКИРОВКА БЕЗОПАСНОСТИ] Изменяемые разделы сейчас смонтированы или заняты!\n");
            for (const auto& r : mr.reasons) std::fprintf(stderr, "  - %s\n", r.c_str());
            std::fprintf(stderr, "Отмонтируйте эти разделы (или загрузитесь в OrangeFox для userdata).\n");
            return false;
        }
    }

    ro_disk.close();

    if (!auto_yes) {
        std::string ans = read_line_trimmed("\nДля ПРИМЕНЕНИЯ введите YES (большими буквами): ");
        if (ans != "YES") {
            std::printf("Отменено пользователем. На диск ничего не записано.\n");
            return false;
        }
    }

    DiskContext rw_disk;
    if (!rw_disk.open(device_path, true, forced_ss, err)) {
        std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
        return false;
    }
    if (!rw_disk.read_gpt(current, err)) {
        std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
        return false;
    }

    std::string bkp = backup_path.empty() ? default_backup_path() : backup_path;
    if (!rw_disk.save_backup(current, bkp, err)) {
        std::fprintf(stderr, "[ОШИБКА БЭКАПА] %s\n", err.c_str());
        return false;
    }
    std::printf("\n[OK] Бэкап GPT сохранён: %s\n", bkp.c_str());

    if (req.preserve_data && !plan.moves.empty()) {
        std::printf("\n[*] Перенос данных разделов (перекрытие-безопасно)...\n");
        for (const auto& mv : plan.moves) {
            if (!relocate_partition_data(rw_disk.fd, rw_disk.sector_size, mv, err)) {
                std::fprintf(stderr, "[ОШИБКА ПЕРЕНОСА] %s\nGPT НЕ изменён! Бэкап: %s\n", err.c_str(), bkp.c_str());
                return false;
            }
        }
    }

    std::printf("[*] Запись Backup + Primary GPT и верификация CRC32...\n");
    bool reload_ok = false;
    std::string warn;
    if (!rw_disk.write_gpt_and_reload(plan.target_table, reload_ok, warn, err, &current)) {
        std::fprintf(stderr, "[ОШИБКА ЗАПИСИ GPT] %s\nБэкап: %s\n", err.c_str(), bkp.c_str());
        return false;
    }

    std::printf("[OK] Новая таблица разделов записана и подтверждена по CRC32!\n");
    if (!warn.empty()) {
        std::printf("[ПРЕДУПРЕЖДЕНИЕ] %s\n", warn.c_str());
    }
    if (reload_ok) {
        std::printf("[OK] Таблица разделов обновлена.\n");
    }
    std::printf("\nОткат при необходимости:\n  sipart --device %s restore %s\n", device_path.c_str(), bkp.c_str());
    return true;
}

void print_help() {
    std::printf(
        "SiPart v1.0 — менеджер разделов OrangeFox для POCO X7 Pro (rodin)\n\n"
        "Использование:\n"
        "  sipart [--device /dev/block/sdc] [--sector-size 4096] [команда] [опции]\n\n"
        "Команды:\n"
        "  (без аргументов) / tui   Интерактивное меню\n"
        "  status                   Показать разделы и ASCII-карту\n"
        "  plan [размеры]           Предпросмотр (без записи на диск)\n"
        "  apply [размеры] [--yes]  Применить (с авто-бэкапом GPT)\n"
        "  backup [путь]            Сохранить резервную копию GPT\n"
        "  restore <путь> [--yes]   Восстановить GPT из бэкапа\n"
        "  mkfs <op> [--yes]        esp | win | ubuntu | grow-userdata | grow-ubuntu\n\n"
        "Опции размеров (keep / auto / 0 / 64 / 64G / 1024M):\n"
        "  --userdata <sz|auto|keep>  (слот #92, обязательный)\n"
        "  --esp <sz|0|keep>          (слот #94, FAT32)\n"
        "  --win <sz|0|keep>          (слот #95, NTFS)\n"
        "  --ios <sz|0|keep>          (слот #96, SHNGROOT)\n"
        "  --ubuntu <sz|0|keep>       (слот #97, EXT4)\n"
        "  --preserve-data            Безопасный перенос данных сдвинутых разделов\n"
        "  --backup <путь>            Путь для авто-бэкапа GPT\n"
    );
}

int run_tui(const std::string& device_path, uint32_t forced_ss) {
    while (true) {
        std::printf("\n========================================================\n");
        std::printf("  SiPart — OrangeFox Разметка (rodin / MT6899)\n");
        std::printf("========================================================\n");
        std::printf("  [1] Показать разделы и ASCII-карту\n");
        std::printf("  [2] Изменить размеры (userdata / esp / win / ios / ubuntu)\n");
        std::printf("  [3] Быстрые пресеты\n");
        std::printf("  [4] Сохранить бэкап GPT\n");
        std::printf("  [5] Восстановить GPT из бэкапа\n");
        std::printf("  [6] Форматировать / расширить ФС\n");
        std::printf("  [0] Выход\n");
        std::string choice = read_line_trimmed("Выбор > ");

        if (choice == "0" || choice == "q") return 0;

        if (choice == "1") {
            DiskContext d;
            GptTable t;
            std::string err;
            if (!d.open(device_path, false, forced_ss, err) || !d.read_gpt(t, err)) {
                std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
            } else {
                print_status(d, t);
            }
        } else if (choice == "2") {
            PlanRequest req;
            std::string err;
            std::printf("\nВведите новые размеры (пример: 64G, 1024M, 0=удалить, Enter=оставить):\n");
            const char* prompts[5] = {
                "  userdata (auto = всё оставшееся) [keep]: ",
                "  esp (FAT32) [keep]: ",
                "  win (NTFS) [keep]: ",
                "  ios (SHNGROOT) [keep]: ",
                "  ubuntu (EXT4) [keep]: "
            };
            bool ok = true;
            for (int i = 0; i < 5; ++i) {
                std::string raw = read_line_trimmed(prompts[i]);
                if (!parse_size_request(raw, i == 0, i != 0, req.req[i], err)) {
                    std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
                    ok = false;
                    break;
                }
            }
            if (!ok) continue;
            std::string pd = read_line_trimmed("Перенести данные сдвинутых разделов (--preserve-data)? [y/N]: ");
            req.preserve_data = (!pd.empty() && (pd[0] == 'y' || pd[0] == 'Y'));
            execute_plan(device_path, forced_ss, req, "", false);
        } else if (choice == "3") {
            std::printf("\nБыстрые пресеты:\n");
            std::printf("  [1] Добавить Ubuntu 32 GiB (сдвинув/уменьшив iOS до 32 GiB)\n");
            std::printf("  [2] Убрать iOS и отдать место Windows (win=127G, ios=0)\n");
            std::printf("  [3] Только Android + ESP + Windows (ios=0, ubuntu=0, userdata=auto)\n");
            std::printf("  [0] Назад\n");
            std::string p = read_line_trimmed("Пресет > ");
            PlanRequest req;
            std::string err;
            if (p == "1") {
                parse_size_request("32G", false, true, req.req[3], err);
                parse_size_request("32G", false, true, req.req[4], err);
                req.preserve_data = true;
                execute_plan(device_path, forced_ss, req, "", false);
            } else if (p == "2") {
                parse_size_request("127G", false, true, req.req[2], err);
                parse_size_request("0", false, true, req.req[3], err);
                req.preserve_data = true;
                execute_plan(device_path, forced_ss, req, "", false);
            } else if (p == "3") {
                parse_size_request("auto", true, false, req.req[0], err);
                parse_size_request("0", false, true, req.req[3], err);
                parse_size_request("0", false, true, req.req[4], err);
                req.preserve_data = false;
                execute_plan(device_path, forced_ss, req, "", false);
            }
        } else if (choice == "4") {
            std::string def = default_backup_path();
            std::string p = read_line_trimmed(("Путь бэкапа [" + def + "]: ").c_str());
            if (p.empty()) p = def;
            DiskContext d;
            GptTable t;
            std::string err;
            if (!d.open(device_path, false, forced_ss, err) || !d.read_gpt(t, err) || !d.save_backup(t, p, err)) {
                std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
            } else {
                std::printf("[OK] Бэкап GPT сохранён: %s\n", p.c_str());
            }
        } else if (choice == "5") {
            std::string p = read_line_trimmed("Путь к файлу бэкапа GPT: ");
            if (p.empty()) continue;
            DiskContext d;
            GptTable t;
            std::string err, warn;
            if (!d.open(device_path, true, forced_ss, err) || !d.load_and_verify_backup(p, t, err)) {
                std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
                continue;
            }
            GptTable cur_tbl;
            if (!d.read_gpt(cur_tbl, err)) {
                std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
                continue;
            }
            if (d.is_block_device) {
                std::vector<int> diff_slots;
                size_t n = std::min(cur_tbl.entries.size(), t.entries.size());
                for (size_t i = 0; i < n; ++i) {
                    if (std::memcmp(&cur_tbl.entries[i], &t.entries[i], sizeof(GptEntry)) != 0) {
                        diff_slots.push_back(static_cast<int>(i) + 1);
                    }
                }
                ActiveMountReport mr = check_slots_mounted(device_path, diff_slots);
                if (mr.blocked) {
                    std::fprintf(stderr, "[БЛОКИРОВКА] Изменяемые разделы заняты! Отмонтируйте их.\n");
                    for (const auto& r : mr.reasons) std::fprintf(stderr, "  - %s\n", r.c_str());
                    continue;
                }
            }
            if (read_line_trimmed("Для ВОССТАНОВЛЕНИЯ GPT введите YES: ") != "YES") {
                std::printf("Отменено.\n");
                continue;
            }
            bool ok = false;
            if (!d.write_gpt_and_reload(t, ok, warn, err, &cur_tbl)) {
                std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
            } else {
                std::printf("[OK] GPT восстановлен из %s!\n", p.c_str());
                if (!warn.empty()) std::printf("[ПРЕДУПРЕЖДЕНИЕ] %s\n", warn.c_str());
            }
        } else if (choice == "6") {
            std::printf("\nОперации ФС:\n");
            std::printf("  esp           — форматировать #94 в FAT32 (ESP)\n");
            std::printf("  win           — форматировать #95 в NTFS (Windows)\n");
            std::printf("  ubuntu        — форматировать #97 в EXT4 (ubuntu)\n");
            std::printf("  grow-userdata — resize.f2fs для #92 userdata\n");
            std::printf("  grow-ubuntu   — resize2fs для #97 ubuntu\n");
            std::string op = read_line_trimmed("Операция > ");
            int slot = 0;
            if (op == "esp") slot = 94;
            else if (op == "win") slot = 95;
            else if (op == "ubuntu" || op == "grow-ubuntu") slot = 97;
            else if (op == "grow-userdata") slot = 92;
            else {
                std::printf("Отменено.\n");
                continue;
            }
            if (read_line_trimmed(("Выполнить '" + op + "' на " + device_path + std::to_string(slot) + "? Введите YES: ").c_str()) != "YES") {
                std::printf("Отменено.\n");
                continue;
            }
            std::string err;
            if (!run_fs_tool(device_path, op, slot, err)) {
                std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
            } else {
                std::printf("[OK] Операция '%s' выполнена!\n", op.c_str());
            }
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::string device_path = "/dev/block/sdc";
    uint32_t forced_ss = 0;
    std::string cmd;
    std::vector<std::string> args;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--device" && i + 1 < argc) {
            device_path = argv[++i];
        } else if (a == "--sector-size" && i + 1 < argc) {
            forced_ss = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (a == "--help" || a == "-h") {
            print_help();
            return 0;
        } else if (cmd.empty() && !a.empty() && a[0] != '-') {
            cmd = a;
        } else {
            args.push_back(a);
        }
    }

    if (cmd.empty() || cmd == "tui") {
        return run_tui(device_path, forced_ss);
    }

    if (cmd == "status") {
        DiskContext d;
        GptTable t;
        std::string err;
        if (!d.open(device_path, false, forced_ss, err) || !d.read_gpt(t, err)) {
            std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
            return 1;
        }
        print_status(d, t);
        return 0;
    }

    if (cmd == "backup") {
        if (args.size() > 1) {
            std::fprintf(stderr, "[ОШИБКА] Команда 'backup' принимает максимум 1 аргумент (путь к файлу бэкапа).\n");
            std::fprintf(stderr, "Использование: sipart [--device /dev/block/sdc] backup [путь_к_файлу]\n");
            return 1;
        }
        if (args.size() == 1 && !args[0].empty() && args[0][0] == '-') {
            std::fprintf(stderr, "[ОШИБКА] Неизвестная опция для 'backup': %s\n", args[0].c_str());
            std::fprintf(stderr, "Использование: sipart [--device /dev/block/sdc] backup [путь_к_файлу]\n");
            return 1;
        }
        std::string out_path = args.empty() ? default_backup_path() : args[0];
        DiskContext d;
        GptTable t;
        std::string err;
        if (!d.open(device_path, false, forced_ss, err) || !d.read_gpt(t, err) || !d.save_backup(t, out_path, err)) {
            std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
            return 1;
        }
        std::printf("[OK] Бэкап GPT сохранён: %s\n", out_path.c_str());
        return 0;
    }

    if (cmd == "restore") {
        if (args.empty()) {
            std::fprintf(stderr, "[ОШИБКА] Укажите путь к файлу бэкапа GPT.\n");
            return 1;
        }
        std::string bkp = args[0];
        bool auto_yes = false;
        for (size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "--yes") auto_yes = true;
        }

        DiskContext d;
        GptTable t;
        std::string err, warn;
        if (!d.open(device_path, true, forced_ss, err) || !d.load_and_verify_backup(bkp, t, err)) {
            std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
            return 1;
        }
        GptTable cur_tbl;
        if (!d.read_gpt(cur_tbl, err)) {
            std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
            return 1;
        }
        if (d.is_block_device) {
            std::vector<int> diff_slots;
            size_t n = std::min(cur_tbl.entries.size(), t.entries.size());
            for (size_t i = 0; i < n; ++i) {
                if (std::memcmp(&cur_tbl.entries[i], &t.entries[i], sizeof(GptEntry)) != 0) {
                    diff_slots.push_back(static_cast<int>(i) + 1);
                }
            }
            ActiveMountReport mr = check_slots_mounted(device_path, diff_slots);
            if (mr.blocked) {
                std::fprintf(stderr, "[БЛОКИРОВКА БЕЗОПАСНОСТИ] Изменяемые разделы заняты!\n");
                for (const auto& r : mr.reasons) std::fprintf(stderr, "  - %s\n", r.c_str());
                return 2;
            }
        }
        if (!auto_yes) {
            if (read_line_trimmed("Для ВОССТАНОВЛЕНИЯ GPT введите YES: ") != "YES") {
                std::printf("Отменено.\n");
                return 1;
            }
        }
        bool reload_ok = false;
        if (!d.write_gpt_and_reload(t, reload_ok, warn, err, &cur_tbl)) {
            std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
            return 1;
        }
        std::printf("[OK] GPT восстановлен из %s и подтверждён по CRC32!\n", bkp.c_str());
        if (!warn.empty()) std::printf("[ПРЕДУПРЕЖДЕНИЕ] %s\n", warn.c_str());
        return 0;
    }

    if (cmd == "plan" || cmd == "apply") {
        PlanRequest req;
        std::string backup_path;
        bool auto_yes = false;
        std::string err;

        for (size_t i = 0; i < args.size(); ++i) {
            const std::string& a = args[i];
            if (a == "--userdata" && i + 1 < args.size()) {
                if (!parse_size_request(args[++i], true, false, req.req[0], err)) {
                    std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
                    return 1;
                }
            } else if (a == "--esp" && i + 1 < args.size()) {
                if (!parse_size_request(args[++i], false, true, req.req[1], err)) {
                    std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
                    return 1;
                }
            } else if (a == "--win" && i + 1 < args.size()) {
                if (!parse_size_request(args[++i], false, true, req.req[2], err)) {
                    std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
                    return 1;
                }
            } else if (a == "--ios" && i + 1 < args.size()) {
                if (!parse_size_request(args[++i], false, true, req.req[3], err)) {
                    std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
                    return 1;
                }
            } else if (a == "--ubuntu" && i + 1 < args.size()) {
                if (!parse_size_request(args[++i], false, true, req.req[4], err)) {
                    std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
                    return 1;
                }
            } else if (a == "--preserve-data") {
                req.preserve_data = true;
            } else if (a == "--backup" && i + 1 < args.size()) {
                backup_path = args[++i];
            } else if (a == "--yes") {
                auto_yes = true;
            } else {
                std::fprintf(stderr, "[ОШИБКА] Неизвестная опция: %s\n", a.c_str());
                return 1;
            }
        }

        if (cmd == "plan") {
            DiskContext d;
            GptTable t;
            if (!d.open(device_path, false, forced_ss, err) || !d.read_gpt(t, err)) {
                std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
                return 1;
            }
            ResizePlan plan = build_plan(d, t, req);
            if (!plan.ok) {
                std::fprintf(stderr, "[ОШИБКА ПЛАНА] %s\n", plan.error.c_str());
                return 1;
            }
            print_plan(d, plan);
            std::printf("\n(Режим plan: на диск ничего не записано.)\n");
            return 0;
        }

        return execute_plan(device_path, forced_ss, req, backup_path, auto_yes) ? 0 : 2;
    }

    if (cmd == "mkfs") {
        if (args.empty()) {
            std::fprintf(stderr, "[ОШИБКА] Укажите операцию: esp | win | ubuntu | grow-userdata | grow-ubuntu\n");
            return 1;
        }
        std::string op = args[0];
        bool auto_yes = (args.size() > 1 && args[1] == "--yes");
        int slot = 0;
        if (op == "esp") slot = 94;
        else if (op == "win") slot = 95;
        else if (op == "ubuntu" || op == "grow-ubuntu") slot = 97;
        else if (op == "grow-userdata") slot = 92;
        else {
            std::fprintf(stderr, "[ОШИБКА] Неизвестная операция ФС: %s\n", op.c_str());
            return 1;
        }
        if (!auto_yes) {
            if (read_line_trimmed(("Выполнить '" + op + "' на " + device_path + std::to_string(slot) + "? Введите YES: ").c_str()) != "YES") {
                std::printf("Отменено.\n");
                return 1;
            }
        }
        std::string err;
        if (!run_fs_tool(device_path, op, slot, err)) {
            std::fprintf(stderr, "[ОШИБКА] %s\n", err.c_str());
            return 1;
        }
        std::printf("[OK] Операция '%s' выполнена!\n", op.c_str());
        return 0;
    }

    std::fprintf(stderr, "[ОШИБКА] Неизвестная команда: %s\n", cmd.c_str());
    print_help();
    return 1;
}
