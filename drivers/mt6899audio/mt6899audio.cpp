#include <ntddk.h>
#include <stdarg.h>
#include <ntstrsafe.h>
#include <initguid.h>
#include <portcls.h>
#include <ks.h>
#include <ksmedia.h>
#include "mt6899_hw.h"

#define MT6899_AUDIO_TAG 'duAM'

static __inline BOOLEAN AudioGuidEq(_In_ REFIID a, _In_ REFIID b) {
    return RtlEqualMemory(&a, &b, sizeof(GUID)) ? TRUE : FALSE;
}

void* __cdecl operator new(size_t Size, POOL_TYPE PoolType, ULONG Tag) {
    PVOID p = ExAllocatePoolWithTag(PoolType, Size, Tag);
    if (p) RtlZeroMemory(p, Size);
    return p;
}

void __cdecl operator delete(PVOID Ptr) noexcept {
    if (Ptr) ExFreePoolWithTag(Ptr, MT6899_AUDIO_TAG);
}

void __cdecl operator delete(PVOID Ptr, size_t) noexcept {
    if (Ptr) ExFreePoolWithTag(Ptr, MT6899_AUDIO_TAG);
}

// ---------------------------------------------------------------------------
// Hardware definitions (verified from fdt.dts, clk-mt6899*.ko, mtk-scpsys-mt6899.ko,
// snd-soc-mt6899-afe.ko, snd-soc-aw882xx.ko)
// ---------------------------------------------------------------------------
#define MT6899_TOPCKGEN_PHYS     0x10000000ULL
#define MT6899_APMIXED_PHYS      0x1000C000ULL
#define MT6899_INFRA_AO_PHYS     0x1002C000ULL
#define MT6899_AFE_PHYS          0x11050000ULL
#define MT6899_AFE_LEN           0x10000UL
#define MT6899_IMP_IIC_W_PHYS    0x11E01000ULL
#define MT6899_I2C6_LEN          0x1000UL

#define SPM_POWERON_CONFIG_EN_OFF 0x0000UL
#define SPM_AUDIO_PWR_CON_OFF     0x0E14UL
#define MTK_SIP_AUDIO_CONTROL     0xC2000517ULL

// INFRA_IFRBUS_AO bus protection for peri-audio (mtk-scpsys-mt6899.ko)
#define INFRA_AO_BP_EN_OFF       0x00E0UL
#define INFRA_AO_BP_CLR_OFF      0x00E8UL
#define INFRA_AO_BP_STA_OFF      0x00ECUL
#define INFRA_AO_AUDIO_BP_MASK   0x00000040UL

// PERICFG_AO audio clock gates (perao2_cg_regs: sta=0x18, clr=0x38, set=0x34)
#define PERIAO2_CG_STA_OFF       0x0018UL
#define PERIAO2_CG_SET_OFF       0x0034UL
#define PERIAO2_CG_CLR_OFF       0x0038UL
#define PERIAO2_AUDIO_MASK       0x00000007UL // bits 0=slv, 1=mst, 2=intbus

// IMP_IIC_WRAP_W I2C6 clock gate (impw_cg_regs: sta=0xE00, clr=0xE04, set=0xE08)
#define IMPW_CG_STA_OFF          0x0E00UL
#define IMPW_CG_CLR_OFF          0x0E04UL
#define IMPW_CG_SET_OFF          0x0E08UL
#define IMPW_I2C6_BIT            0x00000001UL

// APMIXEDSYS APLL1 (180.6336 MHz, 44.1k family) & APLL2 (196.608 MHz, 48k family)
#define APMIXED_TUNER_EN_OFF     0x000CUL
#define APMIXED_APLL1_TUNER_OFF  0x0040UL
#define APMIXED_APLL2_TUNER_OFF  0x0044UL
#define APMIXED_APLL1_CON0_OFF   0x032CUL
#define APMIXED_APLL1_CON2_OFF   0x0330UL
#define APMIXED_APLL2_CON0_OFF   0x0340UL
#define APMIXED_APLL2_CON2_OFF   0x0344UL
#define APMIXED_PLL_EN_STA_OFF   0x0914UL
#define APMIXED_PLL_EN_SET_OFF   0x0918UL
#define APLL1_PCW_180P6336M      0x6F28BD4CUL
#define APLL1_TUNER_180P6336M    0x6F28BD4DUL
#define APLL2_PCW_196P608M       0x78FD5264UL
#define APLL2_TUNER_196P608M     0x78FD5265UL

// TOPCKGEN audio muxes & APLL12 dividers
#define TOP_CLK_CFG_UPDATE_OFF   0x0008UL
#define TOP_AUD_INTBUS_STA_OFF   0x00A0UL
#define TOP_AUD_ENGEN1_STA_OFF   0x00C0UL
#define TOP_AUD_1_STA_OFF        0x00D0UL
#define TOP_AUDIO_H_STA_OFF      0x00E0UL
#define TOP_AUD_DIV0_OFF         0x0320UL
#define TOP_APLL12_DIV_I2SIN0    0x0328UL
#define TOP_APLL12_DIV_I2SOUT0   0x0334UL

// AFE / AUDSYS register offsets
#define AFE_AUDIO_TOP_CON0_OFF   0x0000UL
#define AFE_AUDIO_TOP_CON1_OFF   0x0004UL
#define AFE_AUDIO_TOP_CON2_OFF   0x0008UL
#define AFE_AUDIO_TOP_CON3_OFF   0x000CUL
#define AFE_AUDIO_TOP_CON4_OFF   0x0010UL
#define AFE_ENGEN_CON0_OFF       0x0014UL
#define AFE_APLL1_TUNER_CFG_OFF  0x0030UL
#define AFE_APLL2_TUNER_CFG_OFF  0x0038UL
#define AFE_TOP_CTL_0060_OFF     0x0060UL

#define AFE_ETDM_IN0_CON0_OFF    0x1300UL
#define AFE_ETDM_IN0_CON1_OFF    0x1304UL
#define AFE_ETDM_IN0_CON2_OFF    0x1308UL
#define AFE_ETDM_IN0_CON3_OFF    0x130CUL
#define AFE_ETDM_IN0_CON4_OFF    0x1310UL
#define AFE_ETDM_IN0_CON8_OFF    0x1320UL
#define AFE_ETDM_IN0_CON9_OFF    0x1324UL

#define AFE_ETDM_OUT0_CON0_OFF   0x1480UL
#define AFE_ETDM_OUT0_CON1_OFF   0x1484UL
#define AFE_ETDM_OUT0_CON2_OFF   0x1488UL
#define AFE_ETDM_OUT0_CON4_OFF   0x1490UL

#define AFE_ETDM_0_3_COWORK_OFF  0x1680UL

#define AFE_CONN_I2SOUT0_CH1_OFF 0x2E04UL
#define AFE_CONN_I2SOUT0_CH2_OFF 0x2E24UL

#define AFE_DAC_CON0_OFF         0x4380UL
#define AFE_CTRL_4400_OFF        0x4400UL

#define AFE_DL0_BASE_MSB_OFF     0x4440UL
#define AFE_DL0_BASE_OFF         0x4444UL
#define AFE_DL0_CUR_MSB_OFF      0x4448UL
#define AFE_DL0_CUR_OFF          0x444CUL
#define AFE_DL0_END_MSB_OFF      0x4450UL
#define AFE_DL0_END_OFF          0x4454UL
#define AFE_DL0_CON0_OFF         0x4460UL
#define AFE_MEMIF_ON_BIT         (1UL << 28)
#define AFE_DL0_ON_BIT           AFE_MEMIF_ON_BIT
#define AFE_VUL0_BASE_MSB_OFF    0x4D60UL
#define AFE_VUL0_BASE_OFF        0x4D64UL
#define AFE_VUL0_CUR_MSB_OFF     0x4D68UL
#define AFE_VUL0_CUR_OFF         0x4D6CUL
#define AFE_VUL0_END_MSB_OFF     0x4D70UL
#define AFE_VUL0_END_OFF         0x4D74UL
#define AFE_VUL0_CON0_OFF        0x4D80UL

#define TOP_AUD_MTKAIF_CFG_OFF   0x032CUL // TOPCKGEN MTKAIF calibration control (bit0=en, bit2=clk)
#define TOP_AUD_MTKAIF_MON_OFF   0x0330UL // TOPCKGEN MTKAIF calibration monitor (bits 28..30=done, [11:0]=cycles)

#define AFE_ADDA_UL_SRC_CON0_OFF 0x0BD0UL // bit0=enable, mask 0x000E0780 val 0x00060400 for 48kHz AMIC
#define AFE_ADDA_UL_SRC_CON1_OFF 0x0BD4UL // bit4=FIFO PDN (0=active, 1=off)
#define AFE_ADDA_UL_IIR_0_OFF    0x0BECUL
#define AFE_ADDA_UL_IIR_1_OFF    0x0BF0UL
#define AFE_ADDA_UL_IIR_2_OFF    0x0BF4UL
#define AFE_ADDA_UL_IIR_3_OFF    0x0BF8UL
#define AFE_ADDA_UL_IIR_4_OFF    0x0BFCUL
#define AFE_ADDA_MTKAIF_CFG0_OFF 0x1190UL // protocol 2: 0x80010000
#define AFE_ADDA_MTKAIF_RX0_OFF  0x1198UL // bit0=0 for AMIC (1=DMIC)
#define AFE_ADDA_MTKAIF_RX2_OFF  0x11A0UL // bit8 & [15:12] = MISO0/MISO1 cycle diff
#define AFE_ADDA6_MTKAIF_CFG0    0x11F0UL // protocol 2: 0x80010000
#define AFE_ADDA6_MTKAIF_RX0     0x11F8UL // bit0=0 for AMIC
#define AFE_AUD_PAD_TOP_OFF      0x1204UL // 0xB8 -> 0xB9 for protocol 2

#define AFE_CONN_UL0_CH1_OFF     0x22C0UL // bit 16 = ADDA_UL_CH1 -> UL0_CH1
#define AFE_CONN_UL0_CH2_OFF     0x22E0UL // bit 17 = ADDA_UL_CH2 -> UL0_CH2

#define MTK_GPIO_AUD_CLK_MOSI    222
#define MTK_GPIO_AUD_DAT_MOSI    224
#define MTK_GPIO_AUD_DAT_MISO0   229
#define MTK_GPIO_AUD_DAT_MISO1   230
#define MTK_GPIO_AUD_DAT_MISO2   231

#define SPMI_SLAVE_MT6368        5
#define SPMI_SLAVE_MT6685        9

#define MT6685_AUDCLK_DCXO_REG   0x079E // bit 2 = 26MHz audio DCXO enable

#define MT6368_REG_CID           0x0008
#define MT6368_VAUD18_EN_REG     0x1CB2 // bit 0 = VAUD18 LDO enable
#define MT6368_AUD_CKPDN_CON0    0x230C // bits 1,2,5,6 inverted PDN (0=ON)
#define MT6368_AFE_UL_DL_CON0    0x2388 // bit 0 = AFE_ON (master digital AFE enable)
#define MT6368_UL_SRC_CON0_H     0x238A // DMIC mode bits (0x00 for AMIC)
#define MT6368_UL_SRC_CON0_L     0x238B // bit 0=UL_SRC ON, bit 1=0 (AMIC)
#define MT6368_AFE_TOP_CON0      0x238E // bit 1 = AIF Out Mux (0=Normal Path, 1=Sgen)
#define MT6368_AUD_TOP_CKPDN     0x238F // bits 0,2,4,5,7 inverted PDN (0=ON)
#define MT6368_MTKAIF_MISO_MUX0  0x23DE // [1:0]=MISO0 (0=UL1_CH1), [3:2]=MISO1 (1=UL1_CH2)
#define MT6368_MTKAIF_MISO_MUX1  0x23DF // [1:0]=MISO2 (0=UL1_CH1)
#define MT6368_MTKAIF_CFG0       0x23BC // 0x10
#define MT6368_MTKAIF_CFG1       0x23BD // 0x02
#define MT6368_DCC_CLK_CON0      0x23CD
#define MT6368_DCC_CLK_CON1      0x23CE
#define MT6368_DCC_CLK_CON2      0x23CF
#define MT6368_MTKAIF_CAL_M0     0x23D0 // bit7=cal_en, [6:0]=phase
#define MT6368_MTKAIF_CAL_M1     0x23D1
#define MT6368_MTKAIF_CAL_M2     0x23D2
#define MT6368_MTKAIF_TX_CON     0x23D3 // 0x12 -> 0x13 (proto 2 ON), 0x10 (OFF)
#define MT6368_AUDENC_PGA_L_CON  0x2508 // [7:6]=mux (1=AIN0), bit2=prechg, bit1=DCC, bit0=PGA_L_EN
#define MT6368_AUDENC_ADC_L_CON  0x2509 // [6:5]=mux (2=Left PGA), bit4=ADC_L_EN, [2:0]=PGA1 gain (0..4)
#define MT6368_AUDENC_PGA_R_CON  0x250A // [7:6]=mux (1=AIN2), bit2=prechg, bit1=DCC, bit0=PGA_R_EN
#define MT6368_AUDENC_ADC_R_CON  0x250B // [6:5]=mux (2=Right PGA), bit4=ADC_R_EN, [2:0]=PGA2 gain (0..4)
#define MT6368_ADC_CLKGEN_CON    0x2512 // 0x21 normal mode ON
#define MT6368_ADC_L_CAL_MON     0x251D // ADC_L calibration status (retry if 0x00 or 0x1F)
#define MT6368_ADC_R_CAL_MON     0x251E // ADC_R calibration status (retry if 0x00 or 0x1F)
#define MT6368_MICBIAS0_CON0     0x2527 // [6:4]=voltage (7=2.8V), bit0=ON
#define MT6368_MICBIAS0_CON1     0x2528 // 0x00 for mic-type=3 (DCC_ECM_SINGLE)
#define MT6368_MICBIAS1_CON0     0x2529 // 0x60 | 0x01
#define MT6368_MICBIAS1_CON1     0x252A // 0x00
#define MT6368_MICBIAS2_CON0     0x252B // 0x70 | 0x01
#define MT6368_MICBIAS2_CON1     0x252C // 0x00
#define MT6368_CLKSQ_CON0        0x2537 // bit0=CLKSQ Audio ON, bit1=0
#define MT6368_AUDGLB_CON0       0x25A2 // bit4=0 (AUDGLB ON, inverted)
#define AFE_IRQ_MCU_CON0_OFF     0x9D40UL
#define AFE_IRQ_MCU_CNT0_OFF     0x9D44UL
#define AFE_IRQ_MCU_CLR_OFF      0x9D0CUL

// Extra MTK I2C v2 registers (verified from mt6899_i2c_lock.h / i2c-mt65xx.ko)
#define MTK_I2C_LTIMING          0x2C
#define MTK_I2C_IO_CONFIG        0x34
#define MTK_I2C_EXT_CONF         0x40
#define MTK_I2C_SOFTRESET        0x50
#define MTK_I2C_CLOCK_DIV        0x70

// Awinic AW88266A (PID 0x2113) SmartPA I2C addresses (I2C6 @ 0x11E00000)
#define AW882XX_ADDR_L           0x34
#define AW882XX_ADDR_R           0x35
#define AW_GPIO_I2S_BCK          15
#define AW_GPIO_I2S_LRCK         16
#define AW_GPIO_I2S_DI           17
#define AW_GPIO_I2S_DO           18
#define AW_GPIO_SPK_SW           23
#define AW_GPIO_RST_R            63
#define AW_GPIO_RST_L            64
#define AW_GPIO_I2C6_SCL         149
#define AW_GPIO_I2C6_SDA         150

#define AW_REG_ID                0x00
#define AW_REG_SYSST             0x01
#define AW_REG_SYSCTRL           0x04
#define AW_REG_SYSCTRL2          0x05
#define AW_REG_I2SCTRL           0x06
#define AW_REG_I2SCFG1           0x08
#define AW_REG_HAGCCFG4          0x0C

// AW88266A (PID 0x2113) SYSCTRL (0x04) bits
#define AW_SYSCTRL_PWDN          0x0001U
#define AW_SYSCTRL_AMPPD         0x0002U
#define AW_SYSCTRL_HMUTE         0x0100U
#define AW_SYSCTRL_ULS_HMUTE     0x4000U
#define AW_SYSCTRL_IDLE_MASK     (AW_SYSCTRL_ULS_HMUTE | AW_SYSCTRL_HMUTE | AW_SYSCTRL_AMPPD | AW_SYSCTRL_PWDN)

// AW88266A SYSST (0x01) bits
#define AW_SYSST_PLLS_CLKS       0x0011U

// AW88266A I2SCFG1 (0x08) bits
#define AW_I2SCFG1_I2SRXEN       0x0040U

// ---------------------------------------------------------------------------
// File Logger (PASSIVE_LEVEL only -> \SystemRoot\mt6899audio.log)
// ---------------------------------------------------------------------------
extern "C" NTSYSAPI NTSTATUS NTAPI ZwFlushBuffersFile(
    _In_ HANDLE FileHandle,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock
);

