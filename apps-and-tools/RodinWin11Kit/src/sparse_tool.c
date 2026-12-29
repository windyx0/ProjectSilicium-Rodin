#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/fs.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAGIC "RWINSP01"
#define MAGIC_LEN 8
#define READ_BUF_SIZE (4U * 1024U * 1024U)
#define SCAN_BLOCK_SIZE (64U * 1024U)
#define ZERO_BUF_SIZE (1024U * 1024U)

static void put_u32_le(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFFU);
    dst[1] = (uint8_t)((v >> 8) & 0xFFU);
    dst[2] = (uint8_t)((v >> 16) & 0xFFU);
    dst[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static void put_u64_le(uint8_t *dst, uint64_t v) {
    for (int i = 0; i < 8; i++) {
        dst[i] = (uint8_t)((v >> (8 * i)) & 0xFFU);
    }
}

static uint32_t get_u32_le(const uint8_t *src) {
    return ((uint32_t)src[0]) |
           ((uint32_t)src[1] << 8) |
           ((uint32_t)src[2] << 16) |
           ((uint32_t)src[3] << 24);
}

static uint64_t get_u64_le(const uint8_t *src) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) {
        v = (v << 8) | (uint64_t)src[i];
    }
    return v;
}

static int read_full(int fd, void *buf, size_t len) {
    uint8_t *p = (uint8_t *)buf;
    size_t done = 0;
    while (done < len) {
        ssize_t r = read(fd, p + done, len - done);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (r == 0) {
            return (done == 0) ? 1 : -1; /* 1 = clean EOF at boundary */
        }
        done += (size_t)r;
    }
    return 0;
}

static int write_full(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t done = 0;
    while (done < len) {
        ssize_t w = write(fd, p + done, len - done);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        done += (size_t)w;
    }
    return 0;
}

static int pwrite_full(int fd, const void *buf, size_t len, uint64_t offset) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t done = 0;
    while (done < len) {
        ssize_t w = pwrite(fd, p + done, len - done, (off_t)(offset + done));
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        done += (size_t)w;
    }
    return 0;
}

static int get_target_size(int fd, uint64_t *out_size) {
    struct stat st;
    if (fstat(fd, &st) != 0) return -1;
    if (S_ISBLK(st.st_mode)) {
        uint64_t sz = 0;
        if (ioctl(fd, BLKGETSIZE64, &sz) != 0) return -1;
        *out_size = sz;
        return 0;
    }
    if (st.st_size < 0) return -1;
    *out_size = (uint64_t)st.st_size;
    return 0;
}

static int is_nonzero_block(const uint8_t *buf, size_t len) {
    const uint64_t *p64 = (const uint64_t *)buf;
    size_t n64 = len / sizeof(uint64_t);
    uint64_t acc = 0;
    for (size_t i = 0; i < n64; i++) {
        acc |= p64[i];
    }
    if (acc != 0) return 1;
    for (size_t i = n64 * sizeof(uint64_t); i < len; i++) {
        if (buf[i] != 0) return 1;
    }
    return 0;
}

static int zero_range(int fd, const uint8_t *zbuf, uint64_t start, uint64_t end) {
    uint64_t pos = start;
    while (pos < end) {
        uint64_t rem = end - pos;
        size_t chunk = (rem > ZERO_BUF_SIZE) ? ZERO_BUF_SIZE : (size_t)rem;
        if (pwrite_full(fd, zbuf, chunk, pos) != 0) return -1;
        pos += chunk;
    }
    return 0;
}

