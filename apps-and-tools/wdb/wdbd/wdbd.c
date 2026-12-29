#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wtsapi32.h>
#include <bcrypt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wdb_proto.h>
#include <wdb_ioctl.h>

#define WDB_SERVICE_NAME    L"WdbDaemon"
#define WDB_LOG_PATH        L"C:\\ProgramData\\WDB\\wdbd.log"
#define WDB_SHOT_TMP_PATH   L"C:\\ProgramData\\WDB\\wdb_shot_tmp.png"

static SERVICE_STATUS        g_SvcStatus;
static SERVICE_STATUS_HANDLE g_SvcStatusHandle = NULL;
static volatile LONG         g_Stop = 0;
static BOOLEAN               g_ConsoleMode = FALSE;

static HANDLE           g_Dev = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_TxLock;
static CRITICAL_SECTION g_LogLock;
static uint8_t         *g_RxPayload = NULL;

/* Push transfer state */
static HANDLE           g_PushFile = INVALID_HANDLE_VALUE;
static wchar_t          g_PushPath[MAX_PATH * 2];
static BCRYPT_ALG_HANDLE  g_ShaAlg = NULL;
static BCRYPT_HASH_HANDLE g_PushHash = NULL;
static uint8_t         *g_PushHashObj = NULL;
static DWORD            g_HashObjLen = 0;
static uint64_t         g_PushBytes = 0;

/* Interactive shell state */
static CRITICAL_SECTION g_ShellLock;
static HANDLE           g_ShellProc = NULL;
static HANDLE           g_ShellStdinWr = NULL;
static HANDLE           g_ShellStdoutRd = NULL;
static HANDLE           g_ShellThread = NULL;
static uint32_t         g_ShellSeq = 0;
static volatile LONG    g_ShellRunning = 0;

static void wdb_log(const char *fmt, ...) {
    char buf[1024];
    SYSTEMTIME st;
    GetLocalTime(&st);
    int n = snprintf(buf, sizeof(buf), "[%02u:%02u:%02u.%03u] ",
                     st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    if (n > 0 && n < (int)sizeof(buf) - 3) {
        n += vsnprintf(buf + n, sizeof(buf) - (size_t)n - 2, fmt, ap);
    }
    va_end(ap);
    if (n < 0) n = 0;
    if (n > (int)sizeof(buf) - 2) n = (int)sizeof(buf) - 2;
    buf[n++] = '\r';
    buf[n++] = '\n';
    buf[n] = '\0';

    EnterCriticalSection(&g_LogLock);
    if (g_ConsoleMode) {
        fwrite(buf, 1, (size_t)n, stdout);
        fflush(stdout);
    }
    HANDLE h = CreateFileW(WDB_LOG_PATH, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER sz;
        if (GetFileSizeEx(h, &sz) && sz.QuadPart > (2 * 1024 * 1024)) {
            CloseHandle(h);
            h = CreateFileW(WDB_LOG_PATH, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        }
        if (h != INVALID_HANDLE_VALUE) {
            DWORD w = 0;
            WriteFile(h, buf, (DWORD)n, &w, NULL);
            CloseHandle(h);
        }
    }
    LeaveCriticalSection(&g_LogLock);
}

/* UTF-8 <-> UTF-16 helpers */
static int utf8_to_wide(const char *s, int slen, wchar_t *out, int outCap) {
    if (!s || slen == 0) {
        if (outCap > 0) out[0] = 0;
        return 0;
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, s, slen, out, outCap - 1);
    if (n <= 0) {
        if (outCap > 0) out[0] = 0;
        return -1;
    }
    out[n] = 0;
    return n;
}

static int wide_to_utf8(const wchar_t *w, char *out, int outCap) {
    if (!w || w[0] == 0) {
        if (outCap > 0) out[0] = 0;
        return 0;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, outCap, NULL, NULL);
    if (n <= 0) {
        if (outCap > 0) out[0] = 0;
        return -1;
    }
    return n - 1;
}

/* Dynamic byte buffer for JSON responses */
typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} StrBuf;

static void sb_init(StrBuf *sb, size_t initCap) {
    sb->cap = initCap ? initCap : 1024;
    sb->data = (char *)malloc(sb->cap);
    sb->len = 0;
    if (sb->data) sb->data[0] = 0;
}

static void sb_free(StrBuf *sb) {
    free(sb->data);
    sb->data = NULL;
    sb->len = sb->cap = 0;
}

static void sb_reserve(StrBuf *sb, size_t add) {
    if (sb->len + add + 1 <= sb->cap) return;
    size_t ncap = sb->cap * 2;
    while (ncap < sb->len + add + 1) ncap *= 2;
    char *nd = (char *)realloc(sb->data, ncap);
    if (!nd) return;
    sb->data = nd;
    sb->cap = ncap;
}

static void sb_append_mem(StrBuf *sb, const char *s, size_t n) {
    sb_reserve(sb, n);
    if (!sb->data || sb->len + n + 1 > sb->cap) return;
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = 0;
}

static void sb_append(StrBuf *sb, const char *s) {
    sb_append_mem(sb, s, strlen(s));
}

static void sb_append_fmt(StrBuf *sb, const char *fmt, ...) {
    char tmp[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n > 0) sb_append_mem(sb, tmp, (size_t)((n < (int)sizeof(tmp)) ? n : (int)sizeof(tmp) - 1));
}

static void sb_append_json_str(StrBuf *sb, const char *s) {
    sb_append_mem(sb, "\"", 1);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        unsigned char c = *p;
        if (c == '"') sb_append_mem(sb, "\\\"", 2);
        else if (c == '\\') sb_append_mem(sb, "\\\\", 2);
        else if (c == '\b') sb_append_mem(sb, "\\b", 2);
        else if (c == '\f') sb_append_mem(sb, "\\f", 2);
        else if (c == '\n') sb_append_mem(sb, "\\n", 2);
        else if (c == '\r') sb_append_mem(sb, "\\r", 2);
        else if (c == '\t') sb_append_mem(sb, "\\t", 2);
        else if (c < 0x20) {
            char esc[8];
            snprintf(esc, sizeof(esc), "\\u%04x", c);
            sb_append_mem(sb, esc, 6);
        } else {
            sb_append_mem(sb, (const char *)p, 1);
        }
    }
    sb_append_mem(sb, "\"", 1);
}

static void sb_append_json_wstr(StrBuf *sb, const wchar_t *w) {
    int need = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (need <= 1) {
        sb_append_mem(sb, "\"\"", 2);
        return;
    }
    char *u8 = (char *)malloc((size_t)need);
    if (!u8) {
        sb_append_mem(sb, "\"\"", 2);
        return;
    }
    WideCharToMultiByte(CP_UTF8, 0, w, -1, u8, need, NULL, NULL);
    sb_append_json_str(sb, u8);
    free(u8);
}

