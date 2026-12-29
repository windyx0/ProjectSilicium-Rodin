#ifndef _MT6899_XIAOMI_PD_H_
#define _MT6899_XIAOMI_PD_H_

#include <ntddk.h>
#include "mt6899_batt_log.h"
#include "mt6899_mt6375.h"

//
// Xiaomi 0x2717 USB-PD UVDM Auth (Pure C, integer-only kernel-mode SHA-256 + HMAC-SHA256)
// Verified against /vendor/bin/batterysecret (rodin):
//   seeds @ 0x1001c (10 x 16B)
//   keys  @ 0x100bc (10 x 32B)
//

static __inline ULONG XmRotr32(_In_ ULONG x, _In_ ULONG n) {
    return (x >> n) | (x << (32U - n));
}

static __inline ULONG XmLoadBe32(_In_reads_(4) const UCHAR *p) {
    return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | ((ULONG)p[3]);
}

static __inline VOID XmStoreBe32(_Out_writes_(4) UCHAR *p, _In_ ULONG v) {
    p[0] = (UCHAR)((v >> 24) & 0xFFU);
    p[1] = (UCHAR)((v >> 16) & 0xFFU);
    p[2] = (UCHAR)((v >> 8) & 0xFFU);
    p[3] = (UCHAR)(v & 0xFFU);
}

static __inline ULONG XmBswap32(_In_ ULONG v) {
    return ((v & 0x000000FFUL) << 24) |
           ((v & 0x0000FF00UL) << 8)  |
           ((v & 0x00FF0000UL) >> 8)  |
           ((v & 0xFF000000UL) >> 24);
}

static const ULONG g_XmSha256K[64] = {
    0x428A2F98UL, 0x71374491UL, 0xB5C0FBCFUL, 0xE9B5DBA5UL, 0x3956C25BUL, 0x59F111F1UL, 0x923F82A4UL, 0xAB1C5ED5UL,
    0xD807AA98UL, 0x12835B01UL, 0x243185BEUL, 0x550C7DC3UL, 0x72BE5D74UL, 0x80DEB1FEUL, 0x9BDC06A7UL, 0xC19BF174UL,
    0xE49B69C1UL, 0xEFBE4786UL, 0x0FC19DC6UL, 0x240CA1CCUL, 0x2DE92C6FUL, 0x4A7484AAUL, 0x5CB0A9DCUL, 0x76F988DAUL,
    0x983E5152UL, 0xA831C66DUL, 0xB00327C8UL, 0xBF597FC7UL, 0xC6E00BF3UL, 0xD5A79147UL, 0x06CA6351UL, 0x14292967UL,
    0x27B70A85UL, 0x2E1B2138UL, 0x4D2C6DFCUL, 0x53380D13UL, 0x650A7354UL, 0x766A0ABBUL, 0x81C2C92EUL, 0x92722C85UL,
    0xA2BFE8A1UL, 0xA81A664BUL, 0xC24B8B70UL, 0xC76C51A3UL, 0xD192E819UL, 0xD6990624UL, 0xF40E3585UL, 0x106AA070UL,
    0x19A4C116UL, 0x1E376C08UL, 0x2748774CUL, 0x34B0BCB5UL, 0x391C0CB3UL, 0x4ED8AA4AUL, 0x5B9CCA4FUL, 0x682E6FF3UL,
    0x748F82EEUL, 0x78A5636FUL, 0x84C87814UL, 0x8CC70208UL, 0x90BEFFFAUL, 0xA4506CEBUL, 0xBEF9A3F7UL, 0xC67178F2UL
};

typedef struct _XM_SHA256_CTX {
    ULONG     State[8];
    ULONGLONG BitLen;
    ULONG     BufLen;
    UCHAR     Buf[64];
} XM_SHA256_CTX;