static int cmd_dump(const char *path) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        fprintf(stderr, "[sparse_tool] open(%s) failed: %s\n", path, strerror(errno));
        return 1;
    }

    uint64_t total_size = 0;
    if (get_target_size(fd, &total_size) != 0) {
        fprintf(stderr, "[sparse_tool] failed to query size of %s: %s\n", path, strerror(errno));
        close(fd);
        return 1;
    }

    uint8_t *buf = (uint8_t *)aligned_alloc(4096, READ_BUF_SIZE);
    if (!buf) {
        fprintf(stderr, "[sparse_tool] OOM\n");
        close(fd);
        return 1;
    }

    uint8_t hdr[16];
    memcpy(hdr, MAGIC, MAGIC_LEN);
    put_u64_le(hdr + 8, total_size);
    if (write_full(STDOUT_FILENO, hdr, sizeof(hdr)) != 0) {
        fprintf(stderr, "[sparse_tool] header write failed: %s\n", strerror(errno));
        free(buf);
        close(fd);
        return 1;
    }

    uint64_t offset = 0;
    uint64_t sent_bytes = 0;
    uint64_t next_log = (2ULL * 1024ULL * 1024ULL * 1024ULL);

    while (offset < total_size) {
        uint64_t rem = total_size - offset;
        size_t want = (rem > READ_BUF_SIZE) ? READ_BUF_SIZE : (size_t)rem;
        size_t got = 0;
        while (got < want) {
            ssize_t r = read(fd, buf + got, want - got);
            if (r < 0) {
                if (errno == EINTR) continue;
                fprintf(stderr, "[sparse_tool] read error at %" PRIu64 ": %s\n",
                        offset + got, strerror(errno));
                free(buf);
                close(fd);
                return 1;
            }
            if (r == 0) break;
            got += (size_t)r;
        }
        if (got == 0) break;

        size_t pos = 0;
        while (pos < got) {
            /* Coalesce contiguous non-zero 64 KiB subblocks inside this read buffer */
            size_t sub = got - pos;
            if (sub > SCAN_BLOCK_SIZE) sub = SCAN_BLOCK_SIZE;
            if (!is_nonzero_block(buf + pos, sub)) {
                pos += sub;
                continue;
            }
            size_t run_start = pos;
            pos += sub;
            while (pos < got) {
                size_t nsub = got - pos;
                if (nsub > SCAN_BLOCK_SIZE) nsub = SCAN_BLOCK_SIZE;
                if (!is_nonzero_block(buf + pos, nsub)) break;
                pos += nsub;
            }
            size_t run_len = pos - run_start;
            uint8_t chdr[12];
            put_u64_le(chdr, offset + run_start);
            put_u32_le(chdr + 8, (uint32_t)run_len);
            if (write_full(STDOUT_FILENO, chdr, sizeof(chdr)) != 0 ||
                write_full(STDOUT_FILENO, buf + run_start, run_len) != 0) {
                fprintf(stderr, "[sparse_tool] stream write error: %s\n", strerror(errno));
                free(buf);
                close(fd);
                return 1;
            }
            sent_bytes += run_len;
        }

        offset += got;
        if (offset >= next_log || offset == total_size) {
            fprintf(stderr, "[sparse_tool] scanned %.2f / %.2f GiB, sent %.2f MiB (%.1f%%)\n",
                    (double)offset / (1024.0 * 1024.0 * 1024.0),
                    (double)total_size / (1024.0 * 1024.0 * 1024.0),
                    (double)sent_bytes / (1024.0 * 1024.0),
                    total_size ? (100.0 * (double)offset / (double)total_size) : 100.0);
            next_log += (2ULL * 1024ULL * 1024ULL * 1024ULL);
        }
    }

    uint8_t eof_rec[12] = {0};
    if (write_full(STDOUT_FILENO, eof_rec, sizeof(eof_rec)) != 0) {
        fprintf(stderr, "[sparse_tool] failed to write EOF sentinel: %s\n", strerror(errno));
        free(buf);
        close(fd);
        return 1;
    }

    free(buf);
    close(fd);
    return 0;
}