/* Overlapped I/O helpers on \\.\MT6899WDB */
static int dev_read_some(uint8_t *buf, DWORD cap, DWORD *gotOut, DWORD timeoutMs) {
    *gotOut = 0;
    if (g_Dev == INVALID_HANDLE_VALUE) return 0;

    OVERLAPPED ov;
    ZeroMemory(&ov, sizeof(ov));
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!ov.hEvent) return 0;

    DWORD got = 0;
    BOOL ok = ReadFile(g_Dev, buf, cap, &got, &ov);
    if (!ok) {
        DWORD err = GetLastError();
        if (err == ERROR_IO_PENDING) {
            DWORD w = WaitForSingleObject(ov.hEvent, timeoutMs);
            if (w == WAIT_TIMEOUT) {
                CancelIoEx(g_Dev, &ov);
                GetOverlappedResult(g_Dev, &ov, &got, TRUE);
                CloseHandle(ov.hEvent);
                *gotOut = got;
                return 2; /* timeout */
            }
            if (!GetOverlappedResult(g_Dev, &ov, &got, FALSE)) {
                CloseHandle(ov.hEvent);
                return 0;
            }
        } else {
            CloseHandle(ov.hEvent);
            return 0;
        }
    }
    CloseHandle(ov.hEvent);
    *gotOut = got;
    return 1;
}

static int dev_write_all(const uint8_t *buf, DWORD len) {
    if (g_Dev == INVALID_HANDLE_VALUE) return 0;
    DWORD off = 0;
    while (off < len && !g_Stop) {
        OVERLAPPED ov;
        ZeroMemory(&ov, sizeof(ov));
        ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!ov.hEvent) return 0;

        DWORD chunk = len - off;
        DWORD sent = 0;
        BOOL ok = WriteFile(g_Dev, buf + off, chunk, &sent, &ov);
        if (!ok) {
            DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                DWORD w = WaitForSingleObject(ov.hEvent, 15000);
                if (w != WAIT_OBJECT_0 || !GetOverlappedResult(g_Dev, &ov, &sent, FALSE)) {
                    CancelIoEx(g_Dev, &ov);
                    CloseHandle(ov.hEvent);
                    return 0;
                }
            } else {
                CloseHandle(ov.hEvent);
                return 0;
            }
        }
        CloseHandle(ov.hEvent);
        if (sent == 0) return 0;
        off += sent;
    }
    return (off == len);
}

static int dev_send_frame(uint16_t cmd, uint16_t flags, uint32_t seq, uint32_t arg0,
                          const void *payload, uint32_t len) {
    WDB_HEADER hdr;
    hdr.magic = WDB_MAGIC;
    hdr.cmd   = cmd;
    hdr.flags = flags;
    hdr.seq   = seq;
    hdr.len   = len;
    hdr.arg0  = arg0;
    hdr.crc32 = len ? wdb_crc32(payload, len) : 0;

    EnterCriticalSection(&g_TxLock);
    int ok = dev_write_all((const uint8_t *)&hdr, sizeof(hdr));
    if (ok && len > 0) {
        ok = dev_write_all((const uint8_t *)payload, len);
    }
    LeaveCriticalSection(&g_TxLock);
    return ok;
}

static int dev_send_ok(uint32_t seq, uint32_t arg0, const void *data, uint32_t len) {
    return dev_send_frame(WDB_RSP_OK, WDB_FLAG_END, seq, arg0, data, len);
}

static int dev_send_err(uint32_t seq, uint32_t code, const char *msg) {
    uint32_t len = msg ? (uint32_t)strlen(msg) : 0;
    if (len > WDB_MAX_PAYLOAD) len = WDB_MAX_PAYLOAD;
    return dev_send_frame(WDB_RSP_ERR, WDB_FLAG_END | WDB_FLAG_ERR, seq, code, msg, len);
}

static int dev_send_data_chunked(uint32_t seq, uint16_t cmd, const uint8_t *data, size_t len) {
    size_t off = 0;
    while (off < len) {
        uint32_t chunk = (len - off > WDB_MAX_PAYLOAD) ? WDB_MAX_PAYLOAD : (uint32_t)(len - off);
        if (!dev_send_frame(cmd, WDB_FLAG_MORE, seq, 0, data + off, chunk)) return 0;
        off += chunk;
    }
    return 1;
}

/* Buffered reader with WDB_MAGIC resynchronization */
static uint8_t g_ReadRing[131072];
static DWORD   g_ReadPos = 0;
static DWORD   g_ReadLen = 0;

static int dev_read_exact(uint8_t *dst, DWORD need) {
    DWORD gotTotal = 0;
    while (gotTotal < need && !g_Stop) {
        DWORD avail = g_ReadLen - g_ReadPos;
        if (avail > 0) {
            DWORD take = (avail < (need - gotTotal)) ? avail : (need - gotTotal);
            memcpy(dst + gotTotal, g_ReadRing + g_ReadPos, take);
            g_ReadPos += take;
            gotTotal += take;
            if (g_ReadPos == g_ReadLen) { g_ReadPos = 0; g_ReadLen = 0; }
            continue;
        }
        DWORD got = 0;
        int r = dev_read_some(g_ReadRing, sizeof(g_ReadRing), &got, 2000);
        if (r == 0) return 0;
        if (r == 2) continue;
        g_ReadPos = 0;
        g_ReadLen = got;
    }
    return (gotTotal == need);
}

static int dev_read_frame(WDB_HEADER *hdr, uint8_t *payloadBuf) {
    uint8_t m[4] = {0};
    if (!dev_read_exact(m, 4)) return 0;
    for (;;) {
        uint32_t v;
        memcpy(&v, m, 4);
        if (v == WDB_MAGIC) break;
        memmove(m, m + 1, 3);
        if (!dev_read_exact(m + 3, 1)) return 0;
    }
    hdr->magic = WDB_MAGIC;
    if (!dev_read_exact(((uint8_t *)hdr) + 4, sizeof(WDB_HEADER) - 4)) return 0;
    if (hdr->len > WDB_MAX_PAYLOAD) {
        wdb_log("Bad frame len=%u cmd=0x%04x", hdr->len, hdr->cmd);
        return -1;
    }
    if (hdr->len > 0) {
        if (!dev_read_exact(payloadBuf, hdr->len)) return 0;
        uint32_t crc = wdb_crc32(payloadBuf, hdr->len);
        if (crc != hdr->crc32) {
            wdb_log("CRC mismatch cmd=0x%04x seq=%u got=%08x exp=%08x",
                    hdr->cmd, hdr->seq, crc, hdr->crc32);
            return -1;
        }
    }
    return 1;
}

/* SHA-256 helper init */
static void init_sha256(void) {
    if (g_ShaAlg) return;
    if (BCryptOpenAlgorithmProvider(&g_ShaAlg, BCRYPT_SHA256_ALGORITHM, NULL, 0) == 0) {
        DWORD cb = 0;
        BCryptGetProperty(g_ShaAlg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&g_HashObjLen, sizeof(DWORD), &cb, 0);
    }
}