static VOID AudioLogWrite(_In_ BOOLEAN Truncate, _In_z_ const CHAR* Fmt, _In_ va_list Args) {
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;

    CHAR buf[384];
    NTSTATUS st = RtlStringCbVPrintfA(buf, sizeof(buf), Fmt, Args);
    if (!NT_SUCCESS(st)) return;

    SIZE_T len = 0;
    if (!NT_SUCCESS(RtlStringCbLengthA(buf, sizeof(buf), &len)) || len == 0) return;

    UNICODE_STRING logPath;
    RtlInitUnicodeString(&logPath, L"\\SystemRoot\\mt6899audio.log");
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &logPath, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    HANDLE hFile = NULL;
    IO_STATUS_BLOCK iosb;
    RtlZeroMemory(&iosb, sizeof(iosb));
    ACCESS_MASK access = (Truncate ? (FILE_GENERIC_WRITE) : FILE_APPEND_DATA) | SYNCHRONIZE;
    ULONG disp = Truncate ? FILE_OVERWRITE_IF : FILE_OPEN_IF;

    st = ZwCreateFile(&hFile, access, &oa, &iosb, NULL,
                      FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE,
                      disp, FILE_SYNCHRONOUS_IO_NONALERT | FILE_WRITE_THROUGH, NULL, 0);
    if (!NT_SUCCESS(st)) return;

    ZwWriteFile(hFile, NULL, NULL, NULL, &iosb, buf, (ULONG)len, NULL, NULL);
    ZwFlushBuffersFile(hFile, &iosb);
    ZwClose(hFile);
}

static VOID AudioLogReset(_In_z_ const CHAR* Fmt, ...) {
    va_list args;
    va_start(args, Fmt);
    AudioLogWrite(TRUE, Fmt, args);
    va_end(args);
}

static VOID AudioLog(_In_z_ const CHAR* Fmt, ...) {
    va_list args;
    va_start(args, Fmt);
    AudioLogWrite(FALSE, Fmt, args);
    va_end(args);
}

// ---------------------------------------------------------------------------
// Global Hardware State shared between WaveRT & Topology miniports
// ---------------------------------------------------------------------------
typedef struct _MT6899_AUDIO_HW {
    volatile UCHAR* AfeBase;
    ULONG           AfeLen;
    volatile UCHAR* I2c6Base;
    ULONG           I2c6Len;
    volatile UCHAR* SpmBase;
    volatile UCHAR* GpioBase;
    volatile UCHAR* TopckgenBase;
    volatile UCHAR* ApmixedBase;
    volatile UCHAR* InfraAoBase;
    volatile UCHAR* PericfgBase;
    volatile UCHAR* ImpIicWBase;
    volatile UCHAR* SpmiBase;

    KMUTEX          I2cMutex;
    KMUTEX          SpmiMutex;
    USHORT          ChipIdL;
    USHORT          ChipIdR;
    BOOLEAN         AfeReady;
    BOOLEAN         SpkReadyL;
    BOOLEAN         SpkReadyR;
    BOOLEAN         CodecReady;

    BOOLEAN         RenderActive;
    BOOLEAN         CaptureActive;
    ULONG           LastDl0PaLow;
    ULONG           LastDl0Size;
    ULONG           ActiveBitsPerSample;
    ULONG           ActiveChannels;
    ULONG           StartLogCount;
    ULONG           CapStartLogCount;

    LONG            MtkaifPhase[3];
    LONG            MtkaifCycle[3];

    LONG            MasterVolume;   // 0..-96 * 65536 (1/65536 dB)
    BOOLEAN         MasterMute;
    LONG            MicVolume;
    BOOLEAN         MicMute;
} MT6899_AUDIO_HW, *PMT6899_AUDIO_HW;

static MT6899_AUDIO_HW g_AudioHw;

static __inline ULONG MtkGpioGetMode(_In_ const volatile UCHAR* GpioBase, _In_ ULONG Pin) {
    if (!GpioBase || Pin >= 240) return 0xFU;
    ULONG regOff = 0x0300UL + (Pin / 8UL) * 0x10UL;
    ULONG shift = (Pin % 8UL) * 4UL;
    return (MtkRegRead32(GpioBase, regOff) >> shift) & 0xFUL;
}

static VOID TopMuxSelect(
    _In_ volatile UCHAR* Base,
    _In_ ULONG SetOff,
    _In_ ULONG ClrOff,
    _In_ ULONG UpdBit,
    _In_ ULONG Shift,
    _In_ ULONG Width,
    _In_ ULONG GateBit,
    _In_ ULONG Parent
) {
    ULONG mask = (((1UL << Width) - 1UL) << Shift) | (1UL << GateBit);
    MtkRegWrite32(Base, ClrOff, mask);
    if (Parent != 0) {
        MtkRegWrite32(Base, SetOff, (Parent << Shift));
    }
    MtkRegWrite32(Base, TOP_CLK_CFG_UPDATE_OFF, (1UL << UpdBit));
}

static BOOLEAN AwUpdateBits(
    _In_ volatile UCHAR* I2cBase,
    _In_ UCHAR Addr,
    _In_ UCHAR Reg,
    _In_ USHORT ClearMask,
    _In_ USHORT SetMask
) {
    USHORT cur = 0;
    if (!MtkI2cReadReg16BE(I2cBase, Addr, Reg, &cur)) return FALSE;
    USHORT nxt = (USHORT)((cur & (USHORT)(~ClearMask)) | (SetMask & ClearMask));
    return MtkI2cWriteReg16BE(I2cBase, Addr, Reg, nxt);
}

static VOID AudioApplySmartPaVolume(_In_ PMT6899_AUDIO_HW Hw) {
    if (!Hw->I2c6Base || MtkRegRead16(Hw->I2c6Base, MTK_I2C_TIMING) == 0) return;

    // Exact aw_pid_2113_set_volume encoding for SYSCTRL2 (0x05) bits [9:0]:
    // 0.125 dB/step (8192 in 1/65536 dB), 0 = 0 dB max, 720 (0x2D0) = -90 dB min
    LONG volDbFixed = Hw->MasterVolume;
    if (volDbFixed > 0) volDbFixed = 0;
    if (volDbFixed < -90 * 65536) volDbFixed = -90 * 65536;
    ULONG steps = (ULONG)((-volDbFixed) / 8192);
    if (steps > 720) steps = 720;
    USHORT regVol = (USHORT)(((steps / 48) << 6) | (steps % 48));

    UCHAR addrs[2] = { AW882XX_ADDR_L, AW882XX_ADDR_R };
    BOOLEAN ready[2] = { Hw->SpkReadyL, Hw->SpkReadyR };

    BOOLEAN locked = (KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (locked) KeWaitForSingleObject(&Hw->I2cMutex, Executive, KernelMode, FALSE, NULL);

    for (int i = 0; i < 2; i++) {
        if (!ready[i]) continue;
        USHORT cur = 0;
        if (MtkI2cReadReg16BE(Hw->I2c6Base, addrs[i], AW_REG_SYSCTRL2, &cur)) {
            USHORT nxt = (USHORT)((cur & 0xFC00U) | (regVol & 0x03FFU));
            MtkI2cWriteReg16BE(Hw->I2c6Base, addrs[i], AW_REG_SYSCTRL2, nxt);
        }
        // Only touch HMUTE / ULS_HMUTE when stream is active; NEVER power on amps while idle
        if (Hw->RenderActive) {
            if (Hw->MasterMute) {
                AwUpdateBits(Hw->I2c6Base, addrs[i], AW_REG_SYSCTRL,
                             AW_SYSCTRL_HMUTE | AW_SYSCTRL_ULS_HMUTE,
                             AW_SYSCTRL_HMUTE | AW_SYSCTRL_ULS_HMUTE);
            } else {
                AwUpdateBits(Hw->I2c6Base, addrs[i], AW_REG_SYSCTRL,
                             AW_SYSCTRL_HMUTE | AW_SYSCTRL_ULS_HMUTE,
                             0);
            }
        }
    }

    if (locked) KeReleaseMutex(&Hw->I2cMutex, FALSE);
}

static VOID AudioEnableAfeTopClocks(_In_ PMT6899_AUDIO_HW Hw) {
    if (!Hw->AfeBase) return;
    MtkRegModify32(Hw->AfeBase, AFE_TOP_CTL_0060_OFF, 0, 0x01UL);
    MtkRegWrite32(Hw->AfeBase, AFE_AUDIO_TOP_CON4_OFF, 0);
    MtkRegWrite32(Hw->AfeBase, AFE_AUDIO_TOP_CON0_OFF, 0);
    MtkRegWrite32(Hw->AfeBase, AFE_AUDIO_TOP_CON1_OFF, 0);
    MtkRegWrite32(Hw->AfeBase, AFE_AUDIO_TOP_CON2_OFF, 0);
    MtkRegWrite32(Hw->AfeBase, AFE_AUDIO_TOP_CON3_OFF, 0);
    MtkRegModify32(Hw->AfeBase, AFE_DAC_CON0_OFF, 0, 0x01UL);
    MtkRegModify32(Hw->AfeBase, AFE_CTRL_4400_OFF, 0x02UL, 0);
    MtkRegModify32(Hw->AfeBase, AFE_ENGEN_CON0_OFF, 0, 0x01UL);
    MtkRegModify32(Hw->AfeBase, AFE_APLL1_TUNER_CFG_OFF, 0xFFF7UL, 0x0372UL);
    MtkRegModify32(Hw->AfeBase, AFE_APLL1_TUNER_CFG_OFF, 0, 0x01UL);
    MtkRegModify32(Hw->AfeBase, AFE_APLL2_TUNER_CFG_OFF, 0xFFF7UL, 0x0374UL);
    MtkRegModify32(Hw->AfeBase, AFE_APLL2_TUNER_CFG_OFF, 0, 0x01UL);
    MtkRegModify32(Hw->AfeBase, AFE_ENGEN_CON0_OFF, 0, 0x04UL | 0x08UL); // APLL1_ENGEN | APLL2_ENGEN
}

typedef struct _AW_REG_PAIR {
    UCHAR  Reg;
    USHORT Val;
} AW_REG_PAIR;

// Xiaomi POCO X7 Pro (rodin) aw882xx_acf.bin Music profile (54 common registers)
static const AW_REG_PAIR g_AwMusicCommonRegs[] = {
    {0x39, 0x0000}, {0x03, 0xFFFF}, {0x07, 0x0010}, {0x09, 0x6672},
    {0x0A, 0x0964}, {0x0B, 0x2590}, {0x0C, 0x1C64}, {0x0D, 0x005B},
    {0x0E, 0x4A9B}, {0x0F, 0x5264}, {0x10, 0xD008}, {0x11, 0x1F20},
    {0x12, 0x002B}, {0x13, 0x2102}, {0x14, 0xC003}, {0x15, 0x0643},
    {0x16, 0x000A}, {0x30, 0x866D}, {0x31, 0x7193}, {0x32, 0x4306},
    {0x33, 0x689B}, {0x34, 0x90DC}, {0x35, 0xD508}, {0x36, 0xA835},
    {0x37, 0xF184}, {0x38, 0x0800}, {0x3A, 0x8884}, {0x3B, 0x0666},
    {0x3C, 0x0ED2}, {0x3D, 0x0663}, {0x3E, 0x01AE}, {0x3F, 0x0505},
    {0x40, 0xFFA0}, {0x51, 0x00F3}, {0x52, 0x3EE8}, {0x53, 0x8005},
    {0x54, 0x1748}, {0x55, 0x0202}, {0x56, 0x3800}, {0x57, 0x84C9},
    {0x58, 0x41D6}, {0x59, 0x0000}, {0x5A, 0x0000}, {0x5B, 0x01C0},
    {0x5C, 0x0049}, {0x60, 0x0FCD}, {0x61, 0x716C}, {0x62, 0x4240},
    {0x63, 0x6074}, {0x64, 0x0053}, {0x65, 0x5CA1}, {0x66, 0x40F9},
    {0x67, 0x508E}, {0x68, 0x0048}
};

static VOID Mt6368EnableMtkaifPins(_In_ PMT6899_AUDIO_HW Hw) {
    if (Hw->SpmiBase) {
        ULONG rC7 = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x00C7);
        if (rC7 != 0xFFFFFFFFUL && (rC7 & 0x38UL) != 0x08UL) {
            MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x00C9, 0x38);
            MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x00C8, 0x08);
        }
        // DL / MOSI pins
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x00CC, 0x3F);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x00CB, 0x09);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x00CF, 0x3F);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x00CE, 0x09);
        // UL / MISO0..2 pins
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x00D5, 0x3F);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x00D4, 0x09);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x00D8, 0x07);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x00D7, 0x01);
    }
    if (Hw->GpioBase) {
        MtkGpioSetMode(Hw->GpioBase, MTK_GPIO_AUD_CLK_MOSI, 1);
        MtkGpioSetMode(Hw->GpioBase, MTK_GPIO_AUD_DAT_MOSI, 1);
        MtkGpioSetMode(Hw->GpioBase, MTK_GPIO_AUD_DAT_MISO0, 1);
        MtkGpioSetMode(Hw->GpioBase, MTK_GPIO_AUD_DAT_MISO1, 1);
        MtkGpioSetMode(Hw->GpioBase, MTK_GPIO_AUD_DAT_MISO2, 1);
    }
}

static VOID AudioInitMt6368AndCalibrate(_In_ PMT6899_AUDIO_HW Hw) {
    if (!Hw->AfeReady || !Hw->AfeBase || !Hw->SpmiBase || !Hw->TopckgenBase) return;

    AudioLog("STEP 11: MT6368 + MTKAIF CAL\r\n");
    BOOLEAN locked = (KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (locked) KeWaitForSingleObject(&Hw->SpmiMutex, Executive, KernelMode, FALSE, NULL);

    ULONG cid = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_REG_CID);
    ULONG dcxo0 = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6685, MT6685_AUDCLK_DCXO_REG);
    if (cid == 0xFFFFFFFFUL || cid == 0x00UL) {
        AudioLog("MT6368 INIT FAILED: cid=0x%08X dcxo0=0x%08X\r\n", cid, dcxo0);
        Hw->CodecReady = FALSE;
        if (locked) KeReleaseMutex(&Hw->SpmiMutex, FALSE);
        return;
    }

    // Enable VAUD18 LDO on MT6368 (slave 5) and 26MHz audio DCXO on MT6685 (slave 9)
    // mt6685_set_dcxo_mode(0) [bits 1:0 = 00 SW mode] + mt6685_set_dcxo(1) [bit 2 = 1 ON]
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_VAUD18_EN_REG, 0x01, 0x01);
    MtkDelayMs(2);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6685, MT6685_AUDCLK_DCXO_REG, 0x07, 0x04);
    MtkDelayMs(1);

    // mt6368_codec_probe one-time initialization writes
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_CLKSQ_CON0, 0x02, 0x00);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x2589, 0x30, 0x30);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x2593, 0x10, 0x10);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x2595, 0x10, 0x10);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x252F, 0xF0, 0x20);
    MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x0023, 0xFC);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x0024, 0x0F, 0x0F);
    for (USHORT r = 0x002A; r <= 0x002E; r++) {
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, r, 0x88);
    }
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x2598, 0x40, 0x40);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x23D7, 0x24, 0x00);
    MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x2608, 0x00);

    // MTKAIF Protocol 2 phase calibration (mt6899_mt6368_init)
    Mt6368EnableMtkaifPins(Hw);
    MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CFG0, 0x10);
    MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CFG1, 0x02);
    MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_TX_CON, 0x12);
    MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_TX_CON, 0x13);

    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDGLB_CON0, 0x10, 0x00);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_CLKSQ_CON0, 0x01, 0x01);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUD_CKPDN_CON0, 0x66, 0x00);

    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CAL_M0, 0x80, 0x80);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CAL_M1, 0x80, 0x80);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CAL_M2, 0x80, 0x80);

    MtkRegWrite32(Hw->AfeBase, AFE_AUD_PAD_TOP_OFF, 0xB8UL);
    MtkRegWrite32(Hw->AfeBase, AFE_AUD_PAD_TOP_OFF, 0xB9UL);
    MtkRegModify32(Hw->TopckgenBase, TOP_AUD_MTKAIF_CFG_OFF, 0xFFFFUL, 0x0004UL);

    LONG chosenPhase[3] = { -1, -1, -1 };
    LONG chosenCycle[3] = { 0, 0, 0 };
    LONG prevCycle[3]   = { -1, -1, -1 };

    for (LONG phase = 0; phase <= 42; phase++) {
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CAL_M0, 0x7F, (UCHAR)phase);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CAL_M1, 0x7F, (UCHAR)phase);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CAL_M2, 0x7F, (UCHAR)phase);

        MtkRegModify32(Hw->TopckgenBase, TOP_AUD_MTKAIF_CFG_OFF, 0, 0x01UL);
        LONG c[3] = { -1, -1, -1 };
        for (int iter = 0; iter < 5000; iter++) {
            ULONG mon = MtkRegRead32(Hw->TopckgenBase, TOP_AUD_MTKAIF_MON_OFF);
            if ((mon & (1UL << 28)) != 0) c[0] = (LONG)(mon & 0x0FUL);
            if ((mon & (1UL << 29)) != 0) c[1] = (LONG)((mon >> 4) & 0x0FUL);
            if ((mon & (1UL << 30)) != 0) c[2] = (LONG)((mon >> 8) & 0x0FUL);
            if ((mon & 0x70000000UL) == 0x70000000UL) break;
            if ((iter % 100) == 99) KeStallExecutionProcessor(1);
        }
        MtkRegModify32(Hw->TopckgenBase, TOP_AUD_MTKAIF_CFG_OFF, 0x01UL, 0);

        if (phase == 0) {
            for (int k = 0; k < 3; k++) prevCycle[k] = c[k];
        } else {
            for (int k = 0; k < 3; k++) {
                if (chosenPhase[k] < 0 && c[k] != prevCycle[k]) {
                    chosenPhase[k] = phase - 1;
                    chosenCycle[k] = (prevCycle[k] >= 0) ? prevCycle[k] : 0;
                }
            }
            if (chosenPhase[0] >= 0 && chosenPhase[1] >= 0 && chosenPhase[2] >= 0) {
                break;
            }
        }
    }

    for (int k = 0; k < 3; k++) {
        if (chosenPhase[k] < 0) {
            chosenPhase[k] = 0;
            chosenCycle[k] = (prevCycle[k] >= 0) ? prevCycle[k] : 0;
        }
        Hw->MtkaifPhase[k] = chosenPhase[k];
        Hw->MtkaifCycle[k] = chosenCycle[k];
    }

    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CAL_M0, 0xFF, (UCHAR)chosenPhase[0]);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CAL_M1, 0xFF, (UCHAR)chosenPhase[1]);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CAL_M2, 0xFF, (UCHAR)chosenPhase[2]);

    MtkRegModify32(Hw->TopckgenBase, TOP_AUD_MTKAIF_CFG_OFF, 0x01UL, 0);
    MtkRegWrite32(Hw->AfeBase, AFE_AUD_PAD_TOP_OFF, 0xB8UL);
    MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_TX_CON, 0x10);

    ULONG vaud18 = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_VAUD18_EN_REG);
    ULONG v18sel = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, 0x1DB9);
    ULONG dcxo1  = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6685, MT6685_AUDCLK_DCXO_REG);
    Hw->CodecReady = TRUE;
    if (locked) KeReleaseMutex(&Hw->SpmiMutex, FALSE);

    AudioLog("MT6368 INIT: cid=0x%02X vaud18=0x%02X v18sel=0x%02X dcxo=0x%02X calP=%ld,%ld,%ld calC=%ld,%ld,%ld\r\n",
             (ULONG)(cid & 0xFFUL), (ULONG)(vaud18 & 0xFFUL), (ULONG)(v18sel & 0xFFUL), (ULONG)(dcxo1 & 0xFFUL),
             Hw->MtkaifPhase[0], Hw->MtkaifPhase[1], Hw->MtkaifPhase[2],
             Hw->MtkaifCycle[0], Hw->MtkaifCycle[1], Hw->MtkaifCycle[2]);
}