static __inline VOID XmSha256Transform(_Inout_ XM_SHA256_CTX *Ctx, _In_reads_(64) const UCHAR *Block) {
    ULONG w[64];
    for (ULONG i = 0; i < 16; i++) {
        w[i] = XmLoadBe32(Block + i * 4U);
    }
    for (ULONG i = 16; i < 64; i++) {
        ULONG s0 = XmRotr32(w[i - 15], 7) ^ XmRotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        ULONG s1 = XmRotr32(w[i - 2], 17) ^ XmRotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    ULONG a = Ctx->State[0], b = Ctx->State[1], c = Ctx->State[2], d = Ctx->State[3];
    ULONG e = Ctx->State[4], f = Ctx->State[5], g = Ctx->State[6], h = Ctx->State[7];

    for (ULONG i = 0; i < 64; i++) {
        ULONG s1 = XmRotr32(e, 6) ^ XmRotr32(e, 11) ^ XmRotr32(e, 25);
        ULONG ch = (e & f) ^ ((~e) & g);
        ULONG t1 = h + s1 + ch + g_XmSha256K[i] + w[i];
        ULONG s0 = XmRotr32(a, 2) ^ XmRotr32(a, 13) ^ XmRotr32(a, 22);
        ULONG maj = (a & b) ^ (a & c) ^ (b & c);
        ULONG t2 = s0 + maj;

        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }

    Ctx->State[0] += a; Ctx->State[1] += b; Ctx->State[2] += c; Ctx->State[3] += d;
    Ctx->State[4] += e; Ctx->State[5] += f; Ctx->State[6] += g; Ctx->State[7] += h;
}

static __inline VOID XmSha256Init(_Out_ XM_SHA256_CTX *Ctx) {
    Ctx->State[0] = 0x6A09E667UL; Ctx->State[1] = 0xBB67AE85UL;
    Ctx->State[2] = 0x3C6EF372UL; Ctx->State[3] = 0xA54FF53AUL;
    Ctx->State[4] = 0x510E527FUL; Ctx->State[5] = 0x9B05688CUL;
    Ctx->State[6] = 0x1F83D9ABUL; Ctx->State[7] = 0x5BE0CD19UL;
    Ctx->BitLen = 0;
    Ctx->BufLen = 0;
}

static __inline VOID XmSha256Update(_Inout_ XM_SHA256_CTX *Ctx, _In_reads_(Len) const UCHAR *Data, _In_ ULONG Len) {
    for (ULONG i = 0; i < Len; i++) {
        Ctx->Buf[Ctx->BufLen++] = Data[i];
        if (Ctx->BufLen == 64U) {
            XmSha256Transform(Ctx, Ctx->Buf);
            Ctx->BitLen += 512ULL;
            Ctx->BufLen = 0;
        }
    }
}

static __inline VOID XmSha256Final(_Inout_ XM_SHA256_CTX *Ctx, _Out_writes_(32) UCHAR *Out) {
    Ctx->BitLen += (ULONGLONG)Ctx->BufLen * 8ULL;
    Ctx->Buf[Ctx->BufLen++] = 0x80U;
    if (Ctx->BufLen > 56U) {
        while (Ctx->BufLen < 64U) Ctx->Buf[Ctx->BufLen++] = 0;
        XmSha256Transform(Ctx, Ctx->Buf);
        Ctx->BufLen = 0;
    }
    while (Ctx->BufLen < 56U) Ctx->Buf[Ctx->BufLen++] = 0;
    XmStoreBe32(Ctx->Buf + 56, (ULONG)(Ctx->BitLen >> 32));
    XmStoreBe32(Ctx->Buf + 60, (ULONG)(Ctx->BitLen & 0xFFFFFFFFULL));
    XmSha256Transform(Ctx, Ctx->Buf);
    for (ULONG i = 0; i < 8; i++) {
        XmStoreBe32(Out + i * 4U, Ctx->State[i]);
    }
}

static __inline VOID XmHmacSha256(
    _In_reads_(KeyLen) const UCHAR *Key,
    _In_ ULONG KeyLen,
    _In_reads_(MsgLen) const UCHAR *Msg,
    _In_ ULONG MsgLen,
    _Out_writes_(32) UCHAR *Out32
) {
    UCHAR kPad[64];
    UCHAR iPad[64];
    UCHAR oPad[64];
    UCHAR inner[32];
    XM_SHA256_CTX ctx;

    RtlZeroMemory(kPad, sizeof(kPad));
    if (KeyLen > 64U) {
        XmSha256Init(&ctx);
        XmSha256Update(&ctx, Key, KeyLen);
        XmSha256Final(&ctx, kPad);
    } else {
        for (ULONG i = 0; i < KeyLen; i++) kPad[i] = Key[i];
    }

    for (ULONG i = 0; i < 64U; i++) {
        iPad[i] = (UCHAR)(kPad[i] ^ 0x36U);
        oPad[i] = (UCHAR)(kPad[i] ^ 0x5CU);
    }

    XmSha256Init(&ctx);
    XmSha256Update(&ctx, iPad, 64U);
    XmSha256Update(&ctx, Msg, MsgLen);
    XmSha256Final(&ctx, inner);

    XmSha256Init(&ctx);
    XmSha256Update(&ctx, oPad, 64U);
    XmSha256Update(&ctx, inner, 32U);
    XmSha256Final(&ctx, Out32);
}

static const UCHAR g_XiaomiSeeds[10][16] = {
    { 0xD6,0xE9,0x77,0x05,0x06,0xC7,0xF5,0xF4,0xDF,0x7A,0x40,0x00,0x8C,0x74,0x67,0xB8 },
    { 0x09,0x60,0x4E,0xB9,0xAD,0x37,0xE1,0x7B,0xD6,0xB2,0xA4,0xF2,0xA3,0x51,0x59,0x84 },
    { 0xF6,0x29,0x5C,0xE3,0xBD,0xE8,0x67,0x8C,0x9F,0xFE,0xAB,0x61,0x60,0x98,0xAB,0xA0 },
    { 0xAE,0x0C,0x8E,0xE9,0xB0,0x5B,0xA2,0x33,0x79,0x9B,0xAD,0xCB,0x9F,0xA2,0x2B,0x41 },
    { 0x56,0xB7,0x47,0x0C,0x9D,0x6F,0x22,0xCA,0x00,0x3E,0x40,0x32,0x6F,0xA7,0x7E,0xB5 },
    { 0x60,0x19,0xB4,0x57,0xCD,0x77,0xFD,0x5F,0xED,0xFF,0xDC,0x3D,0x0E,0xD0,0x61,0x06 },
    { 0x09,0xE4,0x7C,0x32,0x76,0x0F,0xB2,0xFA,0xCF,0xC5,0x84,0x3D,0xF0,0x71,0x64,0x65 },
    { 0xA6,0x01,0x93,0x4C,0x14,0x03,0xBF,0xD9,0x55,0xEB,0xD7,0x7F,0x50,0x9B,0xA1,0x7F },
    { 0x3E,0x02,0xB4,0x4E,0x19,0xDC,0x24,0xF4,0x38,0xE6,0x2F,0x02,0x6A,0xDE,0x4A,0xA7 },
    { 0x34,0x3D,0x6B,0x41,0xB9,0x00,0xBE,0xB4,0xC8,0xBF,0x0E,0x8F,0xA7,0xDF,0x8C,0x13 }
};

static const UCHAR g_XiaomiKeys[10][32] = {
    { 0x5C,0x4D,0x41,0x79,0xDA,0x15,0x01,0xED,0x11,0x74,0x74,0x92,0xE2,0x60,0x83,0xD9,
      0x6B,0x8F,0xBC,0x73,0xC8,0x2E,0x7B,0xDF,0x5D,0x32,0x55,0xC2,0xA0,0x36,0xA1,0xDC },
    { 0x45,0x54,0xEA,0x90,0x7F,0xC3,0x25,0x0D,0x20,0x78,0xBD,0x62,0x77,0xD6,0xCF,0x0C,
      0xB8,0x23,0xE6,0x22,0x58,0xD0,0x87,0x37,0x8A,0xF2,0x9C,0x46,0x6B,0x10,0x10,0x26 },
    { 0x83,0xD3,0x06,0x25,0xCB,0x0F,0x7C,0xE6,0xD4,0x96,0x49,0xFF,0x4C,0xFC,0xF9,0xCE,
      0xBE,0x62,0x46,0x9B,0x57,0xE3,0x1B,0xA6,0x2D,0x01,0xDE,0x28,0x10,0xFF,0x62,0x1A },
    { 0xA1,0x44,0x73,0x05,0x16,0x6B,0x4A,0x78,0x6D,0xF5,0xDD,0xD7,0x07,0xA8,0x36,0x0A,
      0x73,0x28,0xCE,0xD7,0x03,0x84,0x87,0x60,0x7F,0xA2,0x11,0x28,0xA1,0x5D,0x18,0x64 },
    { 0xE4,0xFB,0x00,0xAF,0xD1,0x51,0x86,0xAF,0x1A,0x44,0x50,0x20,0x05,0xD3,0xD1,0xB0,
      0xB1,0xE9,0xD1,0xA6,0x36,0xA5,0x1C,0x26,0x34,0x94,0x22,0xE7,0xDB,0xAD,0xC2,0x73 },
    { 0x46,0xB8,0xCA,0xE9,0xA4,0x6A,0x32,0x54,0xEE,0x55,0x12,0x82,0xCF,0x07,0xB7,0xBB,
      0x6B,0x2E,0xF1,0x2B,0xF6,0x15,0x46,0x3C,0x23,0x9B,0xB6,0x3B,0x98,0x4E,0x42,0xA9 },
    { 0xEA,0xF4,0x5B,0x6F,0xF3,0xCC,0xCE,0x76,0x9E,0x82,0xBD,0x0B,0x00,0x7B,0x69,0xC4,
      0x06,0xA6,0x6B,0x98,0xF4,0x27,0xA2,0xBB,0xE4,0x55,0xD1,0xFF,0xCB,0x1E,0xCD,0xCC },
    { 0xE7,0x87,0xDB,0x56,0x8B,0x7D,0x70,0x4D,0x29,0xCC,0x50,0xA2,0xBB,0x1E,0x97,0x1F,
      0x6F,0x1F,0xD7,0xFE,0x96,0x04,0xDE,0xB4,0xD4,0xA1,0xA7,0xA7,0x2C,0x63,0xFF,0x42 },
    { 0xB5,0xF7,0x04,0xA7,0x5D,0x0D,0xB5,0x4A,0x0B,0x5E,0x73,0x17,0x79,0x94,0x9B,0x32,
      0x11,0x05,0xAD,0xC9,0xD5,0xC0,0x85,0x8C,0x50,0xEF,0xC9,0xBF,0x92,0x89,0x2C,0xF4 },
    { 0xDF,0x47,0xCC,0x32,0x49,0x83,0x3B,0xDE,0xFE,0xB4,0xA0,0x4A,0x25,0x74,0x89,0xFC,
      0x75,0x00,0xD8,0x27,0xB2,0xB6,0x6B,0x26,0x89,0xBD,0xED,0x7F,0xFE,0x49,0x46,0x5E }
};

static __inline BOOLEAN PdSendVdmWaitReply(
    _In_opt_ volatile UCHAR *I2c5Base,
    _Inout_ PMT6375_PD_STATE Pd,
    _In_reads_(TxCount) const ULONG *TxVdos,
    _In_ UCHAR TxCount,
    _Out_writes_(PD_MAX_CAPS) PULONG OutRxVdos,
    _Out_ PUCHAR OutRxCount,
    _In_ ULONG TimeoutMs,
    _In_opt_ PBATT_LOGGER Log
) {
    *OutRxCount = 0;
    for (ULONG i = 0; i < PD_MAX_CAPS; i++) OutRxVdos[i] = 0;
    if (!I2c5Base || TxCount == 0 || TxCount > PD_MAX_CAPS) return FALSE;

    if (!PdSendMsg(I2c5Base, Pd, PD_DATA_VENDOR_DEF, TxCount, TxVdos, Log)) {
        BattLogWrite(Log, "XM: VDM TX hdr=0x%08X cnt=%u failed", TxVdos[0], TxCount);
        return FALSE;
    }

    ULONGLONG startMs = BattTickMs();
    for (;;) {
        ULONG elapsed = (ULONG)(BattTickMs() - startMs);
        if (elapsed >= TimeoutMs) {
            return FALSE;
        }
        UCHAR msgType = 0, numObj = 0;
        ULONG objs[PD_MAX_CAPS];
        PD_RX_RESULT res = PdPollRx(I2c5Base, Pd, &msgType, &numObj, objs, TimeoutMs - elapsed, Log);
        if (res == PD_RX_MSG) {
            if (msgType == PD_DATA_VENDOR_DEF && numObj > 0U) {
                for (UCHAR i = 0; i < numObj; i++) OutRxVdos[i] = objs[i];
                *OutRxCount = numObj;
                return TRUE;
            }
            if (msgType == PD_DATA_SOURCE_CAP && numObj > 0U) {
                PdParseSourceCaps(Pd, numObj, objs, Log);
            }
            if (numObj == 0U && (msgType == PD_CTRL_NOT_SUPPORTED || msgType == PD_CTRL_REJECT)) {
                return FALSE;
            }
        } else if (res == PD_RX_HARD_RESET || res == PD_RX_ERROR || res == PD_RX_TIMEOUT) {
            return FALSE;
        }
    }
}

static __inline BOOLEAN PdHasPpsCap(_In_ const MT6375_PD_STATE *Pd) {
    if (!Pd->CapsValid) return FALSE;
    for (UCHAR i = 0; i < Pd->CapCount; i++) {
        if (Pd->Caps[i].IsPps) return TRUE;
    }
    return FALSE;
}

static __inline VOID XmLogVdos(
    _In_opt_ PBATT_LOGGER Log,
    _In_z_ const CHAR *Tag,
    _In_reads_(Cnt) const ULONG *Vdos,
    _In_ UCHAR Cnt
) {
    BattLogWrite(Log, "XM: %s cnt=%u v0=0x%08X v1=0x%08X v2=0x%08X v3=0x%08X v4=0x%08X",
        Tag, Cnt,
        (Cnt > 0) ? Vdos[0] : 0UL,
        (Cnt > 1) ? Vdos[1] : 0UL,
        (Cnt > 2) ? Vdos[2] : 0UL,
        (Cnt > 3) ? Vdos[3] : 0UL,
        (Cnt > 4) ? Vdos[4] : 0UL);
}

static __inline BOOLEAN PdRunXiaomiAuth(
    _In_opt_ volatile UCHAR *I2c5Base,
    _Inout_ PMT6375_PD_STATE Pd,
    _In_opt_ PBATT_LOGGER Log
) {
    if (!I2c5Base) return FALSE;
    Pd->XiaomiAuthAttempted = TRUE;
    Pd->XiaomiAuthVerified = FALSE;

    // 1. Swap data role UFP -> DFP so we can initiate Discover Identity / SVIDs / UVDM
    BOOLEAN forcedDfp = FALSE;
    if (!PdRequestDrSwapToDfp(I2c5Base, Pd, Log)) {
        BattLogWrite(Log, "XM: DR_Swap failed/rejected, trying Discover Identity as DFP anyway");
        Pd->DataRoleDfp = TRUE;
        BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MSG_HEADER_INFO, 0x0AU);
        forcedDfp = TRUE;
    }
    MtkDelayMs(20);

    // 2. Discover Identity (0xFF008001)
    ULONG tx[7];
    ULONG rx[PD_MAX_CAPS];
    UCHAR rxCnt = 0;
    ULONG discPid = 0;
    ULONG discVid = 0;
    tx[0] = 0xFF008001UL;
    if (PdSendVdmWaitReply(I2c5Base, Pd, tx, 1, rx, &rxCnt, 350UL, Log)) {
        XmLogVdos(Log, "DiscID", rx, rxCnt);
        if (rxCnt >= 2U) discVid = rx[1] & 0xFFFFUL;
        if (rxCnt >= 4U) discPid = rx[3] & 0xFFFFUL;
    } else {
        BattLogWrite(Log, "XM: Discover Identity timeout");
    }

    // 3. Discover SVIDs (0xFF008002)
    tx[0] = 0xFF008002UL;
    USHORT xmSvid = 0;
    if (PdSendVdmWaitReply(I2c5Base, Pd, tx, 1, rx, &rxCnt, 350UL, Log)) {
        XmLogVdos(Log, "DiscSVID", rx, rxCnt);
        for (UCHAR i = 1; i < rxCnt; i++) {
            USHORT hi = (USHORT)((rx[i] >> 16) & 0xFFFFUL);
            USHORT lo = (USHORT)(rx[i] & 0xFFFFUL);
            if (hi == 0x2717U || lo == 0x2717U) { xmSvid = 0x2717U; break; }
            if (hi == 0x2B01U || lo == 0x2B01U) { xmSvid = 0x2B01U; break; }
        }
    } else {
        BattLogWrite(Log, "XM: Discover SVIDs timeout");
    }

    if (xmSvid == 0) {
        if (discVid == 0x2717UL) {
            xmSvid = 0x2717U;
        } else {
            if (forcedDfp) {
                Pd->DataRoleDfp = FALSE;
                BattI2cWrite8(I2c5Base, MT6375_TCPC_ADDR, TCPC_REG_MSG_HEADER_INFO, 0x02U);
            }
            BattLogWrite(Log, "XM: non-Xiaomi PD adapter (vid=0x%04lX pid=0x%04lX)", discVid, discPid);
            return FALSE;
        }
    }

    BattLogWrite(Log, "XM: detected svid=0x%04X vid=0x%04lX pid=0x%04lX", xmSvid, discVid, discPid);
    ULONG hdrBase = ((ULONG)xmSvid << 16) | 0x0100UL;

    // 4. UVDM cmd=1, cmd=2, cmd=3
    ULONG cmd2Vdo1 = 0;
    UCHAR cmd2Cnt = 0;
    tx[0] = hdrBase | 1UL;
    if (PdSendVdmWaitReply(I2c5Base, Pd, tx, 1, rx, &rxCnt, 350UL, Log)) {
        XmLogVdos(Log, "cmd1", rx, rxCnt);
    }
    tx[0] = hdrBase | 2UL;
    if (PdSendVdmWaitReply(I2c5Base, Pd, tx, 1, rx, &rxCnt, 350UL, Log)) {
        XmLogVdos(Log, "cmd2", rx, rxCnt);
        cmd2Cnt = rxCnt;
        if (rxCnt >= 2U) cmd2Vdo1 = rx[1];
    }
    tx[0] = hdrBase | 3UL;
    if (PdSendVdmWaitReply(I2c5Base, Pd, tx, 1, rx, &rxCnt, 350UL, Log)) {
        XmLogVdos(Log, "cmd3", rx, rxCnt);
    }

    ULONG adapterId = (discPid != 0) ? discPid : ((cmd2Cnt >= 2U) ? cmd2Vdo1 : 0UL);
    Pd->AdapterId = adapterId;

    // 5. UVDM cmd=4: send session seed[idx] (BE32 words)
    LARGE_INTEGER pc = KeQueryPerformanceCounter(NULL);
    ULONG rng = (ULONG)(pc.QuadPart ^ (pc.QuadPart >> 32) ^ BattTickMs());
    ULONG idx = (ULONG)(BattTickMs() % 10ULL);
    tx[0] = hdrBase | 4UL;
    for (ULONG i = 0; i < 4U; i++) {
        tx[1 + i] = XmLoadBe32(&g_XiaomiSeeds[idx][i * 4U]);
    }
    if (PdSendVdmWaitReply(I2c5Base, Pd, tx, 5, rx, &rxCnt, 600UL, Log)) {
        XmLogVdos(Log, "cmd4", rx, rxCnt);
        MtkDelayMs(15);
    } else {
        BattLogWrite(Log, "XM: cmd4 timeout (idx=%lu)", idx);
    }

    // 6. UVDM cmd=5: send 16 random bytes (BE32 words)
    UCHAR randBytes[16];
    for (ULONG i = 0; i < 16U; i++) {
        rng = rng * 1664525UL + 1013904223UL;
        randBytes[i] = (UCHAR)((rng >> 16) & 0xFFU);
    }
    tx[0] = hdrBase | 5UL;
    for (ULONG i = 0; i < 4U; i++) {
        tx[1 + i] = XmLoadBe32(&randBytes[i * 4U]);
    }
    if (!PdSendVdmWaitReply(I2c5Base, Pd, tx, 5, rx, &rxCnt, 1000UL, Log) || rxCnt < 5U) {
        XmLogVdos(Log, "cmd5_fail", rx, rxCnt);
        return FALSE;
    }
    XmLogVdos(Log, "cmd5", rx, rxCnt);

    // 7. Compute HMAC-SHA256(key[idx], 32, randBytes[0..15] || BE32(adapterId), 20)
    UCHAR msg20[20];
    UCHAR digest[32];
    for (ULONG i = 0; i < 16U; i++) msg20[i] = randBytes[i];
    XmStoreBe32(&msg20[16], adapterId);
    XmHmacSha256(g_XiaomiKeys[idx], 32U, msg20, 20U, digest);

    ULONG d0 = XmLoadBe32(&digest[0]);
    ULONG d1 = XmLoadBe32(&digest[4]);
    ULONG d2 = XmLoadBe32(&digest[8]);
    ULONG d3 = XmLoadBe32(&digest[12]);
    BOOLEAN matched =
        (rx[1] == d0 && rx[2] == d1 && rx[3] == d2 && rx[4] == d3) ||
        (rx[1] == XmBswap32(d0) && rx[2] == XmBswap32(d1) && rx[3] == XmBswap32(d2) && rx[4] == XmBswap32(d3));

    if (!matched && cmd2Cnt >= 2U && cmd2Vdo1 != adapterId) {
        XmStoreBe32(&msg20[16], cmd2Vdo1);
        XmHmacSha256(g_XiaomiKeys[idx], 32U, msg20, 20U, digest);
        d0 = XmLoadBe32(&digest[0]);
        d1 = XmLoadBe32(&digest[4]);
        d2 = XmLoadBe32(&digest[8]);
        d3 = XmLoadBe32(&digest[12]);
        matched =
            (rx[1] == d0 && rx[2] == d1 && rx[3] == d2 && rx[4] == d3) ||
            (rx[1] == XmBswap32(d0) && rx[2] == XmBswap32(d1) && rx[3] == XmBswap32(d2) && rx[4] == XmBswap32(d3));
        if (matched) {
            adapterId = cmd2Vdo1;
            Pd->AdapterId = adapterId;
        }
    }

    BattLogWrite(Log, "XM: auth idx=%lu id=0x%08lX match=%u exp=%08lX%08lX%08lX%08lX got=%08lX%08lX%08lX%08lX",
        idx, adapterId, matched ? 1 : 0, d0, d1, d2, d3, rx[1], rx[2], rx[3], rx[4]);
    Pd->XiaomiAuthVerified = matched;

    // 8. UVDM cmd=6, cmd=7, and reverse auth cmd=8 (digest[16..31])
    tx[0] = hdrBase | 6UL;
    tx[1] = 0x00000001UL;
    if (PdSendVdmWaitReply(I2c5Base, Pd, tx, 2, rx, &rxCnt, 350UL, Log)) {
        XmLogVdos(Log, "cmd6", rx, rxCnt);
    }
    tx[0] = hdrBase | 7UL;
    tx[1] = 0x00000001UL;
    if (PdSendVdmWaitReply(I2c5Base, Pd, tx, 2, rx, &rxCnt, 350UL, Log)) {
        XmLogVdos(Log, "cmd7", rx, rxCnt);
    }
    if (matched) {
        tx[0] = hdrBase | 8UL;
        for (ULONG i = 0; i < 4U; i++) {
            tx[1 + i] = XmLoadBe32(&digest[16U + i * 4U]);
        }
        if (PdSendVdmWaitReply(I2c5Base, Pd, tx, 5, rx, &rxCnt, 800UL, Log)) {
            XmLogVdos(Log, "cmd8", rx, rxCnt);
        } else {
            BattLogWrite(Log, "XM: cmd8 timeout");
        }
    }

    // 9. Wait for updated Source_Capabilities (or request Get_Source_Cap to pull pdo5/6/7 PPS)
    PdWaitSourceCapMsg(I2c5Base, Pd, 500UL, Log);
    if (!PdHasPpsCap(Pd) || Pd->CapCount <= 4U) {
        if (PdSendMsg(I2c5Base, Pd, PD_CTRL_GET_SOURCE_CAP, 0, NULL, Log)) {
            PdWaitSourceCapMsg(I2c5Base, Pd, 500UL, Log);
        }
    }

    BOOLEAN hasPps = PdHasPpsCap(Pd);
    // Immediately send a 5V Fixed Request after receiving the new 7-PDO Source_Capabilities
    // to satisfy USB-PD tSenderResponse (~30ms) and enter PE_SNK_Ready before CP_ENTRY delays!
    if (Pd->CapsValid && Pd->CapCount > 0U) {
        const PD_CAP_ENTRY *c0 = &Pd->Caps[0];
        ULONG opMa0 = (c0->MaxMa > 0UL && c0->MaxMa <= 3000UL) ? c0->MaxMa : 3000UL;
        PdRequestFixed(I2c5Base, Pd, c0->ObjPos, opMa0, opMa0, Log);
    }
    BattLogWrite(Log, "XM: done verified=%u caps=%u hasPps=%u", matched ? 1 : 0, Pd->CapCount, hasPps ? 1 : 0);
    return hasPps;
}

#endif // _MT6899_XIAOMI_PD_H_