static void close_push_state(BOOL deleteFile) {
    if (g_PushHash) { BCryptDestroyHash(g_PushHash); g_PushHash = NULL; }
    if (g_PushHashObj) { free(g_PushHashObj); g_PushHashObj = NULL; }
    if (g_PushFile != INVALID_HANDLE_VALUE) {
        CloseHandle(g_PushFile);
        g_PushFile = INVALID_HANDLE_VALUE;
        if (deleteFile && g_PushPath[0]) {
            DeleteFileW(g_PushPath);
        }
    }
    g_PushPath[0] = 0;
    g_PushBytes = 0;
}

static void ensure_parent_dirs(const wchar_t *path) {
    wchar_t tmp[MAX_PATH * 2];
    wcsncpy(tmp, path, MAX_PATH * 2 - 1);
    tmp[MAX_PATH * 2 - 1] = 0;
    for (wchar_t *p = tmp; *p; p++) {
        if (*p == L'/' || *p == L'\\') {
            if (p > tmp && p[-1] != L':') {
                wchar_t saved = *p;
                *p = 0;
                CreateDirectoryW(tmp, NULL);
                *p = saved;
            }
        }
    }
}

static void create_dir_recursive(const wchar_t *path) {
    wchar_t tmp[MAX_PATH * 2];
    wcsncpy(tmp, path, MAX_PATH * 2 - 1);
    tmp[MAX_PATH * 2 - 1] = 0;
    size_t len = wcslen(tmp);
    while (len > 3 && (tmp[len - 1] == L'\\' || tmp[len - 1] == L'/')) tmp[--len] = 0;
    for (wchar_t *p = tmp; *p; p++) {
        if (*p == L'/' || *p == L'\\') {
            if (p > tmp && p[-1] != L':') {
                wchar_t saved = *p;
                *p = 0;
                CreateDirectoryW(tmp, NULL);
                *p = saved;
            }
        }
    }
    CreateDirectoryW(tmp, NULL);
}

static BOOL remove_recursive(const wchar_t *path) {
    DWORD attr = GetFileAttributesW(path);
    if (attr == INVALID_FILE_ATTRIBUTES) return FALSE;
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL);
        return DeleteFileW(path);
    }
    wchar_t pattern[MAX_PATH * 2];
    snprintf((char *)pattern, 1, "");
    swprintf(pattern, MAX_PATH * 2, L"%ls\\*", path);
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(pattern, &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            wchar_t child[MAX_PATH * 2];
            swprintf(child, MAX_PATH * 2, L"%ls\\%ls", path, fd.cFileName);
            remove_recursive(child);
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL);
    return RemoveDirectoryW(path);
}

static uint64_t filetime_to_unix_ms(FILETIME ft) {
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    const uint64_t EPOCH_DIFF = 116444736000000000ULL;
    if (u.QuadPart < EPOCH_DIFF) return 0;
    return (u.QuadPart - EPOCH_DIFF) / 10000ULL;
}

/* Built-in zero-dependency lossless PNG writer (zlib stored blocks) */
static void put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)(v);
}

static uint32_t png_crc32(const uint8_t *type4, const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (int i = 0; i < 4; i++) {
        crc ^= type4[i];
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (-(int32_t)(crc & 1u)));
    }
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (-(int32_t)(crc & 1u)));
    }
    return ~crc;
}

static BOOL write_png_chunk(HANDLE h, const char type[4], const uint8_t *data, uint32_t len) {
    uint8_t hdr[8];
    DWORD w = 0;
    put_be32(hdr, len);
    memcpy(hdr + 4, type, 4);
    if (!WriteFile(h, hdr, 8, &w, NULL)) return FALSE;
    if (len > 0 && !WriteFile(h, data, len, &w, NULL)) return FALSE;
    uint32_t crc = png_crc32((const uint8_t *)type, data, len);
    uint8_t crcb[4];
    put_be32(crcb, crc);
    return WriteFile(h, crcb, 4, &w, NULL);
}

static int capture_desktop_png(const wchar_t *outPath) {
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (w <= 0 || h <= 0) {
        x = 0; y = 0;
        w = GetSystemMetrics(SM_CXSCREEN);
        h = GetSystemMetrics(SM_CYSCREEN);
    }
    if (w <= 0 || h <= 0) return 10;

    HDC hdcScr = GetDC(NULL);
    if (!hdcScr) return 11;
    HDC hdcMem = CreateCompatibleDC(hdcScr);
    if (!hdcMem) { ReleaseDC(NULL, hdcScr); return 12; }

    BITMAPINFO bmi;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; /* top-down */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 24;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint8_t *bits = NULL;
    HBITMAP hBmp = CreateDIBSection(hdcScr, &bmi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    if (!hBmp || !bits) {
        DeleteDC(hdcMem); ReleaseDC(NULL, hdcScr); return 13;
    }

    HGDIOBJ oldObj = SelectObject(hdcMem, hBmp);
    BitBlt(hdcMem, 0, 0, w, h, hdcScr, x, y, SRCCOPY | CAPTUREBLT);
    GdiFlush();

    size_t dibStride = (((size_t)w * 3u) + 3u) & ~3u;
    size_t rowRaw = 1u + (size_t)w * 3u;
    size_t rawLen = rowRaw * (size_t)h;
    uint8_t *raw = (uint8_t *)malloc(rawLen);
    if (!raw) {
        SelectObject(hdcMem, oldObj); DeleteObject(hBmp); DeleteDC(hdcMem); ReleaseDC(NULL, hdcScr);
        return 14;
    }

    for (int row = 0; row < h; row++) {
        uint8_t *dst = raw + (size_t)row * rowRaw;
        const uint8_t *src = bits + (size_t)row * dibStride;
        dst[0] = 0; /* filter type None */
        for (int col = 0; col < w; col++) {
            dst[1 + col * 3 + 0] = src[col * 3 + 2]; /* R */
            dst[1 + col * 3 + 1] = src[col * 3 + 1]; /* G */
            dst[1 + col * 3 + 2] = src[col * 3 + 0]; /* B */
        }
    }

    SelectObject(hdcMem, oldObj);
    DeleteObject(hBmp);
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScr);

    /* Wrap in zlib stream with uncompressed stored blocks */
    size_t numBlocks = (rawLen + 65534u) / 65535u;
    size_t zLen = 2u + numBlocks * 5u + rawLen + 4u;
    uint8_t *zbuf = (uint8_t *)malloc(zLen);
    if (!zbuf) { free(raw); return 15; }

    size_t zp = 0;
    zbuf[zp++] = 0x78;
    zbuf[zp++] = 0x01;
    uint32_t s1 = 1, s2 = 0;
    size_t off = 0;
    while (off < rawLen) {
        uint32_t blk = (rawLen - off > 65535u) ? 65535u : (uint32_t)(rawLen - off);
        int isFinal = (off + blk == rawLen) ? 1 : 0;
        zbuf[zp++] = (uint8_t)isFinal;
        zbuf[zp++] = (uint8_t)(blk & 0xFF);
        zbuf[zp++] = (uint8_t)((blk >> 8) & 0xFF);
        uint16_t nlen = (uint16_t)~blk;
        zbuf[zp++] = (uint8_t)(nlen & 0xFF);
        zbuf[zp++] = (uint8_t)((nlen >> 8) & 0xFF);
        memcpy(zbuf + zp, raw + off, blk);
        for (uint32_t i = 0; i < blk; i++) {
            s1 += raw[off + i];
            if (s1 >= 65521u) s1 -= 65521u;
            s2 += s1;
            if (s2 >= 65521u) s2 -= 65521u;
        }
        zp += blk;
        off += blk;
    }
    uint32_t adler = (s2 << 16) | s1;
    put_be32(zbuf + zp, adler);
    zp += 4;
    free(raw);

    ensure_parent_dirs(outPath);
    HANDLE hf = CreateFileW(outPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) { free(zbuf); return 16; }

    static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    DWORD written = 0;
    BOOL ok = WriteFile(hf, sig, 8, &written, NULL);

    uint8_t ihdr[13];
    put_be32(ihdr + 0, (uint32_t)w);
    put_be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    ok = ok && write_png_chunk(hf, "IHDR", ihdr, 13);
    ok = ok && write_png_chunk(hf, "IDAT", zbuf, (uint32_t)zp);
    ok = ok && write_png_chunk(hf, "IEND", NULL, 0);

    CloseHandle(hf);
    free(zbuf);
    return ok ? 0 : 17;
}