static VOID AudioApplyMicGain(_In_ PMT6899_AUDIO_HW Hw) {
    if (!Hw->CaptureActive || !Hw->CodecReady || !Hw->SpmiBase) return;

    LONG vol = Hw->MicVolume;
    UCHAR gain = 0;
    if (vol >= -3 * 65536)       gain = 4; // +24 dB
    else if (vol >= -9 * 65536)  gain = 3; // +18 dB
    else if (vol >= -18 * 65536) gain = 2; // +12 dB
    else if (vol >= -30 * 65536) gain = 1; // +6 dB
    else                         gain = 0; // 0 dB

    UCHAR muxVal = Hw->MicMute ? 0x00 : 0x40; // 0=None (muted), 0x40=AIN0/AIN2

    BOOLEAN locked = (KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (locked) KeWaitForSingleObject(&Hw->SpmiMutex, Executive, KernelMode, FALSE, NULL);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_L_CON, 0x07, gain);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_R_CON, 0x07, gain);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_L_CON, 0xC0, muxVal);
    MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_R_CON, 0xC0, muxVal);
    if (locked) KeReleaseMutex(&Hw->SpmiMutex, FALSE);
}

static VOID AudioPowerOnHardware(_In_ PMT6899_AUDIO_HW Hw) {
    BOOLEAN spmOk = FALSE;
    BOOLEAN bpOk = FALSE;

    // 1. TOPCKGEN basic clocks FIRST (aud_intbus_sel is peri-audio's basic_clk before SPM PD #3!)
    if (Hw->TopckgenBase) {
        AudioLog("STEP 1: TOPCKGEN aud_intbus + i2c_sel\r\n");
        TopMuxSelect(Hw->TopckgenBase, 0xA4UL, 0xA8UL, 8, 24, 2, 31, 2); // aud_intbus_sel -> mainpll_d4_d4
        ULONG c0 = MtkRegRead32(Hw->TopckgenBase, 0x00C0UL);
        if ((c0 & 0x80UL) != 0) {
            MtkRegWrite32(Hw->TopckgenBase, 0x00C8UL, 0x80UL); // ungate i2c_sel
            MtkRegWrite32(Hw->TopckgenBase, TOP_CLK_CFG_UPDATE_OFF, (1UL << 13));
        }
        AudioLog("TOPCKGEN basic: a0=0x%08X c0_before=0x%08X c0_after=0x%08X\r\n",
                 MtkRegRead32(Hw->TopckgenBase, TOP_AUD_INTBUS_STA_OFF),
                 c0,
                 MtkRegRead32(Hw->TopckgenBase, 0x00C0UL));
    }

    // 2. Power on SPM Audio PD #3 (offset 0x0E14, unlock 0x0B160001 first)
    if (Hw->SpmBase) {
        AudioLog("STEP 2: SPM PD3\r\n");
        MtkRegModify32(Hw->SpmBase, SPM_POWERON_CONFIG_EN_OFF, 0xFFFF0001UL, 0x0B160001UL);
        ULONG cfgEn = MtkRegRead32(Hw->SpmBase, SPM_POWERON_CONFIG_EN_OFF);
        ULONG pwr0 = MtkRegRead32(Hw->SpmBase, SPM_AUDIO_PWR_CON_OFF);
        MtkRegModify32(Hw->SpmBase, SPM_AUDIO_PWR_CON_OFF, 0, 0x04UL); // PWR_ON
        for (int i = 0; i < 200; i++) {
            if ((MtkRegRead32(Hw->SpmBase, SPM_AUDIO_PWR_CON_OFF) & (1UL << 30)) != 0) break;
            KeStallExecutionProcessor(10);
        }
        MtkRegModify32(Hw->SpmBase, SPM_AUDIO_PWR_CON_OFF, 0, 0x08UL); // PWR_ON_2ND
        for (int i = 0; i < 200; i++) {
            if ((MtkRegRead32(Hw->SpmBase, SPM_AUDIO_PWR_CON_OFF) & (1UL << 31)) != 0) break;
            KeStallExecutionProcessor(10);
        }
        MtkRegModify32(Hw->SpmBase, SPM_AUDIO_PWR_CON_OFF, 0x10UL, 0); // clear PWR_CLK_DIS
        MtkRegModify32(Hw->SpmBase, SPM_AUDIO_PWR_CON_OFF, 0x02UL, 0); // clear PWR_ISO
        MtkRegModify32(Hw->SpmBase, SPM_AUDIO_PWR_CON_OFF, 0, 0x01UL); // PWR_RST_B = 1
        MtkRegModify32(Hw->SpmBase, SPM_AUDIO_PWR_CON_OFF, 0x0100UL, 0); // clear SRAM_PDN
        for (int i = 0; i < 200; i++) {
            if ((MtkRegRead32(Hw->SpmBase, SPM_AUDIO_PWR_CON_OFF) & 0x1000UL) == 0) break;
            KeStallExecutionProcessor(10);
        }
        ULONG pwr1 = MtkRegRead32(Hw->SpmBase, SPM_AUDIO_PWR_CON_OFF);
        spmOk = ((pwr1 & 0xC000101FUL) == 0xC000000DUL);
        AudioLog("SPM PD3: cfgEn=0x%08X pwr0=0x%08X pwr1=0x%08X spmOk=%d\r\n",
                 cfgEn, pwr0, pwr1, spmOk ? 1 : 0);
    }

    // 3. Clear INFRA_IFRBUS_AO peri-audio bus protection (bit 6 = 0x40 @ 0x1002C0E8)
    if (Hw->InfraAoBase) {
        AudioLog("STEP 3: INFRA_AO BP\r\n");
        ULONG bpEn = MtkRegRead32(Hw->InfraAoBase, INFRA_AO_BP_EN_OFF);
        ULONG bp0 = MtkRegRead32(Hw->InfraAoBase, INFRA_AO_BP_STA_OFF);
        MtkRegWrite32(Hw->InfraAoBase, INFRA_AO_BP_CLR_OFF, INFRA_AO_AUDIO_BP_MASK);
        for (int i = 0; i < 200; i++) {
            if ((MtkRegRead32(Hw->InfraAoBase, INFRA_AO_BP_STA_OFF) & INFRA_AO_AUDIO_BP_MASK) == 0) break;
            KeStallExecutionProcessor(10);
        }
        ULONG bp1 = MtkRegRead32(Hw->InfraAoBase, INFRA_AO_BP_STA_OFF);
        bpOk = ((bp1 & INFRA_AO_AUDIO_BP_MASK) == 0);
        AudioLog("INFRA_AO BP: en=0x%08X sta0=0x%08X sta1=0x%08X bpOk=%d\r\n",
                 bpEn, bp0, bp1, bpOk ? 1 : 0);
    }

    // 4. Enable PERICFG_AO audio clock gates (bits 0,1,2)
    if (Hw->PericfgBase) {
        AudioLog("STEP 4: PERICFG_AO\r\n");
        ULONG sta0 = MtkRegRead32(Hw->PericfgBase, PERIAO2_CG_STA_OFF);
        MtkRegWrite32(Hw->PericfgBase, PERIAO2_CG_CLR_OFF, PERIAO2_AUDIO_MASK);
        ULONG sta1 = MtkRegRead32(Hw->PericfgBase, PERIAO2_CG_STA_OFF);
        AudioLog("PERICFG_AO perao2: sta0=0x%08X sta1=0x%08X\r\n", sta0, sta1);
    }

    // 5. Enable APMIXEDSYS APLL1 (180.6336 MHz) & APLL2 (196.608 MHz) + TOPCKGEN audio muxes/dividers
    AudioLog("STEP 5: APLL1/2 + TOPCKGEN\r\n");
    if (Hw->ApmixedBase) {
        MtkRegWrite32(Hw->ApmixedBase, APMIXED_APLL1_CON2_OFF, APLL1_PCW_180P6336M);
        MtkRegWrite32(Hw->ApmixedBase, APMIXED_APLL1_TUNER_OFF, APLL1_TUNER_180P6336M);
        MtkRegWrite32(Hw->ApmixedBase, APMIXED_APLL2_CON2_OFF, APLL2_PCW_196P608M);
        MtkRegWrite32(Hw->ApmixedBase, APMIXED_APLL2_TUNER_OFF, APLL2_TUNER_196P608M);
        // PLL_EN_SET: bit 0 = APLL2, bit 1 = APLL1 (verified from clk-mt6899.ko apmixed_plls[4..5])
        MtkRegWrite32(Hw->ApmixedBase, APMIXED_PLL_EN_SET_OFF, 0x00000003UL);
        // TUNER_EN (0x000C): bit 0 = APLL1 tuner, bit 5 = APLL2 tuner
        MtkRegModify32(Hw->ApmixedBase, APMIXED_TUNER_EN_OFF, 0, (1UL << 5) | (1UL << 0));
        MtkDelayUs(100);
        AudioLog("APMIXED APLL1/2: enSta=0x%08X a1con0=0x%08X a2con0=0x%08X a2con2=0x%08X a2tun=0x%08X tunEn=0x%08X\r\n",
                 MtkRegRead32(Hw->ApmixedBase, APMIXED_PLL_EN_STA_OFF),
                 MtkRegRead32(Hw->ApmixedBase, APMIXED_APLL1_CON0_OFF),
                 MtkRegRead32(Hw->ApmixedBase, APMIXED_APLL2_CON0_OFF),
                 MtkRegRead32(Hw->ApmixedBase, APMIXED_APLL2_CON2_OFF),
                 MtkRegRead32(Hw->ApmixedBase, APMIXED_APLL2_TUNER_OFF),
                 MtkRegRead32(Hw->ApmixedBase, APMIXED_TUNER_EN_OFF));
    }
    if (Hw->TopckgenBase) {
        TopMuxSelect(Hw->TopckgenBase, 0xC4UL, 0xC8UL, 14,  8, 2, 15, 2); // aud_engen1_sel -> apll1_d4
        TopMuxSelect(Hw->TopckgenBase, 0xC4UL, 0xC8UL, 15, 16, 2, 23, 2); // aud_engen2_sel -> apll2_d4 (49.152 MHz)
        TopMuxSelect(Hw->TopckgenBase, 0xD4UL, 0xD8UL, 20, 24, 1, 31, 1); // aud_1_sel      -> apll1_ck
        TopMuxSelect(Hw->TopckgenBase, 0xE4UL, 0xE8UL, 21,  0, 1,  7, 1); // aud_2_sel      -> apll2_ck (196.608 MHz)
        TopMuxSelect(Hw->TopckgenBase, 0xE4UL, 0xE8UL, 22,  8, 2, 15, 2); // audio_h_sel    -> apll2_ck (196.608 MHz)

        // TOP_AUD_DIV0 (0x320): ungate i2sin0/i2sout0 (clear bits 0,6) AND select aud_2_sel/APLL2 (SET bits 16,22!)
        MtkRegModify32(Hw->TopckgenBase, TOP_AUD_DIV0_OFF,
                       (1UL << 6) | (1UL << 0),
                       (1UL << 22) | (1UL << 16));
        MtkRegModify32(Hw->TopckgenBase, TOP_APLL12_DIV_I2SIN0,  0x000000FFUL, 31UL);         // 196.608M / 32 = 6.144 MHz
        MtkRegModify32(Hw->TopckgenBase, TOP_APLL12_DIV_I2SOUT0, 0x00FF0000UL, (31UL << 16)); // 196.608M / 32 = 6.144 MHz

        AudioLog("TOPCKGEN audio: a0=0x%08X c0=0x%08X d0=0x%08X e0=0x%08X div0=0x%08X in0=0x%08X out0=0x%08X\r\n",
                 MtkRegRead32(Hw->TopckgenBase, TOP_AUD_INTBUS_STA_OFF),
                 MtkRegRead32(Hw->TopckgenBase, TOP_AUD_ENGEN1_STA_OFF),
                 MtkRegRead32(Hw->TopckgenBase, TOP_AUD_1_STA_OFF),
                 MtkRegRead32(Hw->TopckgenBase, TOP_AUDIO_H_STA_OFF),
                 MtkRegRead32(Hw->TopckgenBase, TOP_AUD_DIV0_OFF),
                 MtkRegRead32(Hw->TopckgenBase, TOP_APLL12_DIV_I2SIN0),
                 MtkRegRead32(Hw->TopckgenBase, TOP_APLL12_DIV_I2SOUT0));
    }

    // 6. ATF MTK_SIP_AUDIO_CONTROL (0xC2000517) SMC calls
    AudioLog("STEP 6: SMC 0xC2000517\r\n");
    ULONGLONG smc0 = MtkSmcCall(MTK_SIP_AUDIO_CONTROL, 0, 0, 0); // INIT
    ULONGLONG smc7 = MtkSmcCall(MTK_SIP_AUDIO_CONTROL, 7, 0, 0); // CG_INIT
    ULONGLONG smc1 = MtkSmcCall(MTK_SIP_AUDIO_CONTROL, 1, 0, 0); // DRAM_REQUEST
    AudioLog("SMC audio: op0=0x%llX op7=0x%llX op1=0x%llX\r\n", smc0, smc7, smc1);

    // 7. AUDSYS / AFE top clocks & APLL1 tuner (GUARDED by spmOk && bpOk!)
    if (!spmOk || !bpOk) {
        Hw->AfeReady = FALSE;
        AudioLog("AFE SKIPPED: spmOk=%d bpOk=%d\r\n", spmOk ? 1 : 0, bpOk ? 1 : 0);
    } else if (Hw->AfeBase) {
        AudioLog("STEP 7: AFE TOP\r\n");
        AudioEnableAfeTopClocks(Hw);
        Hw->AfeReady = TRUE;
        AudioLog("AFE top: c0=0x%08X c8=0x%08X c10=0x%08X engen=0x%08X tuner=0x%08X tuner2=0x%08X dac=0x%08X\r\n",
                 MtkRegRead32(Hw->AfeBase, AFE_AUDIO_TOP_CON0_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_AUDIO_TOP_CON2_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_AUDIO_TOP_CON4_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_ENGEN_CON0_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_APLL1_TUNER_CFG_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_APLL2_TUNER_CFG_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_DAC_CON0_OFF));
    }

    // 8. GPIO pinmux (I2SIN0/I2SOUT0 Mode 1), SPK_SW LOW (Speaker mode), reset AW88266A amps
    if (Hw->GpioBase) {
        AudioLog("STEP 8: GPIO\r\n");
        MtkGpioSetMode(Hw->GpioBase, AW_GPIO_I2S_BCK,  1);
        MtkGpioSetMode(Hw->GpioBase, AW_GPIO_I2S_LRCK, 1);
        MtkGpioSetMode(Hw->GpioBase, AW_GPIO_I2S_DI,   1);
        MtkGpioSetMode(Hw->GpioBase, AW_GPIO_I2S_DO,   1);

        ULONG sclMode = MtkGpioGetMode(Hw->GpioBase, AW_GPIO_I2C6_SCL);
        ULONG sdaMode = MtkGpioGetMode(Hw->GpioBase, AW_GPIO_I2C6_SDA);
        AudioLog("GPIO: i2s(15..18)=%lu,%lu,%lu,%lu i2c6(149,150)=%lu,%lu\r\n",
                 MtkGpioGetMode(Hw->GpioBase, AW_GPIO_I2S_BCK),
                 MtkGpioGetMode(Hw->GpioBase, AW_GPIO_I2S_LRCK),
                 MtkGpioGetMode(Hw->GpioBase, AW_GPIO_I2S_DI),
                 MtkGpioGetMode(Hw->GpioBase, AW_GPIO_I2S_DO),
                 sclMode, sdaMode);

        // SPK_SW GPIO 23 LOW = Speaker (HIGH = Receiver/Earpiece in aw882xx_profile_set)
        MtkGpioSetMode(Hw->GpioBase, AW_GPIO_SPK_SW, 0);
        MtkGpioSetDir(Hw->GpioBase, AW_GPIO_SPK_SW, TRUE);
        MtkGpioSetOut(Hw->GpioBase, AW_GPIO_SPK_SW, FALSE);

        MtkGpioSetMode(Hw->GpioBase, AW_GPIO_RST_L, 0);
        MtkGpioSetDir(Hw->GpioBase, AW_GPIO_RST_L, TRUE);
        MtkGpioSetOut(Hw->GpioBase, AW_GPIO_RST_L, FALSE);

        MtkGpioSetMode(Hw->GpioBase, AW_GPIO_RST_R, 0);
        MtkGpioSetDir(Hw->GpioBase, AW_GPIO_RST_R, TRUE);
        MtkGpioSetOut(Hw->GpioBase, AW_GPIO_RST_R, FALSE);

        MtkDelayMs(2);
        MtkGpioSetOut(Hw->GpioBase, AW_GPIO_RST_L, TRUE);
        MtkGpioSetOut(Hw->GpioBase, AW_GPIO_RST_R, TRUE);
        MtkDelayMs(3);
    }

    // 9. IMP_IIC_WRAP_W I2C6 clock gate & I2C6 init check
    AudioLog("STEP 9: IMP_IIC_W + I2C6\r\n");
    if (Hw->ImpIicWBase) {
        ULONG sta0 = MtkRegRead32(Hw->ImpIicWBase, IMPW_CG_STA_OFF);
        MtkRegWrite32(Hw->ImpIicWBase, IMPW_CG_CLR_OFF, IMPW_I2C6_BIT);
        KeStallExecutionProcessor(10);
        ULONG sta1 = MtkRegRead32(Hw->ImpIicWBase, IMPW_CG_STA_OFF);
        AudioLog("IMP_IIC_W impw: sta0=0x%08X sta1=0x%08X\r\n", sta0, sta1);
    }

    if (Hw->I2c6Base) {
        USHORT timing0 = MtkRegRead16(Hw->I2c6Base, MTK_I2C_TIMING);
        USHORT ltim0   = MtkRegRead16(Hw->I2c6Base, MTK_I2C_LTIMING);
        USHORT div0    = MtkRegRead16(Hw->I2c6Base, MTK_I2C_CLOCK_DIV);
        USHORT io0     = MtkRegRead16(Hw->I2c6Base, MTK_I2C_IO_CONFIG);
        USHORT ext0    = MtkRegRead16(Hw->I2c6Base, MTK_I2C_EXT_CONF);
        AudioLog("I2C6 regs: timing=0x%04X ltim=0x%04X clkdiv=0x%04X io=0x%04X ext=0x%04X\r\n",
                 timing0, ltim0, div0, io0, ext0);

        if (timing0 == 0) {
            MtkRegWrite16(Hw->I2c6Base, MTK_I2C_SOFTRESET, 0x0001U);
            KeStallExecutionProcessor(10);
            MtkRegWrite16(Hw->I2c6Base, MTK_I2C_SOFTRESET, 0x0000U);
            KeStallExecutionProcessor(10);
            MtkRegWrite16(Hw->I2c6Base, MTK_I2C_IO_CONFIG, 0x0003U);
            MtkRegWrite16(Hw->I2c6Base, MTK_I2C_CLOCK_DIV, 0x0004U);
            MtkRegWrite16(Hw->I2c6Base, MTK_I2C_TIMING,    0x103FU);
            MtkRegWrite16(Hw->I2c6Base, MTK_I2C_LTIMING,   0x103FU);
            MtkRegWrite16(Hw->I2c6Base, MTK_I2C_EXT_CONF,  0x1801U);
            MtkRegWrite16(Hw->I2c6Base, MTK_I2C_FIFO_ADDR_CLR, 0x0003U);
            MtkRegWrite16(Hw->I2c6Base, MTK_I2C_INTR_MASK, 0x0000U);
            MtkRegWrite16(Hw->I2c6Base, MTK_I2C_INTR_STAT, 0x020FU);
            AudioLog("I2C6 init defaults applied: timing=0x%04X\r\n", MtkRegRead16(Hw->I2c6Base, MTK_I2C_TIMING));
        }

        // 10. AW88266A (PID 0x2113) probe + Rodin aw882xx_acf.bin Music profile init
        AudioLog("STEP 10: AW88266A\r\n");
        UCHAR  addrs[2] = { AW882XX_ADDR_L, AW882XX_ADDR_R };
        USHORT reg06Vals[2] = { 0x34E8U, 0x38E8U };
        USHORT reg08Vals[2] = { 0x0036U, 0x0037U };
        const CHAR* labels[2] = { "L", "R" };

        for (int i = 0; i < 2; i++) {
            UCHAR addr = addrs[i];
            USHORT id = 0, r01 = 0, r04 = 0, r05 = 0, r06 = 0, r08 = 0;
            BOOLEAN okId = MtkI2cReadReg16BE(Hw->I2c6Base, addr, AW_REG_ID, &id);
            if (okId) {
                MtkI2cReadReg16BE(Hw->I2c6Base, addr, AW_REG_SYSST, &r01);
                MtkI2cReadReg16BE(Hw->I2c6Base, addr, AW_REG_SYSCTRL, &r04);
                MtkI2cReadReg16BE(Hw->I2c6Base, addr, AW_REG_SYSCTRL2, &r05);
                MtkI2cReadReg16BE(Hw->I2c6Base, addr, AW_REG_I2SCTRL, &r06);
                MtkI2cReadReg16BE(Hw->I2c6Base, addr, AW_REG_I2SCFG1, &r08);
            }
            AudioLog("AW %s(0x%02X) POR: ok=%d id=0x%04X 01=0x%04X 04=0x%04X 05=0x%04X 06=0x%04X 08=0x%04X\r\n",
                     labels[i], addr, okId ? 1 : 0, id, r01, r04, r05, r06, r08);

            if (okId && id != 0 && id != 0xFFFF) {
                if (i == 0) { Hw->ChipIdL = id; Hw->SpkReadyL = TRUE; }
                else        { Hw->ChipIdR = id; Hw->SpkReadyR = TRUE; }

                // Mandatory aw882xx_init write for PID 0x2113
                MtkI2cWriteReg16BE(Hw->I2c6Base, addr, 0x73, 0x1D40);
                MtkDelayMs(3);

                // Write Rodin aw882xx_acf.bin Music profile (54 common registers, incl. 0x62..0x68)
                for (ULONG k = 0; k < (ULONG)(sizeof(g_AwMusicCommonRegs) / sizeof(g_AwMusicCommonRegs[0])); k++) {
                    MtkI2cWriteReg16BE(Hw->I2c6Base, addr, g_AwMusicCommonRegs[k].Reg, g_AwMusicCommonRegs[k].Val);
                }

                // Per-channel registers matching live Android idle state (I2SRXEN=0, muted, powered down)
                MtkI2cWriteReg16BE(Hw->I2c6Base, addr, AW_REG_I2SCTRL, reg06Vals[i]);
                MtkI2cWriteReg16BE(Hw->I2c6Base, addr, AW_REG_I2SCFG1, reg08Vals[i]);
                MtkI2cWriteReg16BE(Hw->I2c6Base, addr, AW_REG_SYSCTRL2, 0x03C0U);
                MtkI2cWriteReg16BE(Hw->I2c6Base, addr, AW_REG_SYSCTRL,  0x7343U);

                MtkI2cReadReg16BE(Hw->I2c6Base, addr, AW_REG_SYSCTRL, &r04);
                MtkI2cReadReg16BE(Hw->I2c6Base, addr, AW_REG_SYSCTRL2, &r05);
                MtkI2cReadReg16BE(Hw->I2c6Base, addr, AW_REG_I2SCTRL, &r06);
                MtkI2cReadReg16BE(Hw->I2c6Base, addr, AW_REG_I2SCFG1, &r08);
                AudioLog("AW %s(0x%02X) ACF INIT: 04=0x%04X 05=0x%04X 06=0x%04X 08=0x%04X\r\n",
                         labels[i], addr, r04, r05, r06, r08);
            }
        }
    }

    // 11. MT6368 PMIC codec + MT6685 audio DCXO + MTKAIF protocol 2 phase calibration
    AudioInitMt6368AndCalibrate(Hw);

    AudioLog("AudioPowerOnHardware DONE: afeReady=%d spkL=%d(0x%04X) spkR=%d(0x%04X) codec=%d\r\n",
             Hw->AfeReady ? 1 : 0, Hw->SpkReadyL ? 1 : 0, Hw->ChipIdL, Hw->SpkReadyR ? 1 : 0, Hw->ChipIdR,
             Hw->CodecReady ? 1 : 0);
}