static int cmd_write_target_fd(int in_fd, const char *path, int zero_gaps) {
    uint8_t hdr[16];
    if (read_full(in_fd, hdr, sizeof(hdr)) != 0) {
        fprintf(stderr, "[sparse_tool] failed to read stream header\n");
        return 1;
    }
    if (memcmp(hdr, MAGIC, MAGIC_LEN) != 0) {
        fprintf(stderr, "[sparse_tool] invalid stream magic\n");
        return 1;
    }
    uint64_t total_size = get_u64_le(hdr + 8);

    int flags = zero_gaps ? O_WRONLY : (O_CREAT | O_TRUNC | O_WRONLY);
    int fd = open(path, flags, 0644);
    if (fd < 0) {
        fprintf(stderr, "[sparse_tool] open(%s) failed: %s\n", path, strerror(errno));
        return 1;
    }

    if (zero_gaps) {
        uint64_t target_size = 0;
        if (get_target_size(fd, &target_size) != 0) {
            fprintf(stderr, "[sparse_tool] failed to query target size for %s: %s\n", path, strerror(errno));
            close(fd);
            return 1;
        }
        if (target_size < total_size) {
            fprintf(stderr, "[sparse_tool] target %s too small (%" PRIu64 " < %" PRIu64 ")\n",
                    path, target_size, total_size);
            close(fd);
            return 1;
        }
    } else {
        if (ftruncate(fd, (off_t)total_size) != 0) {
            fprintf(stderr, "[sparse_tool] ftruncate(%s, %" PRIu64 ") failed: %s\n",
                    path, total_size, strerror(errno));
            close(fd);
            return 1;
        }
    }

    uint8_t *buf = (uint8_t *)malloc(READ_BUF_SIZE);
    uint8_t *zbuf = zero_gaps ? (uint8_t *)calloc(1, ZERO_BUF_SIZE) : NULL;
    if (!buf || (zero_gaps && !zbuf)) {
        fprintf(stderr, "[sparse_tool] OOM\n");
        free(buf);
        free(zbuf);
        close(fd);
        return 1;
    }

    uint64_t prev_end = 0;
    uint64_t written_data = 0;
    uint64_t zeroed_bytes = 0;
    int saw_eof = 0;

    for (;;) {
        uint8_t chdr[12];
        int rc = read_full(in_fd, chdr, sizeof(chdr));
        if (rc != 0) {
            fprintf(stderr, "[sparse_tool] unexpected EOF before end-of-stream sentinel\n");
            break;
        }
        uint64_t off = get_u64_le(chdr);
        uint32_t len = get_u32_le(chdr + 8);

        if (len == 0 && off == 0) {
            saw_eof = 1;
            break;
        }
        if (len == 0 || len > READ_BUF_SIZE || off > total_size || len > total_size - off || off < prev_end) {
            fprintf(stderr, "[sparse_tool] corrupt chunk off=%" PRIu64 " len=%u total=%" PRIu64 " prev=%" PRIu64 "\n",
                    off, len, total_size, prev_end);
            break;
        }
        if (read_full(in_fd, buf, len) != 0) {
            fprintf(stderr, "[sparse_tool] truncated chunk payload at %" PRIu64 "\n", off);
            break;
        }
        if (zero_gaps && off > prev_end) {
            if (zero_range(fd, zbuf, prev_end, off) != 0) {
                fprintf(stderr, "[sparse_tool] zero_range failed at %" PRIu64 ": %s\n", prev_end, strerror(errno));
                break;
            }
            zeroed_bytes += (off - prev_end);
        }
        if (pwrite_full(fd, buf, len, off) != 0) {
            fprintf(stderr, "[sparse_tool] pwrite failed at %" PRIu64 ": %s\n", off, strerror(errno));
            break;
        }
        prev_end = off + len;
        written_data += len;
    }

    if (saw_eof && zero_gaps && prev_end < total_size) {
        if (zero_range(fd, zbuf, prev_end, total_size) != 0) {
            fprintf(stderr, "[sparse_tool] trailing zero_range failed: %s\n", strerror(errno));
            saw_eof = 0;
        } else {
            zeroed_bytes += (total_size - prev_end);
        }
    }

    if (saw_eof && fsync(fd) != 0) {
        fprintf(stderr, "[sparse_tool] warning: fsync failed: %s\n", strerror(errno));
    }

    free(buf);
    free(zbuf);
    close(fd);

    if (!saw_eof) return 1;

    fprintf(stderr, "[sparse_tool] %s complete: data=%.2f MiB, gap_zeros=%.2f MiB, virtual=%.2f GiB\n",
            zero_gaps ? "restore" : "unpack",
            (double)written_data / (1024.0 * 1024.0),
            (double)zeroed_bytes / (1024.0 * 1024.0),
            (double)total_size / (1024.0 * 1024.0 * 1024.0));
    return 0;
}

static int cmd_restore_tcp(const char *port_str, const char *path) {
    char *endp = NULL;
    long port_l = strtol(port_str, &endp, 10);
    if (!port_str[0] || !endp || *endp != '\0' || port_l < 1 || port_l > 65535) {
        fprintf(stderr, "[sparse_tool] invalid TCP port: %s\n", port_str);
        return 2;
    }

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        fprintf(stderr, "[sparse_tool] socket failed: %s\n", strerror(errno));
        return 1;
    }
    int yes = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port_l);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        fprintf(stderr, "[sparse_tool] bind(127.0.0.1:%ld) failed: %s\n", port_l, strerror(errno));
        close(srv);
        return 1;
    }
    if (listen(srv, 1) != 0) {
        fprintf(stderr, "[sparse_tool] listen failed: %s\n", strerror(errno));
        close(srv);
        return 1;
    }

    fprintf(stderr, "[sparse_tool] listening on 127.0.0.1:%ld for %s...\n", port_l, path);
    int cfd = accept(srv, NULL, NULL);
    if (cfd < 0) {
        fprintf(stderr, "[sparse_tool] accept failed: %s\n", strerror(errno));
        close(srv);
        return 1;
    }
    close(srv);

    int rc = cmd_write_target_fd(cfd, path, 1);
    if (rc == 0) {
        (void)write_full(cfd, "OK\n", 3);
    }
    close(cfd);
    return rc;
}

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "dump") == 0) return cmd_dump(argv[2]);
    if (argc == 3 && strcmp(argv[1], "unpack") == 0) return cmd_write_target_fd(STDIN_FILENO, argv[2], 0);
    if (argc == 3 && strcmp(argv[1], "restore") == 0) return cmd_write_target_fd(STDIN_FILENO, argv[2], 1);
    if (argc == 4 && strcmp(argv[1], "restore-tcp") == 0) return cmd_restore_tcp(argv[2], argv[3]);

    fprintf(stderr, "Usage:\n  %s dump <block_dev_or_file>\n  %s unpack <out_sparse_file>\n  %s restore <target_block_dev>\n  %s restore-tcp <port> <target_block_dev>\n",
            argv[0], argv[0], argv[0], argv[0]);
    return 2;
}