/* Interactive Shell helpers */
static void close_shell(void) {
    EnterCriticalSection(&g_ShellLock);
    g_ShellRunning = 0;
    if (g_ShellStdinWr) { CloseHandle(g_ShellStdinWr); g_ShellStdinWr = NULL; }
    if (g_ShellProc) {
        if (WaitForSingleObject(g_ShellProc, 300) == WAIT_TIMEOUT) {
            TerminateProcess(g_ShellProc, 0);
        }
        CloseHandle(g_ShellProc);
        g_ShellProc = NULL;
    }
    if (g_ShellStdoutRd) { CloseHandle(g_ShellStdoutRd); g_ShellStdoutRd = NULL; }
    HANDLE th = g_ShellThread;
    g_ShellThread = NULL;
    LeaveCriticalSection(&g_ShellLock);
    if (th) {
        WaitForSingleObject(th, 1000);
        CloseHandle(th);
    }
}

static DWORD WINAPI shell_pump_thread(LPVOID param) {
    (void)param;
    uint8_t buf[8192];
    while (g_ShellRunning && !g_Stop) {
        HANDLE rd = NULL;
        EnterCriticalSection(&g_ShellLock);
        rd = g_ShellStdoutRd;
        LeaveCriticalSection(&g_ShellLock);
        if (!rd) break;

        DWORD avail = 0;
        if (!PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL)) break;
        if (avail == 0) {
            Sleep(15);
            continue;
        }
        DWORD toRead = (avail > sizeof(buf)) ? sizeof(buf) : avail;
        DWORD got = 0;
        if (!ReadFile(rd, buf, toRead, &got, NULL) || got == 0) break;
        dev_send_frame(WDB_CMD_SHELL_STDOUT, WDB_FLAG_MORE, g_ShellSeq, 0, buf, got);
    }
    dev_send_frame(WDB_CMD_SHELL_STDOUT, WDB_FLAG_END, g_ShellSeq, 0, NULL, 0);
    g_ShellRunning = 0;
    return 0;
}

static void handle_shell_start(const WDB_HEADER *hdr) {
    close_shell();

    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE stdinRd = NULL, stdinWr = NULL, stdoutRd = NULL, stdoutWr = NULL;
    if (!CreatePipe(&stdinRd, &stdinWr, &sa, 0) || !CreatePipe(&stdoutRd, &stdoutWr, &sa, 0)) {
        if (stdinRd) CloseHandle(stdinRd);
        if (stdinWr) CloseHandle(stdinWr);
        if (stdoutRd) CloseHandle(stdoutRd);
        if (stdoutWr) CloseHandle(stdoutWr);
        dev_send_err(hdr->seq, GetLastError(), "CreatePipe failed");
        return;
    }
    SetHandleInformation(stdinWr, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(stdoutRd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = stdinRd;
    si.hStdOutput = stdoutWr;
    si.hStdError = stdoutWr;

    wchar_t cmdLine[512];
    if (hdr->arg0 == 1) {
        wcscpy(cmdLine, L"powershell.exe -NoLogo -NoProfile");
    } else {
        wcscpy(cmdLine, L"cmd.exe /Q /K \"chcp 65001 >nul\"");
    }

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));
    BOOL ok = CreateProcessW(NULL, cmdLine, NULL, NULL, TRUE,
                             CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                             NULL, L"C:\\", &si, &pi);
    CloseHandle(stdinRd);
    CloseHandle(stdoutWr);
    if (!ok) {
        DWORD err = GetLastError();
        CloseHandle(stdinWr);
        CloseHandle(stdoutRd);
        dev_send_err(hdr->seq, err, "CreateProcessW failed");
        return;
    }
    CloseHandle(pi.hThread);

    EnterCriticalSection(&g_ShellLock);
    g_ShellProc = pi.hProcess;
    g_ShellStdinWr = stdinWr;
    g_ShellStdoutRd = stdoutRd;
    g_ShellSeq = hdr->seq;
    g_ShellRunning = 1;
    g_ShellThread = CreateThread(NULL, 0, shell_pump_thread, NULL, 0, NULL);
    LeaveCriticalSection(&g_ShellLock);

    dev_send_ok(hdr->seq, pi.dwProcessId, NULL, 0);
}