static VOID AudioStartPlaybackHw(
    _In_ PMT6899_AUDIO_HW Hw,
    _In_ ULONG PaLow,
    _In_ ULONG PaHigh,
    _In_ ULONG BufSize,
    _In_ ULONG Channels,
    _In_ ULONG BitsPerSample
) {
    if (!Hw->AfeReady || !Hw->AfeBase || BufSize < 64 || PaLow == 0) return;

    Hw->LastDl0PaLow = PaLow;
    Hw->LastDl0Size = BufSize;
    Hw->ActiveChannels = Channels;
    Hw->ActiveBitsPerSample = BitsPerSample;

    // 1. Ensure AFE top clocks & AFE_DAC_CON0 active
    AudioEnableAfeTopClocks(Hw);

    // 2. Program DL0 DMA buffer & format (while DL0_ON bit 28 = 0)
    MtkRegModify32(Hw->AfeBase, AFE_DL0_CON0_OFF, AFE_DL0_ON_BIT, 0);
    MtkRegWrite32(Hw->AfeBase, AFE_DL0_BASE_MSB_OFF, PaHigh);
    MtkRegWrite32(Hw->AfeBase, AFE_DL0_BASE_OFF, PaLow);
    MtkRegWrite32(Hw->AfeBase, AFE_DL0_END_MSB_OFF, PaHigh);
    MtkRegWrite32(Hw->AfeBase, AFE_DL0_END_OFF, PaLow + BufSize - 1UL);

    ULONG dl0Clr = AFE_DL0_ON_BIT | (3UL << 20) | (3UL << 16) | (0x1FUL << 8) | (3UL << 5) | (1UL << 4) | (1UL << 2) | 0x03UL;
    ULONG dl0Set = (3UL << 20) | (3UL << 16) | (0x0AUL << 8) | (3UL << 5) |
                   ((Channels == 1) ? (1UL << 4) : 0UL) |
                   ((BitsPerSample == 32) ? 2UL : 0UL);
    MtkRegModify32(Hw->AfeBase, AFE_DL0_CON0_OFF, dl0Clr, dl0Set);

    // 3. Program AFE crossbar: DL0_CH1 -> I2SOUT0_CH1, DL0_CH2 -> I2SOUT0_CH2
    MtkRegModify32(Hw->AfeBase, AFE_CONN_I2SOUT0_CH1_OFF, 0, (1UL << 0));
    MtkRegModify32(Hw->AfeBase, AFE_CONN_I2SOUT0_CH2_OFF, 0, (1UL << 1));

    // 4. Program ETDM_0_3_COWORK_CON0 (0x1680): IN0 cowork=OUT0(8), OUT0 cowork=IN0(0)
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_0_3_COWORK_OFF, 0x0F000F00UL, 0x08000000UL);

    // 5. Program ETDM_IN0 (shared BCLK/LRCK master on GPIO 15/16, 48kHz 2ch 32-bit I2S)
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_IN0_CON0_OFF, 0x01UL, 0);
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_IN0_CON1_OFF, 0x83FFUL, 0x8065UL);
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_IN0_CON2_OFF, 0x80005C00UL, 0x4400UL);
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_IN0_CON3_OFF, (0x1FUL << 26), (5UL << 26));
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_IN0_CON4_OFF, (0x1FUL << 20), (10UL << 20));
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_IN0_CON8_OFF, 0x011FUL, 0);
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_IN0_CON9_OFF, 0x7FFFUL, (4UL << 10));
    MtkRegWrite32(Hw->AfeBase, AFE_ETDM_IN0_CON0_OFF, 0x109FF800UL);

    // 6. Program ETDM_OUT0 (I2SOUT0 DO on GPIO 18)
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_OUT0_CON0_OFF, 0x01UL, 0);
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_OUT0_CON1_OFF, 0x83FFUL, 0x80C5UL);
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_OUT0_CON2_OFF, 0x1FUL, 6UL);
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_OUT0_CON4_OFF, (0x1FUL << 24) | (0x7UL << 6) | 0x1FUL,
                   (10UL << 24) | (1UL << 6) | 5UL);
    MtkRegWrite32(Hw->AfeBase, AFE_ETDM_OUT0_CON0_OFF, 0x109FF800UL);

    // 7. Enable ETDM_IN0, ETDM_OUT0, DL0
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_IN0_CON0_OFF, 0, 0x01UL);
    MtkRegModify32(Hw->AfeBase, AFE_ETDM_OUT0_CON0_OFF, 0, 0x01UL);
    MtkRegModify32(Hw->AfeBase, AFE_DL0_CON0_OFF, 0, AFE_DL0_ON_BIT);
    MtkDelayMs(5); // Let BCLK/LRCK stabilize before SmartPA PLL lock

    // 8. Bring up both AW88266A SmartPAs (now that BCLK/LRCK are running)
    if (Hw->I2c6Base && MtkRegRead16(Hw->I2c6Base, MTK_I2C_TIMING) != 0) {
        UCHAR addrs[2] = { AW882XX_ADDR_L, AW882XX_ADDR_R };
        BOOLEAN ready[2] = { Hw->SpkReadyL, Hw->SpkReadyR };
        BOOLEAN locked = (KeGetCurrentIrql() == PASSIVE_LEVEL);
        if (locked) KeWaitForSingleObject(&Hw->I2cMutex, Executive, KernelMode, FALSE, NULL);
        for (int i = 0; i < 2; i++) {
            if (!ready[i]) continue;
            UCHAR addr = addrs[i];
            // Ensure muted & AMPPD set
            AwUpdateBits(Hw->I2c6Base, addr, AW_REG_SYSCTRL,
                         AW_SYSCTRL_ULS_HMUTE | AW_SYSCTRL_HMUTE | AW_SYSCTRL_AMPPD,
                         AW_SYSCTRL_ULS_HMUTE | AW_SYSCTRL_HMUTE | AW_SYSCTRL_AMPPD);
            // Power on chip (PWDN=0)
            AwUpdateBits(Hw->I2c6Base, addr, AW_REG_SYSCTRL, AW_SYSCTRL_PWDN, 0);
            MtkDelayMs(2);
            // Poll SYSST (0x01) for PLLS + CLKS (0x0011)
            for (int t = 0; t < 20; t++) {
                USHORT sysst = 0;
                if (MtkI2cReadReg16BE(Hw->I2c6Base, addr, AW_REG_SYSST, &sysst) &&
                    (sysst & AW_SYSST_PLLS_CLKS) == AW_SYSST_PLLS_CLKS) {
                    break;
                }
                MtkDelayMs(2);
            }
            // Enable I2S RX (preserve bit 0 per-channel setting)
            AwUpdateBits(Hw->I2c6Base, addr, AW_REG_I2SCFG1, AW_I2SCFG1_I2SRXEN, AW_I2SCFG1_I2SRXEN);
            // Power on Class-D amp (AMPPD=0)
            AwUpdateBits(Hw->I2c6Base, addr, AW_REG_SYSCTRL, AW_SYSCTRL_AMPPD, 0);
            MtkDelayMs(3);
        }
        if (locked) KeReleaseMutex(&Hw->I2cMutex, FALSE);
    }

    Hw->RenderActive = TRUE;
    AudioApplySmartPaVolume(Hw);

    // 9. Log diagnostic snapshot (first 5 stream starts)
    if (Hw->StartLogCount < 5) {
        Hw->StartLogCount++;
        ULONG cur1 = MtkRegRead32(Hw->AfeBase, AFE_DL0_CUR_OFF);
        MtkDelayMs(5);
        ULONG cur2 = MtkRegRead32(Hw->AfeBase, AFE_DL0_CUR_OFF);
        LONG delta = (LONG)(cur2 - cur1);
        AudioLog("START#%lu: ch=%lu bits=%lu pa=0x%08X sz=%lu base=0x%08X end=0x%08X cur1=0x%08X cur2=0x%08X delta=%ld con0=0x%08X in0=0x%08X out0=0x%08X cow=0x%08X in0c2=0x%08X out0c4=0x%08X\r\n",
                 Hw->StartLogCount, Channels, BitsPerSample, PaLow, BufSize,
                 MtkRegRead32(Hw->AfeBase, AFE_DL0_BASE_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_DL0_END_OFF),
                 cur1, cur2, delta,
                 MtkRegRead32(Hw->AfeBase, AFE_DL0_CON0_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_ETDM_IN0_CON0_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_ETDM_OUT0_CON0_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_ETDM_0_3_COWORK_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_ETDM_IN0_CON2_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_ETDM_OUT0_CON4_OFF));
        if (Hw->I2c6Base && MtkRegRead16(Hw->I2c6Base, MTK_I2C_TIMING) != 0) {
            UCHAR addrs[2] = { AW882XX_ADDR_L, AW882XX_ADDR_R };
            BOOLEAN ready[2] = { Hw->SpkReadyL, Hw->SpkReadyR };
            const CHAR* labels[2] = { "L", "R" };
            BOOLEAN locked = (KeGetCurrentIrql() == PASSIVE_LEVEL);
            if (locked) KeWaitForSingleObject(&Hw->I2cMutex, Executive, KernelMode, FALSE, NULL);
            for (int i = 0; i < 2; i++) {
                if (!ready[i]) continue;
                USHORT r01 = 0, r04 = 0, r05 = 0, r06 = 0, r08 = 0;
                MtkI2cReadReg16BE(Hw->I2c6Base, addrs[i], AW_REG_SYSST, &r01);
                MtkI2cReadReg16BE(Hw->I2c6Base, addrs[i], AW_REG_SYSCTRL, &r04);
                MtkI2cReadReg16BE(Hw->I2c6Base, addrs[i], AW_REG_SYSCTRL2, &r05);
                MtkI2cReadReg16BE(Hw->I2c6Base, addrs[i], AW_REG_I2SCTRL, &r06);
                MtkI2cReadReg16BE(Hw->I2c6Base, addrs[i], AW_REG_I2SCFG1, &r08);
                AudioLog("  AW %s(0x%02X) RUN: 01=0x%04X 04=0x%04X 05=0x%04X 06=0x%04X 08=0x%04X\r\n",
                         labels[i], addrs[i], r01, r04, r05, r06, r08);
            }
            if (locked) KeReleaseMutex(&Hw->I2cMutex, FALSE);
        }
    }
}

