#pragma once

#include "planner.hpp"

#include <cstdint>
#include <string>

namespace sipart {

bool relocate_partition_data(
    int fd,
    uint32_t sector_size,
    const MoveOp& op,
    std::string& err
);

bool run_fs_tool(
    const std::string& disk_path,
    const std::string& action,  // "esp", "win", "ubuntu", "grow-userdata", "grow-ubuntu"
    int slot_1based,
    std::string& err
);

}  // namespace sipart