/* Command handlers */
static void handle_info(const WDB_HEADER *hdr) {
    WDB_DRIVER_STATUS st;
    ZeroMemory(&st, sizeof(st));
    DWORD ret = 0;
    BOOL hasDrv = DeviceIoControl(g_Dev, IOCTL_WDB_GET_STATUS, NULL, 0, &st, sizeof(st), &ret, NULL);

    wchar_t host[256] = {0};
    DWORD hlen = 256;
    GetComputerNameW(host, &hlen);

    StrBuf sb;
    sb_init(&sb, 1024);
    sb_append(&sb, "{\"hostname\":");
    sb_append_json_wstr(&sb, host);
    sb_append(&sb, ",\"arch\":\"ARM64\",\"os\":\"Windows 11 Pro ARM64\",\"serial\":\"<YOUR_DEVICE_SERIAL>\",\"version\":\"1.0\"");
    if (hasDrv) {
        const char *spd = (st.Speed == 3) ? "High-Speed (480 Mbps)" : (st.Speed == 1) ? "Full-Speed (12 Mbps)" : "None";
        sb_append_fmt(&sb,
            ",\"mode\":\"%s\",\"speed\":\"%s\",\"addr\":%lu,\"configured\":%s,"
            "\"hwVer\":\"0x%lX\",\"gen2cp\":%s,\"resets\":%lu,\"ep0Setups\":%lu,"
            "\"rxDone\":%lu,\"txDone\":%lu,\"qmuErr\":%lu,\"rxBytes\":%llu,\"txBytes\":%llu",
            st.Mode ? "Device" : "Host", spd, st.DeviceAddr, st.Configured ? "true" : "false",
            st.HwVersion, st.Gen2cp ? "true" : "false", st.ResetCount, st.Ep0SetupCount,
            st.RxDoneCount, st.TxDoneCount, st.QmuErrCount,
            (unsigned long long)st.RxBytes, (unsigned long long)st.TxBytes);
    }
    sb_append(&sb, "}");
    dev_send_ok(hdr->seq, 0, sb.data, (uint32_t)sb.len);
    sb_free(&sb);
}

static void handle_exec(const WDB_HEADER *hdr, const uint8_t *payload) {
    wchar_t cmdW[8192];
    if (utf8_to_wide((const char *)payload, (int)hdr->len, cmdW, 8192) < 0) {
        dev_send_err(hdr->seq, ERROR_INVALID_PARAMETER, "Invalid UTF-8 command");
        return;
    }

    wchar_t fullCmd[10240];
    if (hdr->arg0 == 1) {
        swprintf(fullCmd, 10240,
            L"powershell.exe -NoLogo -NoProfile -NonInteractive -Command \"[Console]::OutputEncoding=[System.Text.Encoding]::UTF8; %ls\"",
            cmdW);
    } else {
        swprintf(fullCmd, 10240, L"cmd.exe /d /s /c \"chcp 65001 >nul & %ls\"", cmdW);
    }

    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE outRd = NULL, outWr = NULL;
    if (!CreatePipe(&outRd, &outWr, &sa, 0)) {
        dev_send_err(hdr->seq, GetLastError(), "CreatePipe failed");
        return;
    }
    SetHandleInformation(outRd, HANDLE_FLAG_INHERIT, 0);

    HANDLE nulIn = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = (nulIn != INVALID_HANDLE_VALUE) ? nulIn : NULL;
    si.hStdOutput = outWr;
    si.hStdError = outWr;

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));
    BOOL ok = CreateProcessW(NULL, fullCmd, NULL, NULL, TRUE,
                             CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                             NULL, L"C:\\", &si, &pi);
    CloseHandle(outWr);
    if (nulIn != INVALID_HANDLE_VALUE) CloseHandle(nulIn);

    if (!ok) {
        DWORD err = GetLastError();
        CloseHandle(outRd);
        dev_send_err(hdr->seq, err, "CreateProcessW failed");
        return;
    }
    CloseHandle(pi.hThread);

    uint8_t buf[16384];
    DWORD got = 0;
    while (ReadFile(outRd, buf, sizeof(buf), &got, NULL) && got > 0) {
        if (!dev_send_frame(WDB_RSP_DATA, WDB_FLAG_MORE, hdr->seq, 0, buf, got)) break;
    }
    CloseHandle(outRd);

    WaitForSingleObject(pi.hProcess, 60000);
    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);

    dev_send_ok(hdr->seq, exitCode, NULL, 0);
}

static void handle_drives(const WDB_HEADER *hdr) {
    wchar_t drvBuf[512];
    DWORD n = GetLogicalDriveStringsW(512, drvBuf);
    StrBuf sb;
    sb_init(&sb, 1024);
    sb_append(&sb, "[");
    int first = 1;
    for (wchar_t *p = drvBuf; p < drvBuf + n && *p; p += wcslen(p) + 1) {
        UINT type = GetDriveTypeW(p);
        const char *typeStr = (type == DRIVE_FIXED) ? "fixed" :
                              (type == DRIVE_REMOVABLE) ? "removable" :
                              (type == DRIVE_CDROM) ? "cdrom" :
                              (type == DRIVE_REMOTE) ? "remote" : "other";
        wchar_t label[128] = {0};
        ULARGE_INTEGER freeB = {0}, totalB = {0};
        GetVolumeInformationW(p, label, 128, NULL, NULL, NULL, NULL, 0);
        GetDiskFreeSpaceExW(p, &freeB, &totalB, NULL);

        if (!first) sb_append(&sb, ",");
        first = 0;
        sb_append(&sb, "{\"name\":");
        sb_append_json_wstr(&sb, p);
        sb_append(&sb, ",\"label\":");
        sb_append_json_wstr(&sb, label);
        sb_append_fmt(&sb, ",\"type\":\"%s\",\"free\":%llu,\"total\":%llu}",
                      typeStr, (unsigned long long)freeB.QuadPart, (unsigned long long)totalB.QuadPart);
    }
    sb_append(&sb, "]");
    dev_send_ok(hdr->seq, 0, sb.data, (uint32_t)sb.len);
    sb_free(&sb);
}

static void handle_ls(const WDB_HEADER *hdr, const uint8_t *payload) {
    wchar_t path[MAX_PATH * 2];
    if (utf8_to_wide((const char *)payload, (int)hdr->len, path, MAX_PATH * 2) <= 0) {
        handle_drives(hdr);
        return;
    }
    size_t len = wcslen(path);
    wchar_t pattern[MAX_PATH * 2 + 8];
    if (len > 0 && (path[len - 1] == L'\\' || path[len - 1] == L'/')) {
        swprintf(pattern, MAX_PATH * 2 + 8, L"%ls*", path);
    } else {
        swprintf(pattern, MAX_PATH * 2 + 8, L"%ls\\*", path);
    }

    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND) {
            dev_send_ok(hdr->seq, 0, "[]", 2);
            return;
        }
        char msg[128];
        snprintf(msg, sizeof(msg), "FindFirstFileW failed (err=%lu)", err);
        dev_send_err(hdr->seq, err, msg);
        return;
    }

    StrBuf sb;
    sb_init(&sb, 4096);
    sb_append(&sb, "[");
    int first = 1;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        uint64_t fsz = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        uint64_t mt = filetime_to_unix_ms(fd.ftLastWriteTime);
        BOOL isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

        if (!first) sb_append(&sb, ",");
        first = 0;
        sb_append(&sb, "{\"name\":");
        sb_append_json_wstr(&sb, fd.cFileName);
        sb_append_fmt(&sb, ",\"isDir\":%s,\"size\":%llu,\"mtime\":%llu,\"attrs\":%lu}",
                      isDir ? "true" : "false",
                      (unsigned long long)(isDir ? 0ULL : fsz),
                      (unsigned long long)mt, fd.dwFileAttributes);
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
    sb_append(&sb, "]");

    if (sb.len <= WDB_MAX_PAYLOAD) {
        dev_send_ok(hdr->seq, 0, sb.data, (uint32_t)sb.len);
    } else {
        dev_send_data_chunked(hdr->seq, WDB_RSP_DATA, (const uint8_t *)sb.data, sb.len);
        dev_send_ok(hdr->seq, 0, NULL, 0);
    }
    sb_free(&sb);
}