static VOID AudioStopPlaybackHw(_In_ PMT6899_AUDIO_HW Hw) {
    Hw->RenderActive = FALSE;

    if (Hw->I2c6Base && MtkRegRead16(Hw->I2c6Base, MTK_I2C_TIMING) != 0) {
        UCHAR addrs[2] = { AW882XX_ADDR_L, AW882XX_ADDR_R };
        BOOLEAN ready[2] = { Hw->SpkReadyL, Hw->SpkReadyR };
        BOOLEAN locked = (KeGetCurrentIrql() == PASSIVE_LEVEL);
        if (locked) KeWaitForSingleObject(&Hw->I2cMutex, Executive, KernelMode, FALSE, NULL);
        for (int i = 0; i < 2; i++) {
            if (!ready[i]) continue;
            UCHAR addr = addrs[i];
            AwUpdateBits(Hw->I2c6Base, addr, AW_REG_SYSCTRL,
                         AW_SYSCTRL_ULS_HMUTE | AW_SYSCTRL_HMUTE,
                         AW_SYSCTRL_ULS_HMUTE | AW_SYSCTRL_HMUTE);
            AwUpdateBits(Hw->I2c6Base, addr, AW_REG_SYSCTRL, AW_SYSCTRL_AMPPD, AW_SYSCTRL_AMPPD);
            AwUpdateBits(Hw->I2c6Base, addr, AW_REG_I2SCFG1, AW_I2SCFG1_I2SRXEN, 0);
            AwUpdateBits(Hw->I2c6Base, addr, AW_REG_SYSCTRL, AW_SYSCTRL_PWDN, AW_SYSCTRL_PWDN);
        }
        if (locked) KeReleaseMutex(&Hw->I2cMutex, FALSE);
    }

    if (Hw->AfeBase) {
        MtkRegModify32(Hw->AfeBase, AFE_DL0_CON0_OFF, AFE_DL0_ON_BIT, 0);
        MtkRegModify32(Hw->AfeBase, AFE_ETDM_OUT0_CON0_OFF, 0x01UL, 0);
        MtkRegModify32(Hw->AfeBase, AFE_ETDM_IN0_CON0_OFF, 0x01UL, 0);
    }
}

static VOID AudioStartCaptureHw(
    _In_ PMT6899_AUDIO_HW Hw,
    _In_ ULONG PaLow,
    _In_ ULONG PaHigh,
    _In_ ULONG BufSize,
    _In_ ULONG Channels,
    _In_ ULONG BitsPerSample
) {
    if (!Hw->AfeReady || !Hw->AfeBase || BufSize < 64 || PaLow == 0) return;

    // 1. Ensure AFE top clocks active
    AudioEnableAfeTopClocks(Hw);

    // 2. Bring up MT6368 UL path + MT6685 26MHz DCXO
    if (Hw->CodecReady && Hw->SpmiBase) {
        BOOLEAN locked = (KeGetCurrentIrql() == PASSIVE_LEVEL);
        if (locked) KeWaitForSingleObject(&Hw->SpmiMutex, Executive, KernelMode, FALSE, NULL);

        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_VAUD18_EN_REG, 0x01, 0x01);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6685, MT6685_AUDCLK_DCXO_REG, 0x07, 0x04);
        MtkDelayMs(2);

        Mt6368EnableMtkaifPins(Hw);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDGLB_CON0, 0x10, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_CLKSQ_CON0, 0x03, 0x01);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUD_CKPDN_CON0, 0x06, 0x00);
        MtkDelayUs(300);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUD_TOP_CKPDN, 0xB5, 0x00);
        MtkDelayUs(300);

        // Master digital AFE enable (AIFTX_Supply <-- AFE_ON)
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AFE_UL_DL_CON0, 0x01, 0x01);

        // AIF Out Mux = Normal Path, MISO0=UL1_CH1, MISO1=UL1_CH2, MISO2=UL1_CH1, AMIC mode
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AFE_TOP_CON0, 0x02, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_MISO_MUX0, 0x0F, 0x04);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_MISO_MUX1, 0x03, 0x00);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_UL_SRC_CON0_H, 0x00);

        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_ADC_CLKGEN_CON, 0x21);

        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_DCC_CLK_CON1, 0x03);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_DCC_CLK_CON0, 0xF7, 0x22);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_DCC_CLK_CON0, 0xF7, 0x20);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_DCC_CLK_CON0, 0xF7, 0x21);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_DCC_CLK_CON2, 0x10);

        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MICBIAS0_CON1, 0x00);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MICBIAS0_CON0, 0x71);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MICBIAS1_CON1, 0x00);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MICBIAS1_CON0, 0x61);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MICBIAS2_CON1, 0x00);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MICBIAS2_CON0, 0x71);
        MtkDelayMs(2);

        // PGA_L (AIN0) & PGA_R (AIN2) precharge -> DCC -> enable
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_L_CON, 0x45);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_R_CON, 0x45);
        MtkDelayMs(1);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_L_CON, 0x47);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_R_CON, 0x47);

        // ADC_L & ADC_R ON (Left/Right Preamplifier + ADC_EN + default +24 dB gain)
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_L_CON, 0x54);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_R_CON, 0x54);
        MtkDelayUs(500);

        // MT6368 ADC DC calibration lockup workaround (mt_adc_l_event / mt_adc_r_event)
        ULONG calL = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_ADC_L_CAL_MON) & 0xFFUL;
        if (calL == 0x00UL || calL == 0x1FUL) {
            MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_L_CON, 0x10, 0x00);
            MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_L_CON, 0x10, 0x10);
        }
        ULONG calR = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_ADC_R_CAL_MON) & 0xFFUL;
        if (calR == 0x00UL || calR == 0x1FUL) {
            MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_R_CON, 0x10, 0x00);
            MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_R_CON, 0x10, 0x10);
        }
        MtkDelayUs(500);
        (VOID)MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_ADC_L_CAL_MON);
        (VOID)MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_ADC_R_CAL_MON);
        MtkDelayUs(100);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_L_CON, 0x04, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_R_CON, 0x04, 0x00);

        // MTKAIF_TX protocol 2 ON + UL_SRC AMIC ON
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CFG0, 0x10);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_CFG1, 0x02);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_TX_CON, 0x12);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_TX_CON, 0x13);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_UL_SRC_CON0_L, 0x01);

        if (locked) KeReleaseMutex(&Hw->SpmiMutex, FALSE);
    }

    // 3. Program AFE ADDA_UL + Crossbar + VUL0 DMA
    MtkRegModify32(Hw->AfeBase, AFE_ENGEN_CON0_OFF, 0, 0x02UL); // ADDA Enable
    MtkRegWrite32(Hw->AfeBase, AFE_AUD_PAD_TOP_OFF, 0xB8UL);
    MtkRegWrite32(Hw->AfeBase, AFE_AUD_PAD_TOP_OFF, 0xB9UL);

    MtkRegWrite32(Hw->AfeBase, AFE_ADDA_MTKAIF_CFG0_OFF, 0x80010000UL);
    MtkRegWrite32(Hw->AfeBase, AFE_ADDA6_MTKAIF_CFG0, 0x80010000UL);
    MtkRegModify32(Hw->AfeBase, AFE_ADDA_MTKAIF_RX0_OFF, 0x01UL, 0);
    MtkRegModify32(Hw->AfeBase, AFE_ADDA6_MTKAIF_RX0, 0x01UL, 0);

    LONG c0 = Hw->MtkaifCycle[0];
    LONG c1 = Hw->MtkaifCycle[1];
    ULONG diff = (c0 < c1) ? (ULONG)(c1 - c0) : (ULONG)(c0 - c1);
    MtkRegModify32(Hw->AfeBase, AFE_ADDA_MTKAIF_RX2_OFF, 0x0880F100UL,
                   ((c0 < c1) ? 0x0100UL : 0UL) | ((diff & 0x0FUL) << 12));

    // 48 kHz IIR coefficients
    MtkRegWrite32(Hw->AfeBase, AFE_ADDA_UL_IIR_0_OFF, 0x00000000UL);
    MtkRegWrite32(Hw->AfeBase, AFE_ADDA_UL_IIR_1_OFF, 0x00003FB8UL);
    MtkRegWrite32(Hw->AfeBase, AFE_ADDA_UL_IIR_2_OFF, 0x3FB80000UL);
    MtkRegWrite32(Hw->AfeBase, AFE_ADDA_UL_IIR_3_OFF, 0x3FB80000UL);
    MtkRegWrite32(Hw->AfeBase, AFE_ADDA_UL_IIR_4_OFF, 0x0000C048UL);

    MtkRegModify32(Hw->AfeBase, AFE_ADDA_UL_SRC_CON0_OFF, 0x000E0781UL, 0x00060400UL);
    MtkRegModify32(Hw->AfeBase, AFE_ADDA_UL_SRC_CON1_OFF, 0x10UL, 0); // un-gate ADDA FIFO
    MtkRegModify32(Hw->AfeBase, AFE_ADDA_UL_SRC_CON0_OFF, 0, 0x01UL); // ADDA Capture Enable

    // Crossbar: mix both ADDA_UL channels into UL0_CH1 when mono so either physical mic is captured
    if (Channels == 1) {
        MtkRegModify32(Hw->AfeBase, AFE_CONN_UL0_CH1_OFF, 0, (1UL << 16) | (1UL << 17));
        MtkRegModify32(Hw->AfeBase, AFE_CONN_UL0_CH2_OFF, (1UL << 16) | (1UL << 17), 0);
    } else {
        MtkRegModify32(Hw->AfeBase, AFE_CONN_UL0_CH1_OFF, (1UL << 17), (1UL << 16));
        MtkRegModify32(Hw->AfeBase, AFE_CONN_UL0_CH2_OFF, (1UL << 16), (1UL << 17));
    }

    // VUL0 DMA (0x4D60..0x4D80)
    MtkRegModify32(Hw->AfeBase, AFE_VUL0_CON0_OFF, AFE_MEMIF_ON_BIT, 0);
    MtkRegWrite32(Hw->AfeBase, AFE_VUL0_BASE_MSB_OFF, PaHigh);
    MtkRegWrite32(Hw->AfeBase, AFE_VUL0_BASE_OFF, PaLow);
    MtkRegWrite32(Hw->AfeBase, AFE_VUL0_END_MSB_OFF, PaHigh);
    MtkRegWrite32(Hw->AfeBase, AFE_VUL0_END_OFF, PaLow + BufSize - 1UL);

    ULONG ulClr = AFE_MEMIF_ON_BIT | (3UL << 20) | (3UL << 16) | (0x1FUL << 8) | (1UL << 4) | (1UL << 2) | 0x03UL;
    ULONG ulSet = (3UL << 20) | (3UL << 16) | (0x0AUL << 8) |
                  ((Channels == 1) ? (1UL << 4) : 0UL) |
                  ((BitsPerSample == 32) ? 2UL : 0UL);
    MtkRegModify32(Hw->AfeBase, AFE_VUL0_CON0_OFF, ulClr, ulSet);
    MtkRegModify32(Hw->AfeBase, AFE_VUL0_CON0_OFF, 0, AFE_MEMIF_ON_BIT);

    Hw->CaptureActive = TRUE;
    AudioApplyMicGain(Hw);

    // 4. Diagnostic snapshot (first 5 capture starts)
    if (Hw->CapStartLogCount < 5) {
        Hw->CapStartLogCount++;
        ULONG cur1 = MtkRegRead32(Hw->AfeBase, AFE_VUL0_CUR_OFF);
        MtkDelayMs(5);
        ULONG cur2 = MtkRegRead32(Hw->AfeBase, AFE_VUL0_CUR_OFF);
        LONG delta = (LONG)(cur2 - cur1);
        ULONG r238b = 0, r2508 = 0, r2509 = 0, r250a = 0, r250b = 0, r2527 = 0, r23d3 = 0;
        ULONG r2388 = 0, r238e = 0, r238f = 0, r23de = 0, r251d = 0, r251e = 0, dcxoCap = 0;
        if (Hw->SpmiBase) {
            BOOLEAN locked = (KeGetCurrentIrql() == PASSIVE_LEVEL);
            if (locked) KeWaitForSingleObject(&Hw->SpmiMutex, Executive, KernelMode, FALSE, NULL);
            r238b = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_UL_SRC_CON0_L);
            r2508 = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_L_CON);
            r2509 = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_L_CON);
            r250a = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_R_CON);
            r250b = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_R_CON);
            r2527 = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MICBIAS0_CON0);
            r23d3 = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_TX_CON);
            r2388 = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AFE_UL_DL_CON0);
            r238e = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AFE_TOP_CON0);
            r238f = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUD_TOP_CKPDN);
            r23de = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_MISO_MUX0);
            r251d = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_ADC_L_CAL_MON);
            r251e = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_ADC_R_CAL_MON);
            dcxoCap = MtkSpmiRead8(Hw->SpmiBase, SPMI_SLAVE_MT6685, MT6685_AUDCLK_DCXO_REG);
            if (locked) KeReleaseMutex(&Hw->SpmiMutex, FALSE);
        }
        AudioLog("CAP#%lu: ch=%lu bits=%lu pa=0x%08X sz=%lu cur1=0x%08X cur2=0x%08X delta=%ld con0=0x%08X adda0=0x%08X adda1=0x%08X pad=0x%08X mtk0=0x%08X rx2=0x%08X c=%02X,%02X,%02X,%02X,%02X,%02X,%02X d=%02X,%02X,%02X,%02X,%02X,%02X dcxo=%02X\r\n",
                 Hw->CapStartLogCount, Channels, BitsPerSample, PaLow, BufSize,
                 cur1, cur2, delta,
                 MtkRegRead32(Hw->AfeBase, AFE_VUL0_CON0_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_ADDA_UL_SRC_CON0_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_ADDA_UL_SRC_CON1_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_AUD_PAD_TOP_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_ADDA_MTKAIF_CFG0_OFF),
                 MtkRegRead32(Hw->AfeBase, AFE_ADDA_MTKAIF_RX2_OFF),
                 r238b & 0xFF, r2508 & 0xFF, r2509 & 0xFF, r250a & 0xFF, r250b & 0xFF, r2527 & 0xFF, r23d3 & 0xFF,
                 r2388 & 0xFF, r238e & 0xFF, r238f & 0xFF, r23de & 0xFF, r251d & 0xFF, r251e & 0xFF, dcxoCap & 0xFF);
    }
}

