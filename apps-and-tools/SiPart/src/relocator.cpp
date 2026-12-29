#include "relocator.hpp"

#include "gpt.hpp"

#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace sipart {

namespace {

std::string find_tool(const std::vector<const char*>& names) {
    const char* dirs[] = {"/sbin", "/system/bin", "/system_ext/bin", "/vendor/bin", "/usr/bin", "/usr/sbin"};
    for (const char* name : names) {
        for (const char* dir : dirs) {
            std::string p = std::string(dir) + "/" + name;
            if (::access(p.c_str(), X_OK) == 0) return p;
        }
    }
    return "";
}

std::string partition_node_for(const std::string& disk_path, int slot_1based) {
    return disk_path + std::to_string(slot_1based);
}

int run_exec(const std::vector<std::string>& args) {
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);

    pid_t pid = ::fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        ::execv(argv[0], argv.data());
        ::_exit(127);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return -1;
}

}  // namespace

bool relocate_partition_data(int fd, uint32_t sector_size, const MoveOp& op, std::string& err) {
    if (op.sectors == 0 || op.src_lba == op.dst_lba) return true;

    constexpr size_t kChunkBytes = 8 * 1024 * 1024;
    void* raw = nullptr;
    if (posix_memalign(&raw, 4096, kChunkBytes) != 0 || !raw) {
        err = "Не удалось выделить буфер 8 MiB для переноса данных.";
        return false;
    }
    uint8_t* buf = static_cast<uint8_t*>(raw);

    const uint64_t total_bytes = op.sectors * sector_size;
    const uint64_t src_base = op.src_lba * sector_size;
    const uint64_t dst_base = op.dst_lba * sector_size;

    uint64_t done = 0;
    auto t0 = std::chrono::steady_clock::now();
    auto last_print = t0;

    auto print_progress = [&](bool final_line) {
        auto now = std::chrono::steady_clock::now();
        double elapsed = std::chrono::duration<double>(now - t0).count();
        double mbps = (elapsed > 0.01) ? (static_cast<double>(done) / (1024.0 * 1024.0)) / elapsed : 0.0;
        int pct = static_cast<int>((done * 100ULL) / total_bytes);
        std::printf("\r  [%s] %s / %s (%d%%) • %.0f MB/s%s",
                    op.name.c_str(),
                    format_bytes_human(done).c_str(),
                    format_bytes_human(total_bytes).c_str(),
                    pct, mbps,
                    final_line ? "\n" : "   ");
        std::fflush(stdout);
    };

    bool ok = true;
    while (done < total_bytes) {
        size_t chunk = static_cast<size_t>(std::min<uint64_t>(kChunkBytes, total_bytes - done));
        uint64_t off = op.backward ? (total_bytes - done - chunk) : done;

        if (!pread_all(fd, buf, chunk, src_base + off)) {
            err = "Ошибка чтения при переносе '" + op.name + "': " + std::strerror(errno);
            ok = false;
            break;
        }
        if (!pwrite_all(fd, buf, chunk, dst_base + off)) {
            err = "Ошибка записи при переносе '" + op.name + "': " + std::strerror(errno);
            ok = false;
            break;
        }
        done += chunk;

        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last_print).count() >= 250) {
            print_progress(false);
            last_print = now;
        }
    }

    if (ok) {
        ::fsync(fd);
        print_progress(true);
    } else {
        std::printf("\n");
    }

    std::free(raw);
    return ok;
}

bool run_fs_tool(const std::string& disk_path, const std::string& action, int slot_1based, std::string& err) {
    std::string node = partition_node_for(disk_path, slot_1based);
    std::vector<std::string> cmd;

    if (action == "esp") {
        std::string tool = find_tool({"mkfs.fat", "mkfs.vfat", "newfs_msdos"});
        if (tool.empty()) {
            err = "Не найден mkfs.fat / mkfs.vfat в recovery.";
            return false;
        }
        cmd = {tool, "-F", "32", "-n", "ESP", node};
    } else if (action == "win") {
        std::string tool = find_tool({"mkfs.ntfs", "mkntfs"});
        if (tool.empty()) {
            err = "Не найден mkfs.ntfs в recovery.";
            return false;
        }
        cmd = {tool, "-f", "-L", "Windows", node};
    } else if (action == "ubuntu") {
        std::string tool = find_tool({"mkfs.ext4", "mke2fs"});
        if (tool.empty()) {
            err = "Не найден mkfs.ext4 в recovery.";
            return false;
        }
        cmd = {tool, "-F", "-L", "ubuntu", node};
    } else if (action == "grow-userdata") {
        std::string tool = find_tool({"resize.f2fs"});
        if (tool.empty()) {
            err = "Не найден resize.f2fs в recovery.";
            return false;
        }
        cmd = {tool, node};
    } else if (action == "grow-ubuntu") {
        std::string tool = find_tool({"resize2fs"});
        if (tool.empty()) {
            err = "Не найден resize2fs в recovery.";
            return false;
        }
        cmd = {tool, node};
    } else {
        err = "Неизвестная операция ФС: " + action;
        return false;
    }

    int rc = run_exec(cmd);
    if (rc != 0) {
        err = "Утилита " + cmd[0] + " завершилась с кодом " + std::to_string(rc);
        return false;
    }
    return true;
}

}  // namespace sipart
