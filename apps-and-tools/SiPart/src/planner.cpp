#include "planner.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sipart {

namespace {

constexpr uint64_t ONE_MIB = 1024ULL * 1024ULL;
constexpr uint64_t ONE_GIB = 1024ULL * 1024ULL * 1024ULL;

const std::vector<ManagedSpec> kSpecs = {
    {PartKey::USERDATA, "userdata", 92, "EBD0A0A2-B9E5-4433-87C0-68B6B72699C7", true},
    {PartKey::ESP,      "esp",      94, "C12A7328-F81F-11D2-BA4B-00A0C93EC93B", false},
    {PartKey::WIN,      "win",      95, "EBD0A0A2-B9E5-4433-87C0-68B6B72699C7", false},
    {PartKey::IOS,      "ios",      96, "EBD0A0A2-B9E5-4433-87C0-68B6B72699C7", false},
    {PartKey::UBUNTU,   "ubuntu",   97, "0FC63DAF-8483-4772-8E79-3D69D8477DE4", false},
};

bool is_managed_slot(int slot_1based) {
    for (const auto& s : kSpecs) {
        if (s.slot_1based == slot_1based) return true;
    }
    return false;
}

std::string to_lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

uint64_t align_up(uint64_t val, uint64_t align) {
    return ((val + align - 1) / align) * align;
}

uint64_t align_down(uint64_t val, uint64_t align) {
    return (val / align) * align;
}

}  // namespace

const std::vector<ManagedSpec>& managed_specs() {
    return kSpecs;
}

const ManagedSpec& spec_for(PartKey key) {
    return kSpecs[static_cast<size_t>(key)];
}

std::string format_bytes_human(uint64_t bytes) {
    char buf[64];
    if (bytes >= ONE_GIB) {
        std::snprintf(buf, sizeof(buf), "%.2f GiB", static_cast<double>(bytes) / static_cast<double>(ONE_GIB));
    } else if (bytes >= ONE_MIB) {
        std::snprintf(buf, sizeof(buf), "%.1f MiB", static_cast<double>(bytes) / static_cast<double>(ONE_MIB));
    } else {
        std::snprintf(buf, sizeof(buf), "%llu KiB", static_cast<unsigned long long>(bytes / 1024ULL));
    }
    return std::string(buf);
}

std::string action_label_ru(PartAction a) {
    switch (a) {
        case PartAction::UNCHANGED:         return "без изменений";
        case PartAction::GROWN_IN_PLACE:    return "расширить";
        case PartAction::SHRUNK_IN_PLACE:   return "уменьшить";
        case PartAction::MOVED:             return "сдвинуть";
        case PartAction::MOVED_AND_RESIZED: return "сдвинуть+размер";
        case PartAction::CREATED:           return "СОЗДАТЬ";
        case PartAction::DELETED:           return "УДАЛИТЬ";
        case PartAction::ABSENT:            return "отсутствует";
    }
    return "?";
}