static VOID AudioStopCaptureHw(_In_ PMT6899_AUDIO_HW Hw) {
    Hw->CaptureActive = FALSE;

    if (Hw->AfeBase) {
        MtkRegModify32(Hw->AfeBase, AFE_VUL0_CON0_OFF, AFE_MEMIF_ON_BIT, 0);
        MtkRegModify32(Hw->AfeBase, AFE_ADDA_UL_SRC_CON0_OFF, 0x01UL, 0);
        MtkRegModify32(Hw->AfeBase, AFE_ADDA_UL_SRC_CON1_OFF, 0, 0x10UL);
    }

    if (Hw->CodecReady && Hw->SpmiBase) {
        BOOLEAN locked = (KeGetCurrentIrql() == PASSIVE_LEVEL);
        if (locked) KeWaitForSingleObject(&Hw->SpmiMutex, Executive, KernelMode, FALSE, NULL);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_UL_SRC_CON0_L, 0x01, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AFE_UL_DL_CON0, 0x01, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_L_CON, 0x10, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_ADC_R_CON, 0x10, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_L_CON, 0x03, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_AUDENC_PGA_R_CON, 0x03, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MICBIAS0_CON0, 0x01, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MICBIAS1_CON0, 0x01, 0x00);
        MtkSpmiUpdateBits8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MICBIAS2_CON0, 0x01, 0x00);
        MtkSpmiWrite8(Hw->SpmiBase, SPMI_SLAVE_MT6368, MT6368_MTKAIF_TX_CON, 0x10);
        if (locked) KeReleaseMutex(&Hw->SpmiMutex, FALSE);
    }
}

// ---------------------------------------------------------------------------
// Data Ranges & Filter Descriptors (WaveRT: Pin 0 Host Render, Pin 1 Bridge Out,
// Pin 2 Host Capture, Pin 3 Bridge In)
// ---------------------------------------------------------------------------
static KSDATARANGE_AUDIO g_WaveDataRanges[] = {
    {
        {
            sizeof(KSDATARANGE_AUDIO),
            0,
            0,
            0,
            STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
            STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM),
            STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)
        },
        2,      // MaxChannels
        16,     // MinBitsPerSample
        16,     // MaxBitsPerSample
        48000,  // MinSampleFreq
        48000   // MaxSampleFreq
    },
    {
        {
            sizeof(KSDATARANGE_AUDIO),
            0,
            0,
            0,
            STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
            STATICGUIDOF(KSDATAFORMAT_SUBTYPE_PCM),
            STATICGUIDOF(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX)
        },
        2,      // MaxChannels
        32,     // MinBitsPerSample
        32,     // MaxBitsPerSample
        48000,  // MinSampleFreq
        48000   // MaxSampleFreq
    }
};

static PKSDATARANGE g_WaveDataRangePtrs[] = {
    (PKSDATARANGE)&g_WaveDataRanges[0],
    (PKSDATARANGE)&g_WaveDataRanges[1]
};

static KSDATARANGE g_BridgeDataRanges[] = {
    {
        sizeof(KSDATARANGE),
        0,
        0,
        0,
        STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
        STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG),
        STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)
    }
};

static PKSDATARANGE g_BridgeDataRangePtrs[] = {
    &g_BridgeDataRanges[0]
};

static PCPIN_DESCRIPTOR g_WavePins[] = {
    // Pin 0: Render Host Sink
    {
        1, 1, 0, NULL,
        {
            0, NULL, 0, NULL,
            SIZEOF_ARRAY(g_WaveDataRangePtrs), g_WaveDataRangePtrs,
            KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK,
            &KSCATEGORY_AUDIO, NULL, 0
        }
    },
    // Pin 1: Render Bridge Source -> Topology
    {
        0, 0, 0, NULL,
        {
            0, NULL, 0, NULL,
            SIZEOF_ARRAY(g_BridgeDataRangePtrs), g_BridgeDataRangePtrs,
            KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE,
            &KSCATEGORY_AUDIO, NULL, 0
        }
    },
    // Pin 2: Capture Host Source
    {
        1, 1, 0, NULL,
        {
            0, NULL, 0, NULL,
            SIZEOF_ARRAY(g_WaveDataRangePtrs), g_WaveDataRangePtrs,
            KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SINK,
            &KSCATEGORY_AUDIO, NULL, 0
        }
    },
    // Pin 3: Capture Bridge Sink <- Topology
    {
        0, 0, 0, NULL,
        {
            0, NULL, 0, NULL,
            SIZEOF_ARRAY(g_BridgeDataRangePtrs), g_BridgeDataRangePtrs,
            KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE,
            &KSCATEGORY_AUDIO, NULL, 0
        }
    }
};

static PCNODE_DESCRIPTOR g_WaveNodes[] = {
    { 0, NULL, &KSNODETYPE_DAC, NULL },
    { 0, NULL, &KSNODETYPE_ADC, NULL }
};

static PCCONNECTION_DESCRIPTOR g_WaveConnections[] = {
    { PCFILTER_NODE, 0, 0, 1 },
    { 0, 0, PCFILTER_NODE, 1 },
    { PCFILTER_NODE, 3, 1, 1 },
    { 1, 0, PCFILTER_NODE, 2 }
};

static PCFILTER_DESCRIPTOR g_WaveFilterDesc = {
    0, NULL,
    sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(g_WavePins), g_WavePins,
    sizeof(PCNODE_DESCRIPTOR), SIZEOF_ARRAY(g_WaveNodes), g_WaveNodes,
    SIZEOF_ARRAY(g_WaveConnections), g_WaveConnections,
    0, NULL
};

// ---------------------------------------------------------------------------
// Topology Filter Descriptor
// Pin 0: Bridge In (from Wave Pin 1), Pin 1: Speaker Out (KSNODETYPE_SPEAKER)
// Pin 2: Mic In (KSNODETYPE_MICROPHONE), Pin 3: Bridge Out (to Wave Pin 3)
// ---------------------------------------------------------------------------
static NTSTATUS NTAPI PropertyHandlerVolume(PPCPROPERTY_REQUEST PropertyRequest);
static NTSTATUS NTAPI PropertyHandlerMute(PPCPROPERTY_REQUEST PropertyRequest);

static PCPROPERTY_ITEM g_VolumeProps[] = {
    {
        &KSPROPSETID_Audio,
        KSPROPERTY_AUDIO_VOLUMELEVEL,
        KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT,
        PropertyHandlerVolume
    }
};

static PCPROPERTY_ITEM g_MuteProps[] = {
    {
        &KSPROPSETID_Audio,
        KSPROPERTY_AUDIO_MUTE,
        KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT,
        PropertyHandlerMute
    }
};

DEFINE_PCAUTOMATION_TABLE_PROP(g_AutoVolume, g_VolumeProps);
DEFINE_PCAUTOMATION_TABLE_PROP(g_AutoMute, g_MuteProps);

static PCPIN_DESCRIPTOR g_TopoPins[] = {
    // Pin 0: Render In from WaveRT
    {
        0, 0, 0, NULL,
        {
            0, NULL, 0, NULL,
            SIZEOF_ARRAY(g_BridgeDataRangePtrs), g_BridgeDataRangePtrs,
            KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE,
            &KSCATEGORY_AUDIO, NULL, 0
        }
    },
    // Pin 1: Speaker Out
    {
        0, 0, 0, NULL,
        {
            0, NULL, 0, NULL,
            SIZEOF_ARRAY(g_BridgeDataRangePtrs), g_BridgeDataRangePtrs,
            KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE,
            &KSNODETYPE_SPEAKER, NULL, 0
        }
    },
    // Pin 2: Mic In
    {
        0, 0, 0, NULL,
        {
            0, NULL, 0, NULL,
            SIZEOF_ARRAY(g_BridgeDataRangePtrs), g_BridgeDataRangePtrs,
            KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_NONE,
            &KSNODETYPE_MICROPHONE, NULL, 0
        }
    },
    // Pin 3: Capture Out to WaveRT
    {
        0, 0, 0, NULL,
        {
            0, NULL, 0, NULL,
            SIZEOF_ARRAY(g_BridgeDataRangePtrs), g_BridgeDataRangePtrs,
            KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_NONE,
            &KSCATEGORY_AUDIO, NULL, 0
        }
    }
};

static PCNODE_DESCRIPTOR g_TopoNodes[] = {
    { 0, &g_AutoVolume, &KSNODETYPE_VOLUME, NULL }, // Node 0: Render Volume
    { 0, &g_AutoMute,   &KSNODETYPE_MUTE,   NULL }, // Node 1: Render Mute
    { 0, &g_AutoVolume, &KSNODETYPE_VOLUME, NULL }, // Node 2: Capture Volume
    { 0, &g_AutoMute,   &KSNODETYPE_MUTE,   NULL }  // Node 3: Capture Mute
};

static PCCONNECTION_DESCRIPTOR g_TopoConnections[] = {
    { PCFILTER_NODE, 0, 0, 1 },
    { 0, 0, 1, 1 },
    { 1, 0, PCFILTER_NODE, 1 },
    { PCFILTER_NODE, 2, 2, 1 },
    { 2, 0, 3, 1 },
    { 3, 0, PCFILTER_NODE, 3 }
};

static PCFILTER_DESCRIPTOR g_TopoFilterDesc = {
    0, NULL,
    sizeof(PCPIN_DESCRIPTOR), SIZEOF_ARRAY(g_TopoPins), g_TopoPins,
    sizeof(PCNODE_DESCRIPTOR), SIZEOF_ARRAY(g_TopoNodes), g_TopoNodes,
    SIZEOF_ARRAY(g_TopoConnections), g_TopoConnections,
    0, NULL
};

static NTSTATUS NTAPI PropertyHandlerVolume(PPCPROPERTY_REQUEST PropertyRequest) {
    ULONG node = PropertyRequest->Node;
    PLONG target = (node == 2) ? &g_AudioHw.MicVolume : &g_AudioHw.MasterVolume;

    if (PropertyRequest->Verb & KSPROPERTY_TYPE_BASICSUPPORT) {
        if (PropertyRequest->ValueSize < sizeof(KSPROPERTY_DESCRIPTION)) {
            PropertyRequest->ValueSize = sizeof(KSPROPERTY_DESCRIPTION) +
                                         sizeof(KSPROPERTY_MEMBERSHEADER) +
                                         sizeof(KSPROPERTY_STEPPING_LONG);
            return STATUS_BUFFER_OVERFLOW;
        }
        PKSPROPERTY_DESCRIPTION desc = (PKSPROPERTY_DESCRIPTION)PropertyRequest->Value;
        desc->AccessFlags = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT;
        desc->DescriptionSize = sizeof(KSPROPERTY_DESCRIPTION) +
                                sizeof(KSPROPERTY_MEMBERSHEADER) +
                                sizeof(KSPROPERTY_STEPPING_LONG);
        desc->PropTypeSet.Set = KSPROPTYPESETID_General;
        desc->PropTypeSet.Id = VT_I4;
        desc->PropTypeSet.Flags = 0;
        desc->MembersListCount = 1;
        desc->Reserved = 0;
        if (PropertyRequest->ValueSize >= desc->DescriptionSize) {
            PKSPROPERTY_MEMBERSHEADER hdr = (PKSPROPERTY_MEMBERSHEADER)(desc + 1);
            hdr->MembersFlags = KSPROPERTY_MEMBER_STEPPEDRANGES;
            hdr->MembersSize = sizeof(KSPROPERTY_STEPPING_LONG);
            hdr->MembersCount = 1;
            hdr->Flags = 0;
            PKSPROPERTY_STEPPING_LONG step = (PKSPROPERTY_STEPPING_LONG)(hdr + 1);
            step->SteppingDelta = 65536 / 2; // 0.5 dB step
            step->Reserved = 0;
            step->Bounds.SignedMinimum = -96 * 65536;
            step->Bounds.SignedMaximum = 0;
            PropertyRequest->ValueSize = desc->DescriptionSize;
        } else {
            PropertyRequest->ValueSize = sizeof(KSPROPERTY_DESCRIPTION);
        }
        return STATUS_SUCCESS;
    }

    if (PropertyRequest->ValueSize < sizeof(LONG) || !PropertyRequest->Value) {
        PropertyRequest->ValueSize = sizeof(LONG);
        return STATUS_BUFFER_TOO_SMALL;
    }

    if (PropertyRequest->Verb & KSPROPERTY_TYPE_GET) {
        *(PLONG)PropertyRequest->Value = *target;
        PropertyRequest->ValueSize = sizeof(LONG);
        return STATUS_SUCCESS;
    }
    if (PropertyRequest->Verb & KSPROPERTY_TYPE_SET) {
        *target = *(PLONG)PropertyRequest->Value;
        if (node == 0) {
            AudioApplySmartPaVolume(&g_AudioHw);
        } else if (node == 2) {
            AudioApplyMicGain(&g_AudioHw);
        }
        return STATUS_SUCCESS;
    }
    return STATUS_INVALID_PARAMETER;
}

static NTSTATUS NTAPI PropertyHandlerMute(PPCPROPERTY_REQUEST PropertyRequest) {
    ULONG node = PropertyRequest->Node;
    BOOLEAN* target = (node == 3) ? &g_AudioHw.MicMute : &g_AudioHw.MasterMute;

    if (PropertyRequest->Verb & KSPROPERTY_TYPE_BASICSUPPORT) {
        if (PropertyRequest->ValueSize < sizeof(ULONG) || !PropertyRequest->Value) {
            PropertyRequest->ValueSize = sizeof(ULONG);
            return STATUS_BUFFER_TOO_SMALL;
        }
        *(PULONG)PropertyRequest->Value = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET | KSPROPERTY_TYPE_BASICSUPPORT;
        PropertyRequest->ValueSize = sizeof(ULONG);
        return STATUS_SUCCESS;
    }

    if (PropertyRequest->ValueSize < sizeof(BOOL) || !PropertyRequest->Value) {
        PropertyRequest->ValueSize = sizeof(BOOL);
        return STATUS_BUFFER_TOO_SMALL;
    }

    if (PropertyRequest->Verb & KSPROPERTY_TYPE_GET) {
        *(PBOOL)PropertyRequest->Value = (*target) ? TRUE : FALSE;
        PropertyRequest->ValueSize = sizeof(BOOL);
        return STATUS_SUCCESS;
    }
    if (PropertyRequest->Verb & KSPROPERTY_TYPE_SET) {
        *target = (*(PBOOL)PropertyRequest->Value) ? TRUE : FALSE;
        if (node == 1) {
            AudioApplySmartPaVolume(&g_AudioHw);
        } else if (node == 3) {
            AudioApplyMicGain(&g_AudioHw);
        }
        return STATUS_SUCCESS;
    }
    return STATUS_INVALID_PARAMETER;
}

