#ifndef _WDB_PROTO_H_
#define _WDB_PROTO_H_

#include <stdint.h>

#define WDB_MAGIC               0x31424457u  /* "WDB1" LE */
#define WDB_VERSION             1u
#define WDB_MAX_PAYLOAD         61440u       /* 60 KB chunk */
#define WDB_HEADER_SIZE         24u

/* Flags */
#define WDB_FLAG_MORE           0x0001u
#define WDB_FLAG_END            0x0002u
#define WDB_FLAG_ERR            0x0004u

/* Commands (PC -> Phone) */
#define WDB_CMD_PING            0x0001u
#define WDB_CMD_INFO            0x0002u

#define WDB_CMD_EXEC            0x0010u  /* arg0: 0=cmd, 1=powershell */
#define WDB_CMD_SHELL_START     0x0011u  /* arg0: 0=cmd, 1=powershell */
#define WDB_CMD_SHELL_STDIN     0x0012u
#define WDB_CMD_SHELL_STDOUT    0x0013u  /* Phone -> PC async */
#define WDB_CMD_SHELL_CLOSE     0x0014u

#define WDB_CMD_DRIVES          0x0020u
#define WDB_CMD_LS              0x0021u
#define WDB_CMD_STAT            0x0022u
#define WDB_CMD_MKDIR           0x0023u
#define WDB_CMD_RM              0x0024u  /* arg0: 1=recursive */
#define WDB_CMD_RENAME          0x0025u  /* payload: old\0new */

#define WDB_CMD_PULL            0x0030u  /* payload: remote path */
#define WDB_CMD_PUSH_BEGIN      0x0031u  /* payload: remote path */
#define WDB_CMD_PUSH_DATA       0x0032u  /* payload: chunk bytes */
#define WDB_CMD_PUSH_END        0x0033u  /* payload: optional 32B expected sha256 */

#define WDB_CMD_SCREENSHOT      0x0040u

#define WDB_CMD_USB_MODE        0x0050u  /* arg0: 0=device/wdb, 1=host/otg */
#define WDB_CMD_REBOOT          0x0051u  /* arg0: 0=reboot, 1=shutdown */

/* Responses (Phone -> PC) */
#define WDB_RSP_OK              0x8000u
#define WDB_RSP_DATA            0x8001u
#define WDB_RSP_ERR             0x8002u

#pragma pack(push, 1)
typedef struct _WDB_HEADER {
    uint32_t magic;      /* WDB_MAGIC */
    uint16_t cmd;        /* Command or Response */
    uint16_t flags;      /* WDB_FLAG_* */
    uint32_t seq;        /* Sequence ID */
    uint32_t len;        /* Payload length (<= WDB_MAX_PAYLOAD) */
    uint32_t arg0;       /* Command-specific (exit code, mode, recursive) */
    uint32_t crc32;      /* IEEE CRC-32 of payload (0 if len==0) */
} WDB_HEADER;
#pragma pack(pop)

#ifdef __cplusplus
static_assert(sizeof(WDB_HEADER) == WDB_HEADER_SIZE, "WDB_HEADER must be 24 bytes");
#else
_Static_assert(sizeof(WDB_HEADER) == WDB_HEADER_SIZE, "WDB_HEADER must be 24 bytes");
#endif

static inline uint32_t wdb_crc32(const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = -(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

#endif /* _WDB_PROTO_H_ */