static void handle_stat(const WDB_HEADER *hdr, const uint8_t *payload) {
    wchar_t path[MAX_PATH * 2];
    if (utf8_to_wide((const char *)payload, (int)hdr->len, path, MAX_PATH * 2) <= 0) {
        dev_send_err(hdr->seq, ERROR_INVALID_PARAMETER, "Empty path");
        return;
    }
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fad)) {
        dev_send_ok(hdr->seq, 0, "{\"exists\":false}", 16);
        return;
    }
    uint64_t fsz = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
    uint64_t mt = filetime_to_unix_ms(fad.ftLastWriteTime);
    BOOL isDir = (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    char out[256];
    int n = snprintf(out, sizeof(out),
        "{\"exists\":true,\"isDir\":%s,\"size\":%llu,\"mtime\":%llu,\"attrs\":%lu}",
        isDir ? "true" : "false",
        (unsigned long long)(isDir ? 0ULL : fsz),
        (unsigned long long)mt, fad.dwFileAttributes);
    dev_send_ok(hdr->seq, 0, out, (uint32_t)n);
}

static void handle_mkdir(const WDB_HEADER *hdr, const uint8_t *payload) {
    wchar_t path[MAX_PATH * 2];
    if (utf8_to_wide((const char *)payload, (int)hdr->len, path, MAX_PATH * 2) <= 0) {
        dev_send_err(hdr->seq, ERROR_INVALID_PARAMETER, "Empty path");
        return;
    }
    create_dir_recursive(path);
    DWORD attr = GetFileAttributesW(path);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        dev_send_ok(hdr->seq, 0, NULL, 0);
    } else {
        dev_send_err(hdr->seq, GetLastError(), "CreateDirectoryW failed");
    }
}

static void handle_rm(const WDB_HEADER *hdr, const uint8_t *payload) {
    wchar_t path[MAX_PATH * 2];
    if (utf8_to_wide((const char *)payload, (int)hdr->len, path, MAX_PATH * 2) <= 0) {
        dev_send_err(hdr->seq, ERROR_INVALID_PARAMETER, "Empty path");
        return;
    }
    BOOL ok = FALSE;
    if (hdr->arg0 == 1) {
        ok = remove_recursive(path);
    } else {
        DWORD attr = GetFileAttributesW(path);
        if (attr == INVALID_FILE_ATTRIBUTES) {
            dev_send_err(hdr->seq, GetLastError(), "Not found");
            return;
        }
        SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL);
        ok = (attr & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(path) : DeleteFileW(path);
    }
    if (ok) dev_send_ok(hdr->seq, 0, NULL, 0);
    else dev_send_err(hdr->seq, GetLastError(), "Delete failed");
}

static void handle_rename(const WDB_HEADER *hdr, const uint8_t *payload) {
    const uint8_t *sep = (const uint8_t *)memchr(payload, 0, hdr->len);
    if (!sep) {
        dev_send_err(hdr->seq, ERROR_INVALID_PARAMETER, "Expected old\\0new");
        return;
    }
    int oldLen = (int)(sep - payload);
    int newLen = (int)(hdr->len - (uint32_t)oldLen - 1);
    wchar_t oldW[MAX_PATH * 2], newW[MAX_PATH * 2];
    if (utf8_to_wide((const char *)payload, oldLen, oldW, MAX_PATH * 2) <= 0 ||
        utf8_to_wide((const char *)(sep + 1), newLen, newW, MAX_PATH * 2) <= 0) {
        dev_send_err(hdr->seq, ERROR_INVALID_PARAMETER, "Invalid UTF-8 path");
        return;
    }
    if (MoveFileExW(oldW, newW, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        dev_send_ok(hdr->seq, 0, NULL, 0);
    } else {
        dev_send_err(hdr->seq, GetLastError(), "MoveFileExW failed");
    }
}

static void handle_pull(const WDB_HEADER *hdr, const uint8_t *payload) {
    wchar_t path[MAX_PATH * 2];
    if (utf8_to_wide((const char *)payload, (int)hdr->len, path, MAX_PATH * 2) <= 0) {
        dev_send_err(hdr->seq, ERROR_INVALID_PARAMETER, "Empty path");
        return;
    }
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        dev_send_err(hdr->seq, GetLastError(), "Cannot open file");
        return;
    }
    LARGE_INTEGER fsz;
    if (!GetFileSizeEx(hf, &fsz)) {
        DWORD err = GetLastError();
        CloseHandle(hf);
        dev_send_err(hdr->seq, err, "GetFileSizeEx failed");
        return;
    }

    init_sha256();
    BCRYPT_HASH_HANDLE hHash = NULL;
    uint8_t *hObj = NULL;
    if (g_ShaAlg && g_HashObjLen > 0) {
        hObj = (uint8_t *)malloc(g_HashObjLen);
        if (hObj) {
            if (BCryptCreateHash(g_ShaAlg, &hHash, hObj, g_HashObjLen, NULL, 0, 0) != 0) {
                free(hObj); hObj = NULL; hHash = NULL;
            }
        }
    }

    uint8_t *buf = (uint8_t *)malloc(WDB_MAX_PAYLOAD);
    if (!buf) {
        if (hHash) BCryptDestroyHash(hHash);
        free(hObj);
        CloseHandle(hf);
        dev_send_err(hdr->seq, ERROR_NOT_ENOUGH_MEMORY, "Out of memory");
        return;
    }

    uint64_t totalSent = 0;
    DWORD got = 0;
    BOOL sendOk = TRUE;
    while (ReadFile(hf, buf, WDB_MAX_PAYLOAD, &got, NULL) && got > 0) {
        if (hHash) BCryptHashData(hHash, buf, got, 0);
        if (!dev_send_frame(WDB_RSP_DATA, WDB_FLAG_MORE, hdr->seq, 0, buf, got)) {
            sendOk = FALSE;
            break;
        }
        totalSent += got;
    }

    uint8_t trailer[40];
    ZeroMemory(trailer, sizeof(trailer));
    if (hHash) {
        BCryptFinishHash(hHash, trailer, 32, 0);
        BCryptDestroyHash(hHash);
    }
    memcpy(trailer + 32, &totalSent, 8);
    free(hObj);
    free(buf);
    CloseHandle(hf);

    if (sendOk) {
        dev_send_ok(hdr->seq, 0, trailer, sizeof(trailer));
    }
}