ArenaInfo detect_arena(const DiskContext& disk, const GptTable& table) {
    ArenaInfo info;
    if (table.entries.size() < 97) {
        info.error = "В GPT меньше 97 записей (" + std::to_string(table.entries.size()) + ").";
        return info;
    }

    int userdata_idx = -1;
    int flashinfo_idx = -1;
    int blackbox_idx = -1;
    for (size_t i = 0; i < table.entries.size(); ++i) {
        const auto& e = table.entries[i];
        if (is_entry_empty(e)) continue;
        std::string nm = to_lower(entry_name_utf8(e));
        if (nm == "userdata") userdata_idx = static_cast<int>(i);
        else if (nm == "flashinfo") flashinfo_idx = static_cast<int>(i);
        else if (nm == "blackbox") blackbox_idx = static_cast<int>(i);
    }

    if (userdata_idx != 91) {
        info.error = "Раздел 'userdata' не найден в слоте #92 (индекс " + std::to_string(userdata_idx + 1) + ").";
        return info;
    }

    info.arena_start_lba = table.entries[userdata_idx].first_lba;
    if (blackbox_idx >= 0) {
        info.blackbox_slot = blackbox_idx + 1;
        info.blackbox_end_lba = table.entries[blackbox_idx].last_lba;
    }

    if (flashinfo_idx >= 0 && table.entries[flashinfo_idx].first_lba > info.arena_start_lba) {
        info.flashinfo_slot = flashinfo_idx + 1;
        info.flashinfo_start_lba = table.entries[flashinfo_idx].first_lba;
        info.flashinfo_end_lba = table.entries[flashinfo_idx].last_lba;
        info.arena_end_lba = info.flashinfo_start_lba - 1;
    } else {
        info.arena_end_lba = table.primary.last_usable_lba;
    }

    if (info.arena_end_lba <= info.arena_start_lba) {
        info.error = "Некорректная арена разделов.";
        return info;
    }

    // Ensure no unknown/unmanaged partition lives inside [arena_start_lba .. arena_end_lba]
    for (size_t i = 0; i < table.entries.size(); ++i) {
        const auto& e = table.entries[i];
        if (is_entry_empty(e)) continue;
        int slot = static_cast<int>(i) + 1;
        if (is_managed_slot(slot)) continue;
        if (slot == info.flashinfo_slot) continue;

        bool overlaps = !(e.last_lba < info.arena_start_lba || e.first_lba > info.arena_end_lba);
        if (overlaps) {
            info.error = "Обнаружен посторонний раздел #" + std::to_string(slot) +
                         " ('" + entry_name_utf8(e) + "') внутри зоны переразметки!";
            return info;
        }
    }

    (void)disk;
    info.valid = true;
    return info;
}

bool parse_size_request(const std::string& raw, bool allow_auto, bool allow_zero, SizeRequest& out, std::string& err) {
    std::string s = to_lower(raw);
    // trim whitespace
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();

    if (s.empty() || s == "keep") {
        out.kind = SizeRequestKind::KEEP;
        out.bytes = 0;
        return true;
    }
    if (s == "auto") {
        if (!allow_auto) {
            err = "'auto' поддерживается только для userdata.";
            return false;
        }
        out.kind = SizeRequestKind::AUTO_FILL;
        out.bytes = 0;
        return true;
    }

    // Strip optional trailing unit
    uint64_t mult = ONE_GIB;
    std::string num = s;
    auto ends_with = [&](const char* suf) -> bool {
        size_t sl = std::strlen(suf);
        if (num.size() < sl) return false;
        if (num.compare(num.size() - sl, sl, suf) == 0) {
            num.erase(num.size() - sl);
            return true;
        }
        return false;
    };

    if (ends_with("gib") || ends_with("gb") || ends_with("g")) {
        mult = ONE_GIB;
    } else if (ends_with("mib") || ends_with("mb") || ends_with("m")) {
        mult = ONE_MIB;
    } else if (ends_with("kib") || ends_with("kb") || ends_with("k")) {
        mult = 1024ULL;
    }

    if (num.empty()) {
        err = "Некорректный размер: '" + raw + "'";
        return false;
    }

    char* endp = nullptr;
    double val = std::strtod(num.c_str(), &endp);
    if (!endp || *endp != '\0' || std::isnan(val) || std::isinf(val) || val < 0.0) {
        err = "Некорректное число размера: '" + raw + "'";
        return false;
    }

    if (val == 0.0) {
        if (!allow_zero) {
            err = "Этот раздел обязательный — нельзя задать размер 0.";
            return false;
        }
        out.kind = SizeRequestKind::REMOVE;
        out.bytes = 0;
        return true;
    }

    double total_bytes = val * static_cast<double>(mult);
    out.kind = SizeRequestKind::EXACT_BYTES;
    out.bytes = static_cast<uint64_t>(total_bytes + 0.5);
    return true;
}