// ---------------------------------------------------------------------------
// CMt6899Topology (single-inheritance COM, no CUnknown / stdunk.lib)
// ---------------------------------------------------------------------------
class CMt6899Topology : public IMiniportTopology {
private:
    volatile LONG m_RefCount;
    PPORTTOPOLOGY m_Port;
public:
    CMt6899Topology() : m_RefCount(1), m_Port(NULL) {}
    ~CMt6899Topology() {
        if (m_Port) { m_Port->Release(); m_Port = NULL; }
    }
    STDMETHODIMP_(NTSTATUS) QueryInterface(_In_ REFIID Interface, _COM_Outptr_ PVOID* Object) {
        if (!Object) return STATUS_INVALID_PARAMETER;
        if (AudioGuidEq(Interface, IID_IUnknown) ||
            AudioGuidEq(Interface, IID_IMiniport) ||
            AudioGuidEq(Interface, IID_IMiniportTopology)) {
            *Object = PVOID(PMINIPORTTOPOLOGY(this));
            AddRef();
            return STATUS_SUCCESS;
        }
        *Object = NULL;
        return STATUS_INVALID_PARAMETER;
    }
    STDMETHODIMP_(ULONG) AddRef() {
        return (ULONG)InterlockedIncrement(&m_RefCount);
    }
    STDMETHODIMP_(ULONG) Release() {
        LONG r = InterlockedDecrement(&m_RefCount);
        if (r == 0) {
            delete this;
        }
        return (ULONG)r;
    }
    STDMETHODIMP_(NTSTATUS) GetDescription(_Out_ PPCFILTER_DESCRIPTOR* OutFilterDescriptor) {
        *OutFilterDescriptor = &g_TopoFilterDesc;
        return STATUS_SUCCESS;
    }
    STDMETHODIMP_(NTSTATUS) DataRangeIntersection(
        _In_ ULONG PinId, _In_ PKSDATARANGE ClientDataRange, _In_ PKSDATARANGE MyDataRange,
        _In_ ULONG OutputBufferLength, _Out_opt_ PVOID ResultantFormat, _Out_ PULONG ResultantFormatLength)
    {
        UNREFERENCED_PARAMETER(PinId);
        UNREFERENCED_PARAMETER(ClientDataRange);
        UNREFERENCED_PARAMETER(MyDataRange);
        UNREFERENCED_PARAMETER(OutputBufferLength);
        UNREFERENCED_PARAMETER(ResultantFormat);
        *ResultantFormatLength = 0;
        return STATUS_NOT_IMPLEMENTED;
    }
    STDMETHODIMP_(NTSTATUS) Init(_In_ PUNKNOWN UnknownAdapter, _In_ PRESOURCELIST ResourceList, _In_ PPORTTOPOLOGY Port) {
        UNREFERENCED_PARAMETER(UnknownAdapter);
        UNREFERENCED_PARAMETER(ResourceList);
        m_Port = Port;
        if (m_Port) m_Port->AddRef();
        return STATUS_SUCCESS;
    }
};

// ---------------------------------------------------------------------------
// CMt6899WaveRTStream (single-inheritance COM, no CUnknown / stdunk.lib)
// ---------------------------------------------------------------------------
class CMt6899WaveRTStream : public IMiniportWaveRTStreamNotification {
private:
    volatile LONG     m_RefCount;
    PPORTWAVERTSTREAM m_PortStream;
    BOOLEAN           m_Capture;
    ULONG             m_Channels;
    ULONG             m_SampleRate;
    ULONG             m_BitsPerSample;
    ULONG             m_BytesPerSec;

    PMDL              m_BufferMdl;
    PVOID             m_BufferVa;
    PHYSICAL_ADDRESS  m_BufferPa;
    ULONG             m_BufferSize;
    ULONG             m_NotifyCount;
    PKEVENT           m_NotifyEvent;

    KSSTATE           m_State;
    LARGE_INTEGER     m_StartPerfCounter;
    LARGE_INTEGER     m_PerfFreq;
    ULONGLONG         m_AccumBytes;

    KTIMER            m_NotifyTimer;
    KDPC              m_NotifyDpc;
    BOOLEAN           m_TimerRunning;

    static VOID NTAPI StreamTimerDpc(
        _In_ PKDPC Dpc, _In_opt_ PVOID DeferredContext, _In_opt_ PVOID SysArg1, _In_opt_ PVOID SysArg2)
    {
        UNREFERENCED_PARAMETER(Dpc);
        UNREFERENCED_PARAMETER(SysArg1);
        UNREFERENCED_PARAMETER(SysArg2);
        CMt6899WaveRTStream* self = (CMt6899WaveRTStream*)DeferredContext;
        if (self && self->m_NotifyEvent && self->m_State == KSSTATE_RUN) {
            KeSetEvent(self->m_NotifyEvent, 0, FALSE);
        }
    }

public:
    CMt6899WaveRTStream() : m_RefCount(1),
        m_PortStream(NULL), m_Capture(FALSE), m_Channels(2), m_SampleRate(48000),
        m_BitsPerSample(16), m_BytesPerSec(192000), m_BufferMdl(NULL), m_BufferVa(NULL),
        m_BufferSize(0), m_NotifyCount(0), m_NotifyEvent(NULL),
        m_State(KSSTATE_STOP), m_AccumBytes(0), m_TimerRunning(FALSE)
    {
        m_BufferPa.QuadPart = 0;
        m_StartPerfCounter.QuadPart = 0;
        m_PerfFreq = KeQueryPerformanceCounter(NULL);
        KeInitializeTimerEx(&m_NotifyTimer, NotificationTimer);
        KeInitializeDpc(&m_NotifyDpc, StreamTimerDpc, this);
    }

    ~CMt6899WaveRTStream() {
        SetState(KSSTATE_STOP);
        KeFlushQueuedDpcs();
        if (m_BufferMdl && m_PortStream) {
            m_PortStream->FreePagesFromMdl(m_BufferMdl);
            m_BufferMdl = NULL;
        }
        if (m_PortStream) {
            m_PortStream->Release();
            m_PortStream = NULL;
        }
    }

    STDMETHODIMP_(NTSTATUS) QueryInterface(_In_ REFIID Interface, _COM_Outptr_ PVOID* Object) {
        if (!Object) return STATUS_INVALID_PARAMETER;
        if (AudioGuidEq(Interface, IID_IUnknown) ||
            AudioGuidEq(Interface, IID_IMiniportWaveRTStream) ||
            AudioGuidEq(Interface, IID_IMiniportWaveRTStreamNotification)) {
            *Object = PVOID(PMINIPORTWAVERTSTREAMNOTIFICATION(this));
            AddRef();
            return STATUS_SUCCESS;
        }
        *Object = NULL;
        return STATUS_INVALID_PARAMETER;
    }

    STDMETHODIMP_(ULONG) AddRef() {
        return (ULONG)InterlockedIncrement(&m_RefCount);
    }

    STDMETHODIMP_(ULONG) Release() {
        LONG r = InterlockedDecrement(&m_RefCount);
        if (r == 0) {
            delete this;
        }
        return (ULONG)r;
    }

    NTSTATUS InitStream(_In_ PPORTWAVERTSTREAM PortStream, _In_ BOOLEAN Capture, _In_ PKSDATAFORMAT DataFormat) {
        m_PortStream = PortStream;
        if (m_PortStream) m_PortStream->AddRef();
        m_Capture = Capture;
        return SetFormat(DataFormat);
    }

    STDMETHODIMP_(NTSTATUS) SetFormat(_In_ PKSDATAFORMAT DataFormat) {
        if (!DataFormat || DataFormat->FormatSize < sizeof(KSDATAFORMAT_WAVEFORMATEX)) {
            return STATUS_INVALID_PARAMETER;
        }
        PKSDATAFORMAT_WAVEFORMATEX wf = (PKSDATAFORMAT_WAVEFORMATEX)DataFormat;
        if (wf->WaveFormatEx.nSamplesPerSec != 48000 ||
            (wf->WaveFormatEx.wBitsPerSample != 16 && wf->WaveFormatEx.wBitsPerSample != 32) ||
            wf->WaveFormatEx.nChannels == 0 || wf->WaveFormatEx.nChannels > 2) {
            return STATUS_NOT_SUPPORTED;
        }
        m_Channels = wf->WaveFormatEx.nChannels;
        m_SampleRate = wf->WaveFormatEx.nSamplesPerSec;
        m_BitsPerSample = wf->WaveFormatEx.wBitsPerSample;
        m_BytesPerSec = m_SampleRate * m_Channels * (m_BitsPerSample / 8);
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) AllocateAudioBuffer(
        _In_ ULONG RequestedSize, _Out_ PMDL* AudioBufferMdl, _Out_ ULONG* ActualSize,
        _Out_ ULONG* OffsetFromFirstPage, _Out_ MEMORY_CACHING_TYPE* CacheType)
    {
        return AllocateBufferWithNotification(0, RequestedSize, AudioBufferMdl, ActualSize, OffsetFromFirstPage, CacheType);
    }

    STDMETHODIMP_(VOID) FreeAudioBuffer(_In_opt_ PMDL AudioBufferMdl, _In_ ULONG BufferSize) {
        FreeBufferWithNotification(AudioBufferMdl, BufferSize);
    }