static void handle_push_begin(const WDB_HEADER *hdr, const uint8_t *payload) {
    close_push_state(TRUE);
    wchar_t path[MAX_PATH * 2];
    if (utf8_to_wide((const char *)payload, (int)hdr->len, path, MAX_PATH * 2) <= 0) {
        dev_send_err(hdr->seq, ERROR_INVALID_PARAMETER, "Empty path");
        return;
    }
    ensure_parent_dirs(path);
    HANDLE hf = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        dev_send_err(hdr->seq, GetLastError(), "Cannot create file");
        return;
    }

    g_PushFile = hf;
    wcsncpy(g_PushPath, path, MAX_PATH * 2 - 1);
    g_PushPath[MAX_PATH * 2 - 1] = 0;
    g_PushBytes = 0;

    init_sha256();
    if (g_ShaAlg && g_HashObjLen > 0) {
        g_PushHashObj = (uint8_t *)malloc(g_HashObjLen);
        if (g_PushHashObj) {
            if (BCryptCreateHash(g_ShaAlg, &g_PushHash, g_PushHashObj, g_HashObjLen, NULL, 0, 0) != 0) {
                free(g_PushHashObj); g_PushHashObj = NULL; g_PushHash = NULL;
            }
        }
    }
    dev_send_ok(hdr->seq, 0, NULL, 0);
}

static void handle_push_data(const WDB_HEADER *hdr, const uint8_t *payload) {
    if (g_PushFile == INVALID_HANDLE_VALUE) {
        if (hdr->arg0 == 1) dev_send_err(hdr->seq, ERROR_INVALID_HANDLE, "No active push");
        return;
    }
    DWORD w = 0;
    if (hdr->len > 0) {
        if (!WriteFile(g_PushFile, payload, hdr->len, &w, NULL) || w != hdr->len) {
            DWORD err = GetLastError();
            close_push_state(TRUE);
            dev_send_err(hdr->seq, err, "WriteFile failed");
            return;
        }
        if (g_PushHash) BCryptHashData(g_PushHash, (PUCHAR)payload, hdr->len, 0);
        g_PushBytes += w;
    }
    if (hdr->arg0 == 1) {
        dev_send_ok(hdr->seq, 0, NULL, 0);
    }
}

static void handle_push_end(const WDB_HEADER *hdr, const uint8_t *payload) {
    if (g_PushFile == INVALID_HANDLE_VALUE) {
        dev_send_err(hdr->seq, ERROR_INVALID_HANDLE, "No active push");
        return;
    }
    uint8_t trailer[40];
    ZeroMemory(trailer, sizeof(trailer));
    if (g_PushHash) {
        BCryptFinishHash(g_PushHash, trailer, 32, 0);
    }
    uint64_t written = g_PushBytes;
    memcpy(trailer + 32, &written, 8);

    BOOL hashMismatch = FALSE;
    if (hdr->len >= 32 && g_PushHash) {
        if (memcmp(trailer, payload, 32) != 0) {
            hashMismatch = TRUE;
        }
    }

    close_push_state(hashMismatch);
    if (hashMismatch) {
        dev_send_err(hdr->seq, ERROR_CRC, "SHA-256 mismatch");
    } else {
        dev_send_ok(hdr->seq, 0, trailer, sizeof(trailer));
    }
}

static void handle_screenshot(const WDB_HEADER *hdr) {
    DeleteFileW(WDB_SHOT_TMP_PATH);
    int rc = -1;

    if (g_ConsoleMode) {
        rc = capture_desktop_png(WDB_SHOT_TMP_PATH);
    } else {
        DWORD sessId = WTSGetActiveConsoleSessionId();
        HANDLE userToken = NULL;
        if (sessId != 0xFFFFFFFFu && WTSQueryUserToken(sessId, &userToken)) {
            wchar_t selfExe[MAX_PATH];
            GetModuleFileNameW(NULL, selfExe, MAX_PATH);
            wchar_t cmdLine[MAX_PATH * 2];
            swprintf(cmdLine, MAX_PATH * 2, L"\"%ls\" --capture \"%ls\"", selfExe, WDB_SHOT_TMP_PATH);

            STARTUPINFOW si;
            ZeroMemory(&si, sizeof(si));
            si.cb = sizeof(si);
            si.lpDesktop = (LPWSTR)L"winsta0\\default";
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;

            PROCESS_INFORMATION pi;
            ZeroMemory(&pi, sizeof(pi));
            if (CreateProcessAsUserW(userToken, NULL, cmdLine, NULL, NULL, FALSE,
                                     CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
                WaitForSingleObject(pi.hProcess, 15000);
                DWORD exitCode = 99;
                GetExitCodeProcess(pi.hProcess, &exitCode);
                rc = (int)exitCode;
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            } else {
                wdb_log("CreateProcessAsUserW failed err=%lu", GetLastError());
            }
            CloseHandle(userToken);
        } else {
            wdb_log("WTSQueryUserToken failed sess=%lu err=%lu", sessId, GetLastError());
        }
    }

    if (rc != 0) {
        char msg[128];
        snprintf(msg, sizeof(msg), "Desktop capture failed (rc=%d, active interactive session required)", rc);
        dev_send_err(hdr->seq, (uint32_t)rc, msg);
        return;
    }

    HANDLE hf = CreateFileW(WDB_SHOT_TMP_PATH, GENERIC_READ, FILE_SHARE_READ,
                            NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        dev_send_err(hdr->seq, GetLastError(), "Cannot open captured PNG");
        return;
    }
    uint8_t *buf = (uint8_t *)malloc(WDB_MAX_PAYLOAD);
    DWORD got = 0;
    uint64_t total = 0;
    BOOL ok = (buf != NULL);
    while (ok && ReadFile(hf, buf, WDB_MAX_PAYLOAD, &got, NULL) && got > 0) {
        ok = dev_send_frame(WDB_RSP_DATA, WDB_FLAG_MORE, hdr->seq, 0, buf, got);
        total += got;
    }
    free(buf);
    CloseHandle(hf);
    DeleteFileW(WDB_SHOT_TMP_PATH);
    if (ok) {
        dev_send_ok(hdr->seq, (uint32_t)total, NULL, 0);
    }
}

static void handle_usb_mode(const WDB_HEADER *hdr) {
    ULONG mode = (hdr->arg0 == 1) ? WDB_USB_MODE_HOST : WDB_USB_MODE_DEVICE;
    dev_send_ok(hdr->seq, mode, NULL, 0);
    Sleep(150);
    DWORD ret = 0;
    DeviceIoControl(g_Dev, IOCTL_WDB_SET_USB_MODE, &mode, sizeof(mode), NULL, 0, &ret, NULL);
    wdb_log("Switched USB mode -> %lu", mode);
}

static void handle_reboot(const WDB_HEADER *hdr) {
    BOOL shutdown = (hdr->arg0 == 1);
    dev_send_ok(hdr->seq, hdr->arg0, NULL, 0);
    Sleep(200);
    HANDLE tok = NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) {
        TOKEN_PRIVILEGES tp;
        ZeroMemory(&tp, sizeof(tp));
        if (LookupPrivilegeValueW(NULL, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid)) {
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            AdjustTokenPrivileges(tok, FALSE, &tp, 0, NULL, NULL);
        }
        CloseHandle(tok);
    }
    ExitWindowsEx((shutdown ? EWX_POWEROFF : EWX_REBOOT) | EWX_FORCEIFHUNG, 0);
}