ResizePlan build_plan(const DiskContext& disk, const GptTable& current, const PlanRequest& req) {
    ResizePlan plan;
    plan.arena = detect_arena(disk, current);
    if (!plan.arena.valid) {
        plan.error = plan.arena.error;
        return plan;
    }

    const uint64_t ss = disk.sector_size;
    const uint64_t align_sectors = ONE_MIB / ss;  // 256 sectors @ 4K, 2048 @ 512B
    const uint64_t arena_sectors = plan.arena.arena_end_lba - plan.arena.arena_start_lba + 1;
    const bool is_real_large_disk = disk.disk_bytes >= 64ULL * ONE_GIB;
    const uint64_t min_userdata_bytes = is_real_large_disk ? (4ULL * ONE_GIB) : (4ULL * ONE_MIB);
    const uint64_t min_esp_bytes = is_real_large_disk ? (100ULL * ONE_MIB) : (4ULL * ONE_MIB);

    // Inspect current managed slots
    uint64_t desired_sectors[5]{};
    bool enabled[5]{};
    for (size_t i = 0; i < 5; ++i) {
        const auto& sp = kSpecs[i];
        PlannedPart& pp = plan.parts[i];
        pp.spec = &sp;
        const GptEntry& e = current.entries[sp.slot_1based - 1];
        if (!is_entry_empty(e)) {
            pp.had_old = true;
            pp.old_first_lba = e.first_lba;
            pp.old_last_lba = e.last_lba;
        }

        const SizeRequest& sr = req.req[i];
        switch (sr.kind) {
            case SizeRequestKind::KEEP:
                if (pp.had_old) {
                    enabled[i] = true;
                    desired_sectors[i] = pp.old_last_lba - pp.old_first_lba + 1;
                }
                break;
            case SizeRequestKind::REMOVE:
                if (sp.mandatory) {
                    plan.error = "Раздел '" + std::string(sp.name) + "' нельзя удалить.";
                    return plan;
                }
                enabled[i] = false;
                break;
            case SizeRequestKind::AUTO_FILL:
                enabled[i] = true;
                desired_sectors[i] = 0;  // solved below
                break;
            case SizeRequestKind::EXACT_BYTES: {
                enabled[i] = true;
                uint64_t raw_sec = (sr.bytes + ss - 1) / ss;
                uint64_t aligned = align_up(raw_sec, align_sectors);
                if (aligned < align_sectors) aligned = align_sectors;
                desired_sectors[i] = aligned;
                break;
            }
        }
    }

    if (!enabled[0]) {
        plan.error = "Раздел userdata обязателен.";
        return plan;
    }

    // Check minimums on explicitly sized partitions
    if (enabled[1] && desired_sectors[1] * ss < min_esp_bytes) {
        plan.error = "ESP слишком мал (минимум " + format_bytes_human(min_esp_bytes) + ").";
        return plan;
    }

    // Sum non-userdata sectors
    uint64_t tail_sum = 0;
    for (size_t i = 1; i < 5; ++i) {
        if (enabled[i]) tail_sum += desired_sectors[i];
    }

    // Handle rodin's slight <1 MiB alignment tail before flashinfo (e.g. 64G request on 63.99997G slot)
    if (tail_sum > arena_sectors) {
        // Find last enabled optional partition and check if overshoot <= 1 MiB
        int last_opt = -1;
        for (int i = 4; i >= 1; --i) {
            if (enabled[i]) { last_opt = i; break; }
        }
        uint64_t over = tail_sum - arena_sectors;
        if (last_opt >= 1 && over <= align_sectors && desired_sectors[last_opt] > over + align_sectors) {
            desired_sectors[last_opt] -= over;
            tail_sum -= over;
        }
    }

    const bool userdata_auto = (req.req[0].kind == SizeRequestKind::AUTO_FILL);
    if (userdata_auto) {
        if (tail_sum >= arena_sectors) {
            plan.error = "Недостаточно места в арене (" + format_bytes_human(arena_sectors * ss) +
                         ") для запрошенных разделов (" + format_bytes_human(tail_sum * ss) + ").";
            return plan;
        }
        uint64_t avail_for_userdata = arena_sectors - tail_sum;
        // Align end of userdata down to 1 MiB if arena_start is aligned
        uint64_t new_ud_end = align_down(plan.arena.arena_start_lba + avail_for_userdata, align_sectors);
        if (new_ud_end <= plan.arena.arena_start_lba) {
            plan.error = "Недостаточно места для userdata.";
            return plan;
        }
        desired_sectors[0] = new_ud_end - plan.arena.arena_start_lba;
    }

    // Verify total fits inside arena (allow trimming last partition by < 1 MiB if flashinfo boundary isn't 1 MiB aligned)
    uint64_t total_needed = desired_sectors[0] + tail_sum;
    if (total_needed > arena_sectors) {
        uint64_t over = total_needed - arena_sectors;
        int last_en = -1;
        for (int i = 4; i >= 0; --i) {
            if (enabled[i]) { last_en = i; break; }
        }
        if (over <= align_sectors && last_en >= 0 && desired_sectors[last_en] > over + align_sectors) {
            desired_sectors[last_en] -= over;
            total_needed -= over;
        } else {
            plan.error = "Сумма разделов (" + format_bytes_human(total_needed * ss) +
                         ") превышает доступную зону (" + format_bytes_human(arena_sectors * ss) + ").";
            return plan;
        }
    }

    if (desired_sectors[0] * ss < min_userdata_bytes) {
        plan.error = "Размер userdata слишком мал (" + format_bytes_human(desired_sectors[0] * ss) +
                     ", минимум " + format_bytes_human(min_userdata_bytes) + ").";
        return plan;
    }

    // Assign contiguous LBAs inside [arena_start_lba .. arena_end_lba]
    uint64_t cursor = plan.arena.arena_start_lba;
    plan.target_table = current;
    for (size_t i = 0; i < 5; ++i) {
        const auto& sp = kSpecs[i];
        PlannedPart& pp = plan.parts[i];
        int idx = sp.slot_1based - 1;

        if (!enabled[i]) {
            pp.has_new = false;
            pp.action = pp.had_old ? PartAction::DELETED : PartAction::ABSENT;
            std::memset(&plan.target_table.entries[idx], 0, sizeof(GptEntry));
            continue;
        }

        pp.has_new = true;
        pp.new_first_lba = cursor;
        pp.new_last_lba = cursor + desired_sectors[i] - 1;
        cursor = pp.new_last_lba + 1;

        GptEntry ne{};
        if (pp.had_old) {
            ne = current.entries[idx];
        } else {
            parse_guid(sp.type_guid, ne.type_guid);
            if (!generate_uuid_v4(ne.unique_guid)) {
                plan.error = "Не удалось сгенерировать UUID v4.";
                return plan;
            }
            ne.attrs = 0;
            set_entry_name_ascii(ne, sp.name);
        }
        ne.first_lba = pp.new_first_lba;
        ne.last_lba = pp.new_last_lba;
        plan.target_table.entries[idx] = ne;

        if (!pp.had_old) {
            pp.action = PartAction::CREATED;
        } else {
            uint64_t old_sz = pp.old_last_lba - pp.old_first_lba + 1;
            uint64_t new_sz = pp.new_last_lba - pp.new_first_lba + 1;
            bool moved = (pp.new_first_lba != pp.old_first_lba);
            if (!moved && old_sz == new_sz) pp.action = PartAction::UNCHANGED;
            else if (!moved && new_sz > old_sz) pp.action = PartAction::GROWN_IN_PLACE;
            else if (!moved && new_sz < old_sz) pp.action = PartAction::SHRUNK_IN_PLACE;
            else if (moved && old_sz == new_sz) pp.action = PartAction::MOVED;
            else pp.action = PartAction::MOVED_AND_RESIZED;
        }
    }

    plan.free_tail_sectors = (plan.arena.arena_end_lba >= cursor) ? (plan.arena.arena_end_lba - cursor + 1) : 0;

    // Hard immutability check: EVERY entry outside managed slots MUST be byte-for-byte identical
    for (size_t i = 0; i < current.entries.size(); ++i) {
        int slot = static_cast<int>(i) + 1;
        if (is_managed_slot(slot)) continue;
        if (std::memcmp(&current.entries[i], &plan.target_table.entries[i], sizeof(GptEntry)) != 0) {
            plan.error = "ВНУТРЕННЯЯ ОШИБКА ЗАЩИТЫ: защищённый слот #" + std::to_string(slot) + " был изменён!";
            return plan;
        }
    }

    // Build Russian warnings
    {
        const auto& ud = plan.parts[0];
        if (ud.had_old && ud.has_new) {
            uint64_t osz = ud.old_last_lba - ud.old_first_lba + 1;
            uint64_t nsz = ud.new_last_lba - ud.new_first_lba + 1;
            if (nsz < osz) {
                plan.warnings.push_back("ВНИМАНИЕ: userdata (F2FS inlinecrypt) уменьшается — в OrangeFox потребуется Format Data!");
            } else if (nsz > osz) {
                plan.warnings.push_back("userdata расширен — после применения можно выполнить resize.f2fs.");
            }
        }
        const auto& win = plan.parts[2];
        if (win.had_old && win.has_new && win.new_first_lba != win.old_first_lba) {
            plan.warnings.push_back(
                "ВНИМАНИЕ: сдвинулся стартовый LBA раздела win — при --preserve-data данные перенесутся, "
                "но при ошибке загрузки Windows может понадобиться обновить BCD."
            );
        }
        if (plan.free_tail_sectors * ss >= ONE_GIB) {
            plan.warnings.push_back(
                "Останется нераспределённое место в конце арены: " + format_bytes_human(plan.free_tail_sectors * ss) +
                " (используйте --userdata auto, чтобы отдать его Android)."
            );
        }
    }

    // Build overlap-safe relocation schedule (when preserve_data is requested)
    if (req.preserve_data) {
        std::vector<MoveOp> left_moves;
        std::vector<MoveOp> right_moves;
        for (size_t i = 0; i < 5; ++i) {
            const auto& pp = plan.parts[i];
            if (!pp.had_old || !pp.has_new) continue;
            uint64_t osz = pp.old_last_lba - pp.old_first_lba + 1;
            uint64_t nsz = pp.new_last_lba - pp.new_first_lba + 1;
            if (nsz < osz) {
                plan.warnings.push_back(
                    "ВНИМАНИЕ: раздел '" + std::string(pp.spec->name) +
                    "' уменьшается при --preserve-data — перед этим уменьшите ФС внутри (ntfsresize / resize2fs), иначе хвост обрежется!"
                );
            }
            if (pp.new_first_lba == pp.old_first_lba) continue;

            uint64_t copy_sectors = std::min(osz, nsz);
            MoveOp op;
            op.key = pp.spec->key;
            op.name = pp.spec->name;
            op.src_lba = pp.old_first_lba;
            op.dst_lba = pp.new_first_lba;
            op.sectors = copy_sectors;
            op.backward = (op.dst_lba > op.src_lba);
            if (op.backward) right_moves.push_back(op);
            else left_moves.push_back(op);
        }

        // Left-shifters ascending by src_lba; right-shifters descending by src_lba
        std::sort(left_moves.begin(), left_moves.end(), [](const MoveOp& a, const MoveOp& b) {
            return a.src_lba < b.src_lba;
        });
        std::sort(right_moves.begin(), right_moves.end(), [](const MoveOp& a, const MoveOp& b) {
            return a.src_lba > b.src_lba;
        });

        plan.moves.insert(plan.moves.end(), left_moves.begin(), left_moves.end());
        plan.moves.insert(plan.moves.end(), right_moves.begin(), right_moves.end());

        // Simulate destination ranges against all not-yet-moved surviving partitions
        std::vector<std::pair<PartKey, std::pair<uint64_t, uint64_t>>> pending_src;
        for (size_t i = 0; i < 5; ++i) {
            const auto& pp = plan.parts[i];
            if (!pp.had_old || !pp.has_new) continue;
            uint64_t osz = pp.old_last_lba - pp.old_first_lba + 1;
            uint64_t nsz = pp.new_last_lba - pp.new_first_lba + 1;
            uint64_t len = std::min(osz, nsz);
            pending_src.push_back({pp.spec->key, {pp.old_first_lba, pp.old_first_lba + len - 1}});
        }

        for (const auto& mv : plan.moves) {
            uint64_t d0 = mv.dst_lba;
            uint64_t d1 = mv.dst_lba + mv.sectors - 1;
            for (const auto& p : pending_src) {
                if (p.first == mv.key) continue;  // self-overlap is handled by forward/backward copy
                uint64_t s0 = p.second.first;
                uint64_t s1 = p.second.second;
                if (!(d1 < s0 || d0 > s1)) {
                    plan.error = "Конфликт перекрытия при переносе '" + mv.name +
                                 "' — выполните изменение в два шага или без --preserve-data.";
                    return plan;
                }
            }
            // Remove moved partition from pending_src
            pending_src.erase(
                std::remove_if(pending_src.begin(), pending_src.end(),
                               [&](const auto& item) { return item.first == mv.key; }),
                pending_src.end()
            );
        }
    }

    plan.ok = true;
    return plan;
}

}  // namespace sipart
