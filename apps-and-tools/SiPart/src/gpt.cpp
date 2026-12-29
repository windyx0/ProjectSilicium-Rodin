#include "gpt.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <linux/blkpg.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef BLKPG_RESIZE_PARTITION
#define BLKPG_RESIZE_PARTITION 3
#endif

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>

namespace sipart {

namespace {

uint32_t crc32_table[256];
bool crc32_inited = false;

void init_crc32() {
    if (crc32_inited) return;
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int j = 0; j < 8; ++j) {
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        crc32_table[i] = c;
    }
    crc32_inited = true;
}

uint32_t compute_header_crc(const GptHeader& hdr) {
    GptHeader tmp = hdr;
    tmp.header_crc32 = 0;
    return crc32_ieee(&tmp, sizeof(GptHeader));
}

bool is_sig_valid(const GptHeader& hdr) {
    return std::memcmp(hdr.signature, "EFI PART", 8) == 0 && hdr.header_size == sizeof(GptHeader);
}

int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool dir_has_entries(const std::string& path) {
    DIR* d = opendir(path.c_str());
    if (!d) return false;
    bool found = false;
    while (struct dirent* ent = readdir(d)) {
        if (std::strcmp(ent->d_name, ".") != 0 && std::strcmp(ent->d_name, "..") != 0) {
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

std::string basename_of(const std::string& path) {
    size_t pos = path.find_last_of('/');
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

#pragma pack(push, 1)
struct BackupFileHeader {
    uint8_t  magic[8];        // "SIPARTBK"
    uint32_t version;         // 1
    uint32_t sector_size;
    uint64_t disk_sectors;
    uint8_t  disk_guid[16];
    GptHeader primary_hdr;
    uint32_t num_entries;
    uint32_t entry_size;
};
#pragma pack(pop)

}  // namespace

uint32_t crc32_ieee(const void* data, size_t len, uint32_t seed) {
    init_crc32();
    uint32_t c = ~seed;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < len; ++i) {
        c = crc32_table[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    }
    return ~c;
}

bool is_entry_empty(const GptEntry& e) {
    for (int i = 0; i < 16; ++i) {
        if (e.type_guid[i] != 0) return false;
    }
    return e.first_lba == 0 && e.last_lba == 0;
}

std::string entry_name_utf8(const GptEntry& e) {
    std::string out;
    out.reserve(36);
    for (int i = 0; i < 36; ++i) {
        uint16_t ch = e.name_utf16[i];
        if (ch == 0) break;
        if (ch < 0x80) {
            out.push_back(static_cast<char>(ch));
        } else if (ch < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (ch >> 6)));
            out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xE0 | (ch >> 12)));
            out.push_back(static_cast<char>(0x80 | ((ch >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
        }
    }
    return out;
}

void set_entry_name_ascii(GptEntry& e, const std::string& name) {
    std::memset(e.name_utf16, 0, sizeof(e.name_utf16));
    size_t n = name.size() < 35 ? name.size() : 35;
    for (size_t i = 0; i < n; ++i) {
        e.name_utf16[i] = static_cast<uint8_t>(name[i]);
    }
}

std::string format_guid(const uint8_t guid[16]) {
    char buf[64];
    std::snprintf(
        buf, sizeof(buf),
        "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
        guid[3], guid[2], guid[1], guid[0],
        guid[5], guid[4],
        guid[7], guid[6],
        guid[8], guid[9],
        guid[10], guid[11], guid[12], guid[13], guid[14], guid[15]
    );
    return std::string(buf);
}

bool parse_guid(const std::string& text, uint8_t out[16]) {
    std::string hex;
    hex.reserve(32);
    for (char c : text) {
        if (c == '-') continue;
        if (hex_val(c) < 0) return false;
        hex.push_back(c);
    }
    if (hex.size() != 32) return false;
    auto byte_at = [&](size_t idx) -> uint8_t {
        return static_cast<uint8_t>((hex_val(hex[idx * 2]) << 4) | hex_val(hex[idx * 2 + 1]));
    };
    out[0] = byte_at(3); out[1] = byte_at(2); out[2] = byte_at(1); out[3] = byte_at(0);
    out[4] = byte_at(5); out[5] = byte_at(4);
    out[6] = byte_at(7); out[7] = byte_at(6);
    for (size_t i = 8; i < 16; ++i) out[i] = byte_at(i);
    return true;
}

bool generate_uuid_v4(uint8_t out[16]) {
    int rfd = ::open("/dev/urandom", O_RDONLY);
    if (rfd < 0) return false;
    ssize_t n = ::read(rfd, out, 16);
    ::close(rfd);
    if (n != 16) return false;
    // RFC 4122 v4 in mixed-endian GPT layout: byte[7] holds version high nibble, byte[8] holds variant
    out[7] = static_cast<uint8_t>((out[7] & 0x0Fu) | 0x40u);
    out[8] = static_cast<uint8_t>((out[8] & 0x3Fu) | 0x80u);
    return true;
}

bool pread_all(int fd, void* buf, size_t len, uint64_t offset) {
    uint8_t* p = static_cast<uint8_t*>(buf);
    size_t done = 0;
    while (done < len) {
        ssize_t n = ::pread(fd, p + done, len - done, static_cast<off64_t>(offset + done));
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        done += static_cast<size_t>(n);
    }
    return true;
}

bool pwrite_all(int fd, const void* buf, size_t len, uint64_t offset) {
    const uint8_t* p = static_cast<const uint8_t*>(buf);
    size_t done = 0;
    while (done < len) {
        ssize_t n = ::pwrite(fd, p + done, len - done, static_cast<off64_t>(offset + done));
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        done += static_cast<size_t>(n);
    }
    return true;
}

bool has_slot(const std::vector<int>& slots, int s) {
    for (int x : slots) {
        if (x == s) return true;
    }
    return false;
}

bool has_ntfs3g_for_win(const std::string& base) {
    DIR* d = opendir("/proc");
    if (!d) return false;
    bool found = false;
    std::string node = base + "95";
    while (struct dirent* ent = readdir(d)) {
        if (!std::isdigit(static_cast<unsigned char>(ent->d_name[0]))) continue;
        std::string cmd_path = std::string("/proc/") + ent->d_name + "/cmdline";
        std::ifstream f(cmd_path, std::ios::binary);
        if (!f.is_open()) continue;
        std::string cmdline((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        for (char& c : cmdline) {
            if (c == '\0') c = ' ';
        }
        if (cmdline.find("ntfs-3g") != std::string::npos &&
            (cmdline.find("sicommander/windows") != std::string::npos ||
             cmdline.find("by-name/win") != std::string::npos ||
             cmdline.find(node) != std::string::npos)) {
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

bool notify_kernel_blkpg(const DiskContext& disk, const GptTable& old_tbl, const GptTable& new_tbl, std::string& err_out) {
    if (!disk.is_block_device) return true;
    auto do_op = [&](int op, int pno, uint64_t start_bytes, uint64_t len_bytes) -> bool {
        struct blkpg_partition part{};
        part.pno = pno;
        part.start = static_cast<long long>(start_bytes);
        part.length = static_cast<long long>(len_bytes);
        struct blkpg_ioctl_arg arg{};
        arg.op = op;
        arg.flags = 0;
        arg.datalen = sizeof(part);
        arg.data = &part;
        if (ioctl(disk.fd, BLKPG, &arg) != 0) {
            err_out = "BLKPG op=" + std::to_string(op) + " pno=" + std::to_string(pno) +
                      " failed: " + std::strerror(errno);
            return false;
        }
        return true;
    };

    const uint64_t ss = disk.sector_size;
    size_t count = std::min(old_tbl.entries.size(), new_tbl.entries.size());
    for (int slot : {92, 94, 95, 96, 97}) {
        if (static_cast<size_t>(slot) > count) continue;
        const auto& oe = old_tbl.entries[slot - 1];
        const auto& ne = new_tbl.entries[slot - 1];
        if (std::memcmp(&oe, &ne, sizeof(GptEntry)) == 0) continue;

        bool had_old = !is_entry_empty(oe);
        bool has_new = !is_entry_empty(ne);
        if (had_old && !has_new) {
            if (!do_op(BLKPG_DEL_PARTITION, slot, 0, 0)) return false;
        } else if (!had_old && has_new) {
            uint64_t len = (ne.last_lba - ne.first_lba + 1) * ss;
            if (!do_op(BLKPG_ADD_PARTITION, slot, ne.first_lba * ss, len)) return false;
        } else if (had_old && has_new) {
            uint64_t len = (ne.last_lba - ne.first_lba + 1) * ss;
            if (oe.first_lba == ne.first_lba) {
                if (!do_op(BLKPG_RESIZE_PARTITION, slot, ne.first_lba * ss, len)) return false;
            } else {
                if (!do_op(BLKPG_DEL_PARTITION, slot, 0, 0)) return false;
                if (!do_op(BLKPG_ADD_PARTITION, slot, ne.first_lba * ss, len)) return false;
            }
        }
    }
    return true;
}

ActiveMountReport check_slots_mounted(const std::string& device_path, const std::vector<int>& slots_1based) {
    ActiveMountReport rep;
    if (slots_1based.empty()) return rep;
    std::string base = basename_of(device_path);

    // 1. Check /proc/mounts for specified slots and their known mountpoints/by-name aliases
    std::ifstream mounts("/proc/mounts");
    if (mounts.is_open()) {
        std::string line;
        while (std::getline(mounts, line)) {
            std::istringstream iss(line);
            std::string src, mnt;
            if (!(iss >> src >> mnt)) continue;

            if (has_slot(slots_1based, 92) && (mnt == "/data" || src == "/dev/block/by-name/userdata")) {
                rep.blocked = true;
                rep.reasons.push_back(src + " -> " + mnt);
                continue;
            }
            if (has_slot(slots_1based, 94) && (mnt == "/mnt/sicommander/esp" || src == "/dev/block/by-name/esp")) {
                rep.blocked = true;
                rep.reasons.push_back(src + " -> " + mnt);
                continue;
            }
            if (has_slot(slots_1based, 95) &&
                (mnt == "/mnt/sicommander/windows" || src == "/dev/block/by-name/win" || src == "/dev/block/by-name/windows")) {
                rep.blocked = true;
                rep.reasons.push_back(src + " -> " + mnt);
                continue;
            }
            if (has_slot(slots_1based, 96) && src == "/dev/block/by-name/ios") {
                rep.blocked = true;
                rep.reasons.push_back(src + " -> " + mnt);
                continue;
            }
            if (has_slot(slots_1based, 97) && (mnt == "/mnt/sicommander/ubuntu" || src == "/dev/block/by-name/ubuntu")) {
                rep.blocked = true;
                rep.reasons.push_back(src + " -> " + mnt);
                continue;
            }
            for (int part : slots_1based) {
                std::string node = "/dev/block/" + base + std::to_string(part);
                if (src == node) {
                    rep.blocked = true;
                    rep.reasons.push_back(src + " -> " + mnt);
                }
            }
        }
    }

    // 2. Check /sys/block/<dev>/<dev><part>/holders for device-mapper (e.g. dm-8 -> sdc92)
    for (int part : slots_1based) {
        std::string holders = "/sys/block/" + base + "/" + base + std::to_string(part) + "/holders";
        if (dir_has_entries(holders)) {
            rep.blocked = true;
            rep.reasons.push_back("active dm-holder on " + base + std::to_string(part));
        }
    }

    // 3. Check running ntfs-3g daemons if slot 95 (win) is being modified
    if (has_slot(slots_1based, 95) && has_ntfs3g_for_win(base)) {
        rep.blocked = true;
        rep.reasons.push_back("active ntfs-3g daemon holding " + base + "95");
    }

    return rep;
}

ActiveMountReport check_managed_mounts(const std::string& device_path) {
    return check_slots_mounted(device_path, {92, 94, 95, 96, 97});
}

DiskContext::~DiskContext() {
    close();
}

void DiskContext::close() {
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

bool DiskContext::open(const std::string& dev_path, bool rw, uint32_t forced_sector_size, std::string& err) {
    close();
    path = dev_path;
    writable = rw;

    int flags = rw ? O_RDWR : O_RDONLY;
    fd = ::open(dev_path.c_str(), flags);
    if (fd < 0) {
        err = "Не удалось открыть " + dev_path + ": " + std::strerror(errno);
        return false;
    }

    struct stat st{};
    if (fstat(fd, &st) != 0) {
        err = "fstat не удался для " + dev_path + ": " + std::strerror(errno);
        close();
        return false;
    }

    is_block_device = S_ISBLK(st.st_mode);
    if (is_block_device) {
        int ss = 0;
        if (ioctl(fd, BLKSSZGET, &ss) == 0 && (ss == 512 || ss == 4096)) {
            sector_size = static_cast<uint32_t>(ss);
        } else {
            sector_size = forced_sector_size ? forced_sector_size : 4096;
        }
        uint64_t bytes = 0;
        if (ioctl(fd, BLKGETSIZE64, &bytes) != 0 || bytes == 0) {
            err = "BLKGETSIZE64 не удался для " + dev_path + ": " + std::strerror(errno);
            close();
            return false;
        }
        disk_bytes = bytes;
    } else {
        sector_size = forced_sector_size ? forced_sector_size : 4096;
        disk_bytes = static_cast<uint64_t>(st.st_size);
    }

    if (sector_size != 512 && sector_size != 4096) {
        err = "Неподдерживаемый размер сектора: " + std::to_string(sector_size) + " (ожидается 512 или 4096).";
        close();
        return false;
    }

    disk_sectors = disk_bytes / sector_size;
    if (disk_sectors < 64) {
        err = "Образ/диск слишком мал (" + std::to_string(disk_bytes) + " байт).";
        close();
        return false;
    }
    return true;
}

bool DiskContext::read_gpt(GptTable& out, std::string& err) const {
    out = GptTable{};
    std::vector<uint8_t> sec(sector_size);

    if (!pread_all(fd, sec.data(), sector_size, static_cast<uint64_t>(sector_size))) {
        err = "Не удалось прочитать Primary GPT header (LBA 1).";
        return false;
    }
    std::memcpy(&out.primary, sec.data(), sizeof(GptHeader));
    if (!is_sig_valid(out.primary)) {
        err = "Неверная сигнатура Primary GPT (ожидается 'EFI PART').";
        return false;
    }
    uint32_t calc_hdr_crc = compute_header_crc(out.primary);
    if (calc_hdr_crc != out.primary.header_crc32) {
        err = "Ошибка CRC32 Primary GPT header.";
        return false;
    }
    if (out.primary.part_entry_size != sizeof(GptEntry) || out.primary.num_part_entries == 0 || out.primary.num_part_entries > 512) {
        err = "Неподдерживаемый формат массива записей GPT (num=" +
              std::to_string(out.primary.num_part_entries) + ", sz=" +
              std::to_string(out.primary.part_entry_size) + ").";
        return false;
    }

    size_t array_bytes = static_cast<size_t>(out.primary.num_part_entries) * out.primary.part_entry_size;
    out.entries.resize(out.primary.num_part_entries);
    if (!pread_all(fd, out.entries.data(), array_bytes, out.primary.part_entry_lba * sector_size)) {
        err = "Не удалось прочитать таблицу разделов GPT.";
        return false;
    }

    uint32_t calc_arr_crc = crc32_ieee(out.entries.data(), array_bytes);
    if (calc_arr_crc != out.primary.part_array_crc32) {
        err = "Ошибка CRC32 таблицы разделов Primary GPT.";
        return false;
    }

    // Check Backup GPT (non-fatal if backup needs repair)
    uint64_t alt_lba = out.primary.alternate_lba;
    if (alt_lba > 1 && alt_lba < disk_sectors) {
        if (pread_all(fd, sec.data(), sector_size, alt_lba * sector_size)) {
            std::memcpy(&out.backup, sec.data(), sizeof(GptHeader));
            if (is_sig_valid(out.backup) && compute_header_crc(out.backup) == out.backup.header_crc32) {
                out.backup_valid = true;
            }
        }
    }
    return true;
}

bool DiskContext::write_gpt_and_reload(const GptTable& table, bool& blkrrpart_ok, std::string& warn, std::string& err, const GptTable* prev_table) const {
    blkrrpart_ok = false;
    if (!writable) {
        err = "Устройство открыто только для чтения.";
        return false;
    }

    const uint32_t num_entries = static_cast<uint32_t>(table.entries.size());
    const size_t array_bytes = static_cast<size_t>(num_entries) * sizeof(GptEntry);
    const uint64_t array_sectors = (array_bytes + sector_size - 1) / sector_size;
    const uint64_t array_padded_bytes = static_cast<size_t>(array_sectors) * sector_size;
    const uint32_t arr_crc = crc32_ieee(table.entries.data(), array_bytes);

    std::vector<uint8_t> array_buf(array_padded_bytes, 0);
    std::memcpy(array_buf.data(), table.entries.data(), array_bytes);

    const uint64_t alt_lba = disk_sectors - 1;
    const uint64_t backup_arr_lba = alt_lba - array_sectors;
    const uint64_t primary_arr_lba = 2;
    const uint64_t last_usable = backup_arr_lba - 1;

    GptHeader primary = table.primary;
    primary.my_lba = 1;
    primary.alternate_lba = alt_lba;
    primary.part_entry_lba = primary_arr_lba;
    primary.first_usable_lba = primary_arr_lba + array_sectors;
    primary.last_usable_lba = last_usable;
    primary.num_part_entries = num_entries;
    primary.part_entry_size = sizeof(GptEntry);
    primary.part_array_crc32 = arr_crc;
    primary.header_crc32 = 0;
    primary.header_crc32 = compute_header_crc(primary);

    GptHeader backup = primary;
    backup.my_lba = alt_lba;
    backup.alternate_lba = 1;
    backup.part_entry_lba = backup_arr_lba;
    backup.header_crc32 = 0;
    backup.header_crc32 = compute_header_crc(backup);

    std::vector<uint8_t> p_sec(sector_size, 0);
    std::vector<uint8_t> b_sec(sector_size, 0);
    std::memcpy(p_sec.data(), &primary, sizeof(GptHeader));
    std::memcpy(b_sec.data(), &backup, sizeof(GptHeader));

    // Write Backup GPT first (UEFI safer order)
    if (!pwrite_all(fd, array_buf.data(), array_buf.size(), backup_arr_lba * sector_size) ||
        !pwrite_all(fd, b_sec.data(), b_sec.size(), alt_lba * sector_size)) {
        err = "Ошибка записи Backup GPT: " + std::string(std::strerror(errno));
        return false;
    }
    ::fsync(fd);

    // Write Primary GPT
    if (!pwrite_all(fd, array_buf.data(), array_buf.size(), primary_arr_lba * sector_size) ||
        !pwrite_all(fd, p_sec.data(), p_sec.size(), 1ULL * sector_size)) {
        err = "Ошибка записи Primary GPT: " + std::string(std::strerror(errno));
        return false;
    }
    ::fsync(fd);

    // Read-back verify both headers & array CRC32
    GptTable verify;
    if (!read_gpt(verify, err)) {
        err = "ОШИБКА ВЕРИФИКАЦИИ ПОСЛЕ ЗАПИСИ GPT: " + err;
        return false;
    }
    if (!verify.backup_valid || verify.backup.part_array_crc32 != arr_crc || verify.primary.part_array_crc32 != arr_crc) {
        err = "ОШИБКА ВЕРИФИКАЦИИ: не совпал CRC32 после записи Primary/Backup GPT.";
        return false;
    }

    if (is_block_device) {
        if (ioctl(fd, BLKRRPART) == 0) {
            blkrrpart_ok = true;
        } else {
            int rr_errno = errno;
            if (prev_table != nullptr) {
                std::string blkpg_err;
                if (notify_kernel_blkpg(*this, *prev_table, table, blkpg_err)) {
                    blkrrpart_ok = true;
                    warn.clear();
                } else {
                    warn = "BLKRRPART (" + std::string(std::strerror(rr_errno)) + ") и BLKPG (" + blkpg_err +
                           ") — перезагрузите recovery/телефон, чтобы ядро обновило таблицу разделов.";
                }
            } else {
                warn = "BLKRRPART вернул предупреждение (" + std::string(std::strerror(rr_errno)) +
                       "). Перезагрузите recovery, чтобы ядро обновило таблицу разделов.";
            }
        }
    } else {
        blkrrpart_ok = true;
    }

    return true;
}

bool DiskContext::save_backup(const GptTable& table, const std::string& backup_path, std::string& err) const {
    if (backup_path.empty()) {
        err = "[БЛОКИРОВКА БЕЗОПАСНОСТИ] Пустой путь для файла бэкапа GPT.";
        return false;
    }
    if (backup_path == "/dev" || backup_path.rfind("/dev/", 0) == 0 || backup_path == path) {
        err = "[БЛОКИРОВКА БЕЗОПАСНОСТИ] Запрещено сохранять бэкап GPT в '" + backup_path +
              "' (устройство /dev/* или открытый диск/образ).";
        return false;
    }

    struct stat disk_st{};
    const bool have_disk_st = (fd >= 0 && ::fstat(fd, &disk_st) == 0);

    struct stat pre_st{};
    if (::stat(backup_path.c_str(), &pre_st) == 0) {
        if (!S_ISREG(pre_st.st_mode)) {
            err = "[БЛОКИРОВКА БЕЗОПАСНОСТИ] Целевой путь '" + backup_path +
                  "' не является обычным файлом (устройство/каталог/FIFO/сокет).";
            return false;
        }
        if (have_disk_st && pre_st.st_dev == disk_st.st_dev && pre_st.st_ino == disk_st.st_ino) {
            err = "[БЛОКИРОВКА БЕЗОПАСНОСТИ] Целевой путь '" + backup_path +
                  "' совпадает с открытым диском/образом!";
            return false;
        }
    }

    BackupFileHeader bh{};
    std::memcpy(bh.magic, "SIPARTBK", 8);
    bh.version = 1;
    bh.sector_size = sector_size;
    bh.disk_sectors = disk_sectors;
    std::memcpy(bh.disk_guid, table.primary.disk_guid, 16);
    bh.primary_hdr = table.primary;
    bh.num_entries = static_cast<uint32_t>(table.entries.size());
    bh.entry_size = sizeof(GptEntry);

    std::vector<uint8_t> payload;
    size_t entries_bytes = static_cast<size_t>(bh.num_entries) * sizeof(GptEntry);
    payload.resize(sizeof(BackupFileHeader) + entries_bytes + sizeof(uint32_t));
    std::memcpy(payload.data(), &bh, sizeof(BackupFileHeader));
    std::memcpy(payload.data() + sizeof(BackupFileHeader), table.entries.data(), entries_bytes);
    uint32_t file_crc = crc32_ieee(payload.data(), sizeof(BackupFileHeader) + entries_bytes);
    std::memcpy(payload.data() + sizeof(BackupFileHeader) + entries_bytes, &file_crc, sizeof(uint32_t));

    int bfd = ::open(backup_path.c_str(), O_WRONLY | O_CREAT, 0644);
    if (bfd < 0) {
        err = "Не удалось создать файл бэкапа '" + backup_path + "': " + std::strerror(errno);
        return false;
    }

    struct stat opened_st{};
    if (::fstat(bfd, &opened_st) != 0) {
        int saved_errno = errno;
        ::close(bfd);
        err = "[БЛОКИРОВКА БЕЗОПАСНОСТИ] Не удалось проверить файл бэкапа '" + backup_path + "': " +
              std::strerror(saved_errno);
        return false;
    }
    if (!S_ISREG(opened_st.st_mode)) {
        ::close(bfd);
        err = "[БЛОКИРОВКА БЕЗОПАСНОСТИ] Открытый дескриптор '" + backup_path +
              "' не является обычным файлом — запись отменена!";
        return false;
    }
    if (have_disk_st && opened_st.st_dev == disk_st.st_dev && opened_st.st_ino == disk_st.st_ino) {
        ::close(bfd);
        err = "[БЛОКИРОВКА БЕЗОПАСНОСТИ] Открытый файл бэкапа '" + backup_path +
              "' совпадает с открытым диском/образом — запись отменена!";
        return false;
    }

    if (::ftruncate(bfd, 0) != 0) {
        int saved_errno = errno;
        ::close(bfd);
        err = "Ошибка очистки файла бэкапа '" + backup_path + "': " + std::strerror(saved_errno);
        return false;
    }

    bool ok = pwrite_all(bfd, payload.data(), payload.size(), 0);
    if (ok) ::fsync(bfd);
    ::close(bfd);
    if (!ok) {
        err = "Ошибка записи бэкапа '" + backup_path + "': " + std::strerror(errno);
        return false;
    }
    return true;
}

bool DiskContext::load_and_verify_backup(const std::string& backup_path, GptTable& out_table, std::string& err) const {
    int bfd = ::open(backup_path.c_str(), O_RDONLY);
    if (bfd < 0) {
        err = "Не удалось открыть бэкап '" + backup_path + "': " + std::strerror(errno);
        return false;
    }
    struct stat st{};
    if (fstat(bfd, &st) != 0 || static_cast<size_t>(st.st_size) < sizeof(BackupFileHeader) + sizeof(uint32_t)) {
        ::close(bfd);
        err = "Файл бэкапа повреждён или слишком мал.";
        return false;
    }
    std::vector<uint8_t> data(static_cast<size_t>(st.st_size));
    bool read_ok = pread_all(bfd, data.data(), data.size(), 0);
    ::close(bfd);
    if (!read_ok) {
        err = "Ошибка чтения бэкапа.";
        return false;
    }

    size_t body_len = data.size() - sizeof(uint32_t);
    uint32_t stored_crc = 0;
    std::memcpy(&stored_crc, data.data() + body_len, sizeof(uint32_t));
    if (crc32_ieee(data.data(), body_len) != stored_crc) {
        err = "Ошибка CRC32 файла бэкапа GPT!";
        return false;
    }

    BackupFileHeader bh{};
    std::memcpy(&bh, data.data(), sizeof(BackupFileHeader));
    if (std::memcmp(bh.magic, "SIPARTBK", 8) != 0 || bh.version != 1) {
        err = "Неверный формат файла бэкапа GPT.";
        return false;
    }
    if (bh.sector_size != sector_size || bh.disk_sectors != disk_sectors) {
        err = "Бэкап не подходит к этому диску (не совпал размер/сектор).";
        return false;
    }

    GptTable current;
    if (!read_gpt(current, err)) return false;
    if (std::memcmp(current.primary.disk_guid, bh.disk_guid, 16) != 0) {
        err = "Бэкап от другого диска (не совпал Disk GUID)!";
        return false;
    }

    size_t entries_bytes = static_cast<size_t>(bh.num_entries) * sizeof(GptEntry);
    if (bh.entry_size != sizeof(GptEntry) || sizeof(BackupFileHeader) + entries_bytes != body_len) {
        err = "Несогласованный размер таблицы записей в бэкапе.";
        return false;
    }

    out_table = GptTable{};
    out_table.primary = bh.primary_hdr;
    out_table.entries.resize(bh.num_entries);
    std::memcpy(out_table.entries.data(), data.data() + sizeof(BackupFileHeader), entries_bytes);
    return true;
}

}  // namespace sipart