static void dispatch_frame(const WDB_HEADER *hdr, const uint8_t *payload) {
    switch (hdr->cmd) {
    case WDB_CMD_PING:
        dev_send_ok(hdr->seq, WDB_VERSION, "PONG", 4);
        break;
    case WDB_CMD_INFO:
        handle_info(hdr);
        break;
    case WDB_CMD_EXEC:
        handle_exec(hdr, payload);
        break;
    case WDB_CMD_SHELL_START:
        handle_shell_start(hdr);
        break;
    case WDB_CMD_SHELL_STDIN: {
        EnterCriticalSection(&g_ShellLock);
        HANDLE wr = g_ShellStdinWr;
        if (wr && hdr->len > 0) {
            DWORD sent = 0;
            WriteFile(wr, payload, hdr->len, &sent, NULL);
        }
        LeaveCriticalSection(&g_ShellLock);
        break;
    }
    case WDB_CMD_SHELL_CLOSE:
        close_shell();
        dev_send_ok(hdr->seq, 0, NULL, 0);
        break;
    case WDB_CMD_DRIVES:
        handle_drives(hdr);
        break;
    case WDB_CMD_LS:
        handle_ls(hdr, payload);
        break;
    case WDB_CMD_STAT:
        handle_stat(hdr, payload);
        break;
    case WDB_CMD_MKDIR:
        handle_mkdir(hdr, payload);
        break;
    case WDB_CMD_RM:
        handle_rm(hdr, payload);
        break;
    case WDB_CMD_RENAME:
        handle_rename(hdr, payload);
        break;
    case WDB_CMD_PULL:
        handle_pull(hdr, payload);
        break;
    case WDB_CMD_PUSH_BEGIN:
        handle_push_begin(hdr, payload);
        break;
    case WDB_CMD_PUSH_DATA:
        handle_push_data(hdr, payload);
        break;
    case WDB_CMD_PUSH_END:
        handle_push_end(hdr, payload);
        break;
    case WDB_CMD_SCREENSHOT:
        handle_screenshot(hdr);
        break;
    case WDB_CMD_USB_MODE:
        handle_usb_mode(hdr);
        break;
    case WDB_CMD_REBOOT:
        handle_reboot(hdr);
        break;
    default:
        dev_send_err(hdr->seq, ERROR_CALL_NOT_IMPLEMENTED, "Unknown WDB command");
        break;
    }
}

static void run_daemon_loop(void) {
    CreateDirectoryW(L"C:\\ProgramData\\WDB", NULL);
    InitializeCriticalSection(&g_TxLock);
    InitializeCriticalSection(&g_LogLock);
    InitializeCriticalSection(&g_ShellLock);
    g_RxPayload = (uint8_t *)malloc(WDB_MAX_PAYLOAD + 16);
    if (!g_RxPayload) return;

    wdb_log("wdbd started (console=%d)", g_ConsoleMode);

    while (!g_Stop) {
        g_Dev = CreateFileW(WDB_DEVICE_PATH_USER, GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                            FILE_FLAG_OVERLAPPED, NULL);
        if (g_Dev == INVALID_HANDLE_VALUE) {
            Sleep(1000);
            continue;
        }
        wdb_log("Opened \\\\.\\MT6899WDB");
        g_ReadPos = g_ReadLen = 0;

        while (!g_Stop) {
            WDB_HEADER hdr;
            int r = dev_read_frame(&hdr, g_RxPayload);
            if (r == 0) {
                wdb_log("Device read disconnected");
                break;
            }
            if (r < 0) continue;
            g_RxPayload[hdr.len] = 0;
            dispatch_frame(&hdr, g_RxPayload);
        }

        close_shell();
        close_push_state(TRUE);
        CloseHandle(g_Dev);
        g_Dev = INVALID_HANDLE_VALUE;
        if (!g_Stop) Sleep(500);
    }

    if (g_ShaAlg) { BCryptCloseAlgorithmProvider(g_ShaAlg, 0); g_ShaAlg = NULL; }
    free(g_RxPayload);
    wdb_log("wdbd stopped");
}

static VOID WINAPI svc_ctrl_handler(DWORD ctrl) {
    if (ctrl == SERVICE_CONTROL_STOP || ctrl == SERVICE_CONTROL_SHUTDOWN) {
        g_SvcStatus.dwCurrentState = SERVICE_STOP_PENDING;
        SetServiceStatus(g_SvcStatusHandle, &g_SvcStatus);
        InterlockedExchange(&g_Stop, 1);
    }
}

static VOID WINAPI svc_main(DWORD argc, LPWSTR *argv) {
    (void)argc; (void)argv;
    g_SvcStatusHandle = RegisterServiceCtrlHandlerW(WDB_SERVICE_NAME, svc_ctrl_handler);
    if (!g_SvcStatusHandle) return;

    ZeroMemory(&g_SvcStatus, sizeof(g_SvcStatus));
    g_SvcStatus.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_SvcStatus.dwCurrentState = SERVICE_START_PENDING;
    g_SvcStatus.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    SetServiceStatus(g_SvcStatusHandle, &g_SvcStatus);

    g_SvcStatus.dwCurrentState = SERVICE_RUNNING;
    SetServiceStatus(g_SvcStatusHandle, &g_SvcStatus);

    run_daemon_loop();

    g_SvcStatus.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(g_SvcStatusHandle, &g_SvcStatus);
}

int wmain(int argc, wchar_t **argv) {
    if (argc >= 3 && wcscmp(argv[1], L"--capture") == 0) {
        return capture_desktop_png(argv[2]);
    }
    if (argc >= 2 && wcscmp(argv[1], L"--console") == 0) {
        g_ConsoleMode = TRUE;
        run_daemon_loop();
        return 0;
    }

    SERVICE_TABLE_ENTRYW table[2] = {
        { (LPWSTR)WDB_SERVICE_NAME, svc_main },
        { NULL, NULL }
    };
    if (!StartServiceCtrlDispatcherW(table)) {
        /* Fallback when invoked manually from console */
        g_ConsoleMode = TRUE;
        run_daemon_loop();
    }
    return 0;
}