    STDMETHODIMP_(NTSTATUS) AllocateBufferWithNotification(
        _In_ ULONG NotificationCount, _In_ ULONG RequestedSize, _Out_ PMDL* AudioBufferMdl,
        _Out_ ULONG* ActualSize, _Out_ ULONG* OffsetFromFirstPage, _Out_ MEMORY_CACHING_TYPE* CacheType)
    {
        if (!m_PortStream || RequestedSize == 0) return STATUS_INVALID_PARAMETER;
        ULONG aligned = (RequestedSize + 63UL) & ~63UL;
        if (aligned < PAGE_SIZE) aligned = PAGE_SIZE;

        PHYSICAL_ADDRESS lowAddr, highAddr;
        lowAddr.QuadPart = 0;
        highAddr.QuadPart = 0xFFFFFFFFULL; // < 4GB for 32-bit AFE DMA
        PMDL mdl = m_PortStream->AllocateContiguousPagesForMdl(lowAddr, highAddr, aligned);
        if (!mdl) return STATUS_INSUFFICIENT_RESOURCES;

        m_BufferMdl = mdl;
        m_BufferSize = aligned;
        m_NotifyCount = NotificationCount;
        m_BufferPa = m_PortStream->GetPhysicalPageAddress(mdl, 0);

        *AudioBufferMdl = mdl;
        *ActualSize = aligned;
        *OffsetFromFirstPage = 0;
        *CacheType = MmNonCached;

        if (g_AudioHw.AfeBase && m_BufferPa.QuadPart != 0) {
            ULONG paLow = m_BufferPa.LowPart;
            ULONG paEnd = paLow + aligned - 1;
            if (!m_Capture) {
                MtkRegWrite32(g_AudioHw.AfeBase, AFE_DL0_BASE_MSB_OFF, (ULONG)(m_BufferPa.QuadPart >> 32));
                MtkRegWrite32(g_AudioHw.AfeBase, AFE_DL0_BASE_OFF, paLow);
                MtkRegWrite32(g_AudioHw.AfeBase, AFE_DL0_END_MSB_OFF, (ULONG)(m_BufferPa.QuadPart >> 32));
                MtkRegWrite32(g_AudioHw.AfeBase, AFE_DL0_END_OFF, paEnd);
            } else {
                MtkRegWrite32(g_AudioHw.AfeBase, AFE_VUL0_BASE_MSB_OFF, (ULONG)(m_BufferPa.QuadPart >> 32));
                MtkRegWrite32(g_AudioHw.AfeBase, AFE_VUL0_BASE_OFF, paLow);
                MtkRegWrite32(g_AudioHw.AfeBase, AFE_VUL0_END_MSB_OFF, (ULONG)(m_BufferPa.QuadPart >> 32));
                MtkRegWrite32(g_AudioHw.AfeBase, AFE_VUL0_END_OFF, paEnd);
            }
        }
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(VOID) FreeBufferWithNotification(_In_ PMDL AudioBufferMdl, _In_ ULONG BufferSize) {
        UNREFERENCED_PARAMETER(BufferSize);
        if (AudioBufferMdl && m_PortStream) {
            m_PortStream->FreePagesFromMdl(AudioBufferMdl);
            if (AudioBufferMdl == m_BufferMdl) {
                m_BufferMdl = NULL;
                m_BufferSize = 0;
            }
        }
    }

    STDMETHODIMP_(NTSTATUS) RegisterNotificationEvent(_In_ PKEVENT NotificationEvent) {
        m_NotifyEvent = NotificationEvent;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) UnregisterNotificationEvent(_In_ PKEVENT NotificationEvent) {
        if (m_NotifyEvent == NotificationEvent) m_NotifyEvent = NULL;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(VOID) GetHWLatency(_Out_ KSRTAUDIO_HWLATENCY* hwLatency) {
        hwLatency->FifoSize = 64;
        hwLatency->ChipsetDelay = 0;
        hwLatency->CodecDelay = 2;
    }

    STDMETHODIMP_(NTSTATUS) GetPositionRegister(_Out_ KSRTAUDIO_HWREGISTER* Register) {
        UNREFERENCED_PARAMETER(Register);
        return STATUS_NOT_SUPPORTED;
    }

    STDMETHODIMP_(NTSTATUS) GetClockRegister(_Out_ KSRTAUDIO_HWREGISTER* Register) {
        UNREFERENCED_PARAMETER(Register);
        return STATUS_NOT_SUPPORTED;
    }

    STDMETHODIMP_(NTSTATUS) SetState(_In_ KSSTATE State) {
        if (State == m_State) return STATUS_SUCCESS;

        if (State == KSSTATE_RUN) {
            m_StartPerfCounter = KeQueryPerformanceCounter(NULL);
            if (!m_Capture) {
                if (m_BufferSize > 0 && m_BufferPa.LowPart != 0) {
                    AudioStartPlaybackHw(&g_AudioHw,
                                         m_BufferPa.LowPart,
                                         (ULONG)(m_BufferPa.QuadPart >> 32),
                                         m_BufferSize,
                                         m_Channels,
                                         m_BitsPerSample);
                }
            } else {
                if (m_BufferSize > 0 && m_BufferPa.LowPart != 0) {
                    AudioStartCaptureHw(&g_AudioHw,
                                        m_BufferPa.LowPart,
                                        (ULONG)(m_BufferPa.QuadPart >> 32),
                                        m_BufferSize,
                                        m_Channels,
                                        m_BitsPerSample);
                }
            }
            if (m_NotifyCount > 0 && m_BufferSize > 0 && m_BytesPerSec > 0) {
                LONG periodMs = (LONG)((((ULONGLONG)m_BufferSize * 1000ULL) / m_BytesPerSec) / m_NotifyCount);
                if (periodMs < 5) periodMs = 5;
                if (periodMs > 100) periodMs = 100;
                LARGE_INTEGER due;
                due.QuadPart = -(LONGLONG)periodMs * 10000LL;
                KeSetTimerEx(&m_NotifyTimer, due, periodMs, &m_NotifyDpc);
                m_TimerRunning = TRUE;
            }
        } else {
            if (m_State == KSSTATE_RUN) {
                LARGE_INTEGER now = KeQueryPerformanceCounter(NULL);
                LONGLONG dt = now.QuadPart - m_StartPerfCounter.QuadPart;
                if (dt > 0 && m_PerfFreq.QuadPart > 0) {
                    ULONGLONG freq = (ULONGLONG)m_PerfFreq.QuadPart;
                    ULONGLONG secs = (ULONGLONG)dt / freq;
                    ULONGLONG rem  = (ULONGLONG)dt % freq;
                    m_AccumBytes += secs * (ULONGLONG)m_BytesPerSec + (rem * (ULONGLONG)m_BytesPerSec) / freq;
                }
            }
            if (m_TimerRunning) {
                KeCancelTimer(&m_NotifyTimer);
                m_TimerRunning = FALSE;
            }
            if (!m_Capture) {
                if (m_State == KSSTATE_RUN) {
                    AudioStopPlaybackHw(&g_AudioHw);
                }
            } else {
                if (m_State == KSSTATE_RUN) {
                    AudioStopCaptureHw(&g_AudioHw);
                }
            }
            if (State == KSSTATE_STOP) {
                m_AccumBytes = 0;
            }
        }
        m_State = State;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) GetPosition(_Out_ PKSAUDIO_POSITION Position) {
        if (!Position) return STATUS_INVALID_PARAMETER;
        ULONG blockAlign = m_Channels * (m_BitsPerSample / 8);

        if (m_State == KSSTATE_RUN && g_AudioHw.AfeBase &&
            m_BufferSize > 0 && m_BufferPa.LowPart != 0) {
            ULONG cur = MtkRegRead32(g_AudioHw.AfeBase, m_Capture ? AFE_VUL0_CUR_OFF : AFE_DL0_CUR_OFF);
            if (cur >= m_BufferPa.LowPart && cur < (m_BufferPa.LowPart + m_BufferSize)) {
                ULONG hwOff = cur - m_BufferPa.LowPart;
                if (blockAlign > 0) {
                    hwOff = (hwOff / blockAlign) * blockAlign;
                }
                Position->PlayOffset = hwOff;
                Position->WriteOffset = hwOff;
                return STATUS_SUCCESS;
            }
        }

        ULONGLONG totalBytes = m_AccumBytes;
        if (m_State == KSSTATE_RUN) {
            LARGE_INTEGER now = KeQueryPerformanceCounter(NULL);
            LONGLONG dt = now.QuadPart - m_StartPerfCounter.QuadPart;
            if (dt > 0 && m_PerfFreq.QuadPart > 0) {
                ULONGLONG freq = (ULONGLONG)m_PerfFreq.QuadPart;
                ULONGLONG secs = (ULONGLONG)dt / freq;
                ULONGLONG rem  = (ULONGLONG)dt % freq;
                totalBytes += secs * (ULONGLONG)m_BytesPerSec + (rem * (ULONGLONG)m_BytesPerSec) / freq;
            }
        }
        if (blockAlign > 0) {
            totalBytes = (totalBytes / blockAlign) * blockAlign;
        }
        Position->WriteOffset = (m_BufferSize > 0) ? (totalBytes % m_BufferSize) : 0;
        Position->PlayOffset = Position->WriteOffset;
        return STATUS_SUCCESS;
    }
};

// ---------------------------------------------------------------------------
// CMt6899WaveRT (single-inheritance COM, no CUnknown / stdunk.lib)
// ---------------------------------------------------------------------------
class CMt6899WaveRT : public IMiniportWaveRT {
private:
    volatile LONG m_RefCount;
    PPORTWAVERT   m_Port;
public:
    CMt6899WaveRT() : m_RefCount(1), m_Port(NULL) {}
    ~CMt6899WaveRT() {
        if (m_Port) { m_Port->Release(); m_Port = NULL; }
    }

    STDMETHODIMP_(NTSTATUS) QueryInterface(_In_ REFIID Interface, _COM_Outptr_ PVOID* Object) {
        if (!Object) return STATUS_INVALID_PARAMETER;
        if (AudioGuidEq(Interface, IID_IUnknown) ||
            AudioGuidEq(Interface, IID_IMiniport) ||
            AudioGuidEq(Interface, IID_IMiniportWaveRT)) {
            *Object = PVOID(PMINIPORTWAVERT(this));
            AddRef();
            return STATUS_SUCCESS;
        }
        *Object = NULL;
        return STATUS_INVALID_PARAMETER;
    }

    STDMETHODIMP_(ULONG) AddRef() {
        return (ULONG)InterlockedIncrement(&m_RefCount);
    }

    STDMETHODIMP_(ULONG) Release() {
        LONG r = InterlockedDecrement(&m_RefCount);
        if (r == 0) {
            delete this;
        }
        return (ULONG)r;
    }

    STDMETHODIMP_(NTSTATUS) GetDescription(_Out_ PPCFILTER_DESCRIPTOR* OutFilterDescriptor) {
        *OutFilterDescriptor = &g_WaveFilterDesc;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) DataRangeIntersection(
        _In_ ULONG PinId, _In_ PKSDATARANGE ClientDataRange, _In_ PKSDATARANGE MyDataRange,
        _In_ ULONG OutputBufferLength, _Out_opt_ PVOID ResultantFormat, _Out_ PULONG ResultantFormatLength)
    {
        UNREFERENCED_PARAMETER(PinId);
        if (!ClientDataRange || !MyDataRange) return STATUS_INVALID_PARAMETER;

        ULONG ch = 2;
        ULONG bits = 16;
        if (ClientDataRange->FormatSize >= sizeof(KSDATARANGE_AUDIO)) {
            PKSDATARANGE_AUDIO c = (PKSDATARANGE_AUDIO)ClientDataRange;
            if (48000UL < c->MinimumSampleFrequency || 48000UL > c->MaximumSampleFrequency) {
                return STATUS_NO_MATCH;
            }
            if (c->MaximumChannels == 0) {
                return STATUS_NO_MATCH;
            }
            if (c->MaximumBitsPerSample < 16 || c->MinimumBitsPerSample > 32) {
                return STATUS_NO_MATCH;
            }
            ch = (c->MaximumChannels >= 2) ? 2 : 1;
            bits = (c->MinimumBitsPerSample == 32 && c->MaximumBitsPerSample == 32) ? 32 : 16;
        }

        *ResultantFormatLength = sizeof(KSDATAFORMAT_WAVEFORMATEX);
        if (OutputBufferLength == 0) return STATUS_BUFFER_OVERFLOW;
        if (OutputBufferLength < sizeof(KSDATAFORMAT_WAVEFORMATEX) || !ResultantFormat) return STATUS_BUFFER_TOO_SMALL;

        ULONG blockAlign = ch * (bits / 8);
        PKSDATAFORMAT_WAVEFORMATEX outFmt = (PKSDATAFORMAT_WAVEFORMATEX)ResultantFormat;
        RtlZeroMemory(outFmt, sizeof(*outFmt));
        outFmt->DataFormat = (bits == 32) ? g_WaveDataRanges[1].DataRange : g_WaveDataRanges[0].DataRange;
        outFmt->DataFormat.FormatSize = sizeof(KSDATAFORMAT_WAVEFORMATEX);
        outFmt->DataFormat.SampleSize = blockAlign;
        outFmt->WaveFormatEx.wFormatTag = WAVE_FORMAT_PCM;
        outFmt->WaveFormatEx.nChannels = (WORD)ch;
        outFmt->WaveFormatEx.nSamplesPerSec = 48000;
        outFmt->WaveFormatEx.wBitsPerSample = (WORD)bits;
        outFmt->WaveFormatEx.nBlockAlign = (WORD)blockAlign;
        outFmt->WaveFormatEx.nAvgBytesPerSec = 48000 * blockAlign;
        outFmt->WaveFormatEx.cbSize = 0;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) Init(_In_ PUNKNOWN UnknownAdapter, _In_ PRESOURCELIST ResourceList, _In_ PPORTWAVERT Port) {
        UNREFERENCED_PARAMETER(UnknownAdapter);
        UNREFERENCED_PARAMETER(ResourceList);
        m_Port = Port;
        if (m_Port) m_Port->AddRef();
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) GetDeviceDescription(_Out_ PDEVICE_DESCRIPTION DeviceDescription) {
        RtlZeroMemory(DeviceDescription, sizeof(*DeviceDescription));
        DeviceDescription->Master = TRUE;
        DeviceDescription->ScatterGather = TRUE;
        DeviceDescription->Dma32BitAddresses = TRUE;
        DeviceDescription->Dma64BitAddresses = FALSE;
        DeviceDescription->InterfaceType = Internal;
        DeviceDescription->MaximumLength = 0x100000;
        return STATUS_SUCCESS;
    }

    STDMETHODIMP_(NTSTATUS) NewStream(
        _Out_ PMINIPORTWAVERTSTREAM* Stream, _In_ PPORTWAVERTSTREAM PortStream,
        _In_ ULONG Pin, _In_ BOOLEAN Capture, _In_ PKSDATAFORMAT DataFormat)
    {
        UNREFERENCED_PARAMETER(Pin);
        if (!Stream) return STATUS_INVALID_PARAMETER;
        *Stream = NULL;
        CMt6899WaveRTStream* s = new(NonPagedPoolNx, MT6899_AUDIO_TAG) CMt6899WaveRTStream();
        if (!s) return STATUS_INSUFFICIENT_RESOURCES;
        NTSTATUS st = s->InitStream(PortStream, Capture, DataFormat);
        if (!NT_SUCCESS(st)) {
            s->Release();
            return st;
        }
        // Transfer the initial m_RefCount == 1 ownership directly to PortCls.
        *Stream = PMINIPORTWAVERTSTREAM(s);
        return STATUS_SUCCESS;
    }
};

// ---------------------------------------------------------------------------
// PortCls Adapter StartDevice / DriverEntry
// ---------------------------------------------------------------------------
static VOID AudioUnmapHardware(_In_ PMT6899_AUDIO_HW Hw) {
    AudioStopPlaybackHw(Hw);
    AudioStopCaptureHw(Hw);
    if (Hw->AfeReady) {
        (VOID)MtkSmcCall(MTK_SIP_AUDIO_CONTROL, 2, 0, 0); // DRAM_RELEASE
        Hw->AfeReady = FALSE;
    }
    if (Hw->AfeBase)      { MmUnmapIoSpace((PVOID)Hw->AfeBase, Hw->AfeLen);   Hw->AfeBase = NULL; }
    if (Hw->I2c6Base)     { MmUnmapIoSpace((PVOID)Hw->I2c6Base, Hw->I2c6Len); Hw->I2c6Base = NULL; }
    if (Hw->SpmBase)      { MmUnmapIoSpace((PVOID)Hw->SpmBase, 0x1000);       Hw->SpmBase = NULL; }
    if (Hw->GpioBase)     { MmUnmapIoSpace((PVOID)Hw->GpioBase, 0x1000);      Hw->GpioBase = NULL; }
    if (Hw->TopckgenBase) { MmUnmapIoSpace((PVOID)Hw->TopckgenBase, 0x1000);  Hw->TopckgenBase = NULL; }
    if (Hw->ApmixedBase)  { MmUnmapIoSpace((PVOID)Hw->ApmixedBase, 0x1000);   Hw->ApmixedBase = NULL; }
    if (Hw->InfraAoBase)  { MmUnmapIoSpace((PVOID)Hw->InfraAoBase, 0x1000);   Hw->InfraAoBase = NULL; }
    if (Hw->PericfgBase)  { MmUnmapIoSpace((PVOID)Hw->PericfgBase, 0x1000);   Hw->PericfgBase = NULL; }
    if (Hw->ImpIicWBase)  { MmUnmapIoSpace((PVOID)Hw->ImpIicWBase, 0x1000);   Hw->ImpIicWBase = NULL; }
    if (Hw->SpmiBase)     { MmUnmapIoSpace((PVOID)Hw->SpmiBase, 0x1000);      Hw->SpmiBase = NULL; }
}

static PDRIVER_UNLOAD g_OrigDriverUnload = NULL;

static NTSTATUS NTAPI AudioStartDevice(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList
) {
    UNREFERENCED_PARAMETER(Irp);
    RtlZeroMemory(&g_AudioHw, sizeof(g_AudioHw));
    KeInitializeMutex(&g_AudioHw.I2cMutex, 0);
    KeInitializeMutex(&g_AudioHw.SpmiMutex, 0);
    g_AudioHw.MasterVolume = 0;

    AudioLogReset("=== mt6899audio v1.2.2.0 StartDevice ===\r\n");

    ULONG memCount = ResourceList ? ResourceList->NumberOfMemories() : 0;
    AudioLog("ACPI memCount=%lu\r\n", memCount);
    for (ULONG i = 0; i < memCount; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = ResourceList->FindTranslatedMemory(i);
        if (!d) continue;
        AudioLog("  mem[%lu]: pa=0x%llX len=0x%lX\r\n", i, (ULONGLONG)d->u.Memory.Start.QuadPart, d->u.Memory.Length);
        if (i == 0) {
            g_AudioHw.AfeLen = d->u.Memory.Length;
            g_AudioHw.AfeBase = (volatile UCHAR*)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        } else if (i == 1) {
            g_AudioHw.I2c6Len = d->u.Memory.Length;
            g_AudioHw.I2c6Base = (volatile UCHAR*)MmMapIoSpaceEx(d->u.Memory.Start, d->u.Memory.Length, PAGE_READWRITE | PAGE_NOCACHE);
        }
    }

    PHYSICAL_ADDRESS pa;
    if (!g_AudioHw.AfeBase) {
        pa.QuadPart = (LONGLONG)MT6899_AFE_PHYS;
        g_AudioHw.AfeLen = MT6899_AFE_LEN;
        g_AudioHw.AfeBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, MT6899_AFE_LEN, PAGE_READWRITE | PAGE_NOCACHE);
        AudioLog("Fallback AFE mapped: pa=0x%llX base=%p\r\n", MT6899_AFE_PHYS, (PVOID)g_AudioHw.AfeBase);
    }
    if (!g_AudioHw.I2c6Base) {
        pa.QuadPart = (LONGLONG)MT6899_I2C6_PHYS;
        g_AudioHw.I2c6Len = MT6899_I2C6_LEN;
        g_AudioHw.I2c6Base = (volatile UCHAR*)MmMapIoSpaceEx(pa, MT6899_I2C6_LEN, PAGE_READWRITE | PAGE_NOCACHE);
        AudioLog("Fallback I2C6 mapped: pa=0x%llX base=%p\r\n", MT6899_I2C6_PHYS, (PVOID)g_AudioHw.I2c6Base);
    }

    pa.QuadPart = (LONGLONG)MT6899_SPM_PHYS;
    g_AudioHw.SpmBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = (LONGLONG)MT6899_GPIO_PHYS;
    g_AudioHw.GpioBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = (LONGLONG)MT6899_TOPCKGEN_PHYS;
    g_AudioHw.TopckgenBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = (LONGLONG)MT6899_APMIXED_PHYS;
    g_AudioHw.ApmixedBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = (LONGLONG)MT6899_INFRA_AO_PHYS;
    g_AudioHw.InfraAoBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = (LONGLONG)MT6899_PERICFG_AO_PHYS;
    g_AudioHw.PericfgBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = (LONGLONG)MT6899_IMP_IIC_W_PHYS;
    g_AudioHw.ImpIicWBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = (LONGLONG)MT6899_SPMI_PMIF_PHYS;
    g_AudioHw.SpmiBase = (volatile UCHAR*)MmMapIoSpaceEx(pa, 0x1000, PAGE_READWRITE | PAGE_NOCACHE);

    AudioPowerOnHardware(&g_AudioHw);

    // 1. Register WaveRT subdevice ("Wave")
    PPORT portWave = NULL;
    NTSTATUS st = PcNewPort(&portWave, CLSID_PortWaveRT);
    if (!NT_SUCCESS(st)) { AudioUnmapHardware(&g_AudioHw); return st; }

    CMt6899WaveRT* miniWave = new(NonPagedPoolNx, MT6899_AUDIO_TAG) CMt6899WaveRT();
    if (!miniWave) { portWave->Release(); AudioUnmapHardware(&g_AudioHw); return STATUS_INSUFFICIENT_RESOURCES; }

    st = portWave->Init(DeviceObject, Irp, PUNKNOWN(PMINIPORTWAVERT(miniWave)), NULL, ResourceList);
    if (!NT_SUCCESS(st)) {
        miniWave->Release();
        portWave->Release();
        AudioUnmapHardware(&g_AudioHw);
        return st;
    }

    st = PcRegisterSubdevice(DeviceObject, (PWSTR)L"Wave", portWave);
    if (!NT_SUCCESS(st)) {
        miniWave->Release();
        portWave->Release();
        AudioUnmapHardware(&g_AudioHw);
        return st;
    }

    // 2. Register Topology subdevice ("Topology")
    PPORT portTopo = NULL;
    st = PcNewPort(&portTopo, CLSID_PortTopology);
    if (!NT_SUCCESS(st)) {
        miniWave->Release();
        portWave->Release();
        AudioUnmapHardware(&g_AudioHw);
        return st;
    }

    CMt6899Topology* miniTopo = new(NonPagedPoolNx, MT6899_AUDIO_TAG) CMt6899Topology();
    if (!miniTopo) {
        portTopo->Release();
        miniWave->Release();
        portWave->Release();
        AudioUnmapHardware(&g_AudioHw);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    st = portTopo->Init(DeviceObject, Irp, PUNKNOWN(PMINIPORTTOPOLOGY(miniTopo)), NULL, ResourceList);
    if (NT_SUCCESS(st)) {
        st = PcRegisterSubdevice(DeviceObject, (PWSTR)L"Topology", portTopo);
    }
    if (NT_SUCCESS(st)) {
        (VOID)PcRegisterPhysicalConnection(DeviceObject, portWave, 1, portTopo, 0);
        (VOID)PcRegisterPhysicalConnection(DeviceObject, portTopo, 3, portWave, 3);
    }

    miniTopo->Release();
    portTopo->Release();
    miniWave->Release();
    portWave->Release();

    if (!NT_SUCCESS(st)) {
        AudioUnmapHardware(&g_AudioHw);
    }
    AudioLog("StartDevice DONE: st=0x%08X\r\n", st);
    return st;
}

static NTSTATUS NTAPI AudioAddDevice(_In_ PDRIVER_OBJECT DriverObject, _In_ PDEVICE_OBJECT PhysicalDeviceObject) {
    return PcAddAdapterDevice(DriverObject, PhysicalDeviceObject, AudioStartDevice, 2, 0);
}

static VOID NTAPI AudioDriverUnload(_In_ PDRIVER_OBJECT DriverObject) {
    AudioUnmapHardware(&g_AudioHw);
    if (g_OrigDriverUnload) {
        g_OrigDriverUnload(DriverObject);
    }
}

extern "C" NTSTATUS NTAPI DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath) {
    NTSTATUS st = PcInitializeAdapterDriver(DriverObject, RegistryPath, AudioAddDevice);
    if (NT_SUCCESS(st)) {
        g_OrigDriverUnload = DriverObject->DriverUnload;
        DriverObject->DriverUnload = AudioDriverUnload;
    }
    return st;
}
