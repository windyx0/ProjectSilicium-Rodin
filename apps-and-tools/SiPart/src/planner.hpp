#pragma once

#include "gpt.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace sipart {

enum class PartKey {
    USERDATA = 0,
    ESP,
    WIN,
    IOS,
    UBUNTU
};

struct ManagedSpec {
    PartKey key;
    const char* name;
    int slot_1based;       // GPT 1-based partition number (92, 94, 95, 96, 97)
    const char* type_guid;
    bool mandatory;
};

const std::vector<ManagedSpec>& managed_specs();
const ManagedSpec& spec_for(PartKey key);

struct ArenaInfo {
    bool valid = false;
    uint64_t arena_start_lba = 0;   // first LBA of userdata (#92)
    uint64_t arena_end_lba = 0;     // last usable LBA before flashinfo (#93)
    int blackbox_slot = -1;
    uint64_t blackbox_end_lba = 0;
    int flashinfo_slot = -1;
    uint64_t flashinfo_start_lba = 0;
    uint64_t flashinfo_end_lba = 0;
    std::string error;
};

enum class SizeRequestKind {
    KEEP,
    AUTO_FILL,
    REMOVE,
    EXACT_BYTES
};

struct SizeRequest {
    SizeRequestKind kind = SizeRequestKind::KEEP;
    uint64_t bytes = 0;
};

struct PlanRequest {
    SizeRequest req[5];  // indexed by PartKey
    bool preserve_data = false;
};

enum class PartAction {
    UNCHANGED,
    GROWN_IN_PLACE,
    SHRUNK_IN_PLACE,
    MOVED,
    MOVED_AND_RESIZED,
    CREATED,
    DELETED,
    ABSENT
};

struct PlannedPart {
    const ManagedSpec* spec = nullptr;
    bool had_old = false;
    uint64_t old_first_lba = 0;
    uint64_t old_last_lba = 0;
    bool has_new = false;
    uint64_t new_first_lba = 0;
    uint64_t new_last_lba = 0;
    PartAction action = PartAction::ABSENT;
};

struct MoveOp {
    PartKey key;
    std::string name;
    uint64_t src_lba = 0;
    uint64_t dst_lba = 0;
    uint64_t sectors = 0;
    bool backward = false;
};

struct ResizePlan {
    bool ok = false;
    std::string error;
    ArenaInfo arena;
    PlannedPart parts[5];
    GptTable target_table;
    std::vector<MoveOp> moves;
    std::vector<std::string> warnings;
    uint64_t free_tail_sectors = 0;
};

ArenaInfo detect_arena(const DiskContext& disk, const GptTable& table);

bool parse_size_request(const std::string& raw, bool allow_auto, bool allow_zero, SizeRequest& out, std::string& err);

std::string format_bytes_human(uint64_t bytes);
std::string action_label_ru(PartAction a);

ResizePlan build_plan(const DiskContext& disk, const GptTable& current, const PlanRequest& req);

}  // namespace sipart
