#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sipart {

#pragma pack(push, 1)
struct GptHeader {
    uint8_t  signature[8];      // "EFI PART"
    uint32_t revision;          // 0x00010000
    uint32_t header_size;       // 92
    uint32_t header_crc32;
    uint32_t reserved;
    uint64_t my_lba;
    uint64_t alternate_lba;
    uint64_t first_usable_lba;
    uint64_t last_usable_lba;
    uint8_t  disk_guid[16];
    uint64_t part_entry_lba;
    uint32_t num_part_entries;
    uint32_t part_entry_size;
    uint32_t part_array_crc32;
};

struct GptEntry {
    uint8_t  type_guid[16];
    uint8_t  unique_guid[16];
    uint64_t first_lba;
    uint64_t last_lba;
    uint64_t attrs;
    uint16_t name_utf16[36];
};
#pragma pack(pop)

static_assert(sizeof(GptHeader) == 92, "GptHeader must be 92 bytes");
static_assert(sizeof(GptEntry) == 128, "GptEntry must be 128 bytes");

struct GptTable {
    GptHeader primary{};
    GptHeader backup{};
    bool backup_valid = false;
    std::vector<GptEntry> entries;
};

uint32_t crc32_ieee(const void* data, size_t len, uint32_t seed = 0);

bool is_entry_empty(const GptEntry& e);
std::string entry_name_utf8(const GptEntry& e);
void set_entry_name_ascii(GptEntry& e, const std::string& name);

std::string format_guid(const uint8_t guid[16]);
bool parse_guid(const std::string& text, uint8_t out[16]);
bool generate_uuid_v4(uint8_t out[16]);

bool pread_all(int fd, void* buf, size_t len, uint64_t offset);
bool pwrite_all(int fd, const void* buf, size_t len, uint64_t offset);

struct ActiveMountReport {
    bool blocked = false;
    std::vector<std::string> reasons;
};

ActiveMountReport check_slots_mounted(const std::string& device_path, const std::vector<int>& slots_1based);
ActiveMountReport check_managed_mounts(const std::string& device_path);

struct DiskContext {
    std::string path;
    int fd = -1;
    bool writable = false;
    bool is_block_device = false;
    uint32_t sector_size = 4096;
    uint64_t disk_bytes = 0;
    uint64_t disk_sectors = 0;

    ~DiskContext();

    bool open(const std::string& dev_path, bool rw, uint32_t forced_sector_size, std::string& err);
    void close();

    bool read_gpt(GptTable& out, std::string& err) const;
    bool write_gpt_and_reload(const GptTable& table, bool& blkrrpart_ok, std::string& warn, std::string& err, const GptTable* prev_table = nullptr) const;

    bool save_backup(const GptTable& table, const std::string& backup_path, std::string& err) const;
    bool load_and_verify_backup(const std::string& backup_path, GptTable& out_table, std::string& err) const;
};

}  // namespace sipart
