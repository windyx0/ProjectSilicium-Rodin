#include <ntddk.h>
#include <stdarg.h>
#include <ntstrsafe.h>
#include <wdf.h>
#include "mt6899gpu.h"

#define MT6899_GPU_TAG 'upGM'

// Verified MT6899 physical addresses (fdt.dts, mtk_gpueb.ko, mtk_gpufreq_wrapper.ko, mali_kbase_mt6899_r49.ko)
#define GPUEB_SRAM_PAGE_PHYS    0x13C4F000ULL
#define GPUEB_SRAM_PAGE_LEN     0x00001000UL
#define OFF_GPUEB_GPR_BASE      0x0D1CUL      // 0x13C4FD1C (GPR[0..15])
#define OFF_GPUEB_GPR13         0x0D50UL      // 0x13C4FD1C + 13*4 = 0x13C4FD50 (dynamic IPI magic)
#define OFF_MBOX0_SEND_PIN1     0x0D90UL      // 0x13C4FD80 + 4*4  (IPI_ID_GPUFREQ TX, 8 dwords)
#define OFF_MBOX0_RECV_PIN1     0x0E68UL      // 0x13C4FD80 + 58*4 (IPI_ID_GPUFREQ RX, 8 dwords)

#define GPUEB_MBOX0_CTRL_PHYS   0x13C62000ULL
#define GPUEB_MBOX0_CTRL_LEN    0x00001000UL
#define OFF_MBOX0_SEND          0x0000UL      // busy status bitmask
#define OFF_MBOX0_SET           0x0004UL      // AP -> GPUEB trigger IRQ
#define OFF_MBOX0_INIT          0x0008UL
#define OFF_MBOX0_CLR           0x0074UL      // GPUEB -> AP IRQ clear
#define OFF_MBOX0_RECV          0x0078UL      // GPUEB -> AP IRQ status
#define GPUFREQ_PIN_BIT         (1UL << 1)    // pin 1 = IPI_ID_GPUFREQ

#define SPM_BASE_PHYS           0x1C001000ULL
#define SPM_BASE_LEN            0x00001000UL
#define OFF_MFG0_PWR_CON        0x0F04UL

#define GPUEB_SHM_PHYS          0x7F880000ULL
#define GPUEB_SHM_LEN           0x00004000UL
#define OFF_SHM_PWR_CTRL_SUPP   0x00CCUL
#define OFF_SHM_SHADER_PRESENT  0x00D8UL

#define MALI_REG_PHYS           0x13000000ULL
#define MALI_REG_LEN            MT6899GPU_MALI_REG_LEN // 0x100000 (1 MB: regs + Doorbells 0..7)

// GPUEB IPI_ID_GPUFREQ command IDs (mtk_gpufreq_wrapper.ko)
#define GPUFREQ_CMD_INIT_SHM    0UL
#define GPUFREQ_CMD_POWER_CTRL  6UL
#define GPUFREQ_CMD_ACTIVE_SLP  7UL
#define GPUFREQ_CMD_DUAL_COMMIT 9UL

// Mali-G720 (Valhall Arch 12.8 r0p1 / CSF v3.0) registers — verified from kbase_regmap_v12_init
#define MALI_GPU_ID                     0x0000UL
#define MALI_L2_FEATURES                0x0004UL
#define MALI_CORE_FEATURES              0x0008UL
#define MALI_TILER_FEATURES             0x000CUL
#define MALI_MEM_FEATURES               0x0010UL
#define MALI_MMU_FEATURES               0x0014UL
#define MALI_AS_PRESENT                 0x0018UL
#define MALI_CSF_ID                     0x001CUL
#define MALI_GPU_IRQ_RAWSTAT            0x0020UL
#define MALI_GPU_IRQ_CLEAR              0x0024UL
#define MALI_GPU_IRQ_MASK               0x0028UL
#define MALI_GPU_COMMAND                0x0030UL
#define MALI_GPU_FAULTSTATUS            0x003CUL
#define MALI_GPU_FAULTADDRESS_LO        0x0040UL
#define MALI_L2_CONFIG                  0x0048UL
#define MALI_GPU_FEATURES_LO            0x0060UL
#define MALI_GPU_FEATURES_HI            0x0064UL
#define MALI_CYCLE_COUNT_LO             0x0090UL
#define MALI_TIMESTAMP_LO               0x0098UL
#define MALI_THREAD_MAX_THREADS         0x00A0UL
#define MALI_THREAD_MAX_WORKGROUP_SIZE  0x00A4UL
#define MALI_THREAD_MAX_BARRIER_SIZE    0x00A8UL
#define MALI_THREAD_FEATURES            0x00ACUL
#define MALI_TEXTURE_FEATURES_0         0x00B0UL
#define MALI_SHADER_PRESENT_LO          0x0100UL
#define MALI_TILER_PRESENT_LO           0x0110UL
#define MALI_L2_PRESENT_LO              0x0120UL
#define MALI_SHADER_READY_LO            0x0140UL
#define MALI_TILER_READY_LO             0x0150UL
#define MALI_L2_READY_LO                0x0160UL
#define MALI_SHADER_PWRON_LO            0x0180UL
#define MALI_SHADER_PWRFEATURES         0x0188UL
#define MALI_TILER_PWRON_LO             0x0190UL
#define MALI_L2_PWRON_LO                0x01A0UL
#define MALI_SHADER_PWROFF_LO           0x01C0UL
#define MALI_TILER_PWROFF_LO            0x01D0UL
#define MALI_L2_PWROFF_LO               0x01E0UL
#define MALI_SHADER_PWRTRANS_LO         0x0200UL
#define MALI_TILER_PWRTRANS_LO          0x0210UL
#define MALI_L2_PWRTRANS_LO             0x0220UL
#define MALI_ASN_HASH_0                 0x02C0UL
#define MALI_ASN_HASH_1                 0x02C4UL
#define MALI_ASN_HASH_2                 0x02C8UL
#define MALI_COHERENCY_FEATURES         0x0300UL
#define MALI_COHERENCY_ENABLE           0x0304UL
#define MALI_MCU_CONTROL                0x0700UL
#define MALI_MCU_STATUS                 0x0704UL

#define MALI_JOB_IRQ_RAWSTAT            0x1000UL
#define MALI_JOB_IRQ_CLEAR              0x1004UL
#define MALI_JOB_IRQ_MASK               0x1008UL
#define MALI_JOB_IRQ_GLOBAL_IF          0x80000000UL

#define MALI_MMU_IRQ_RAWSTAT            0x2000UL
#define MALI_MMU_IRQ_CLEAR              0x2004UL
#define MALI_MMU_IRQ_MASK               0x2008UL

#define MALI_AS_BASE(as)                (0x2400UL + ((ULONG)(as) * 0x40UL))
#define MALI_AS_TRANSTAB                0x00UL
#define MALI_AS_MEMATTR                 0x08UL
#define MALI_AS_LOCKADDR                0x10UL
#define MALI_AS_COMMAND                 0x18UL
#define MALI_AS_FAULTSTATUS             0x1CUL
#define MALI_AS_FAULTADDRESS            0x20UL
#define MALI_AS_STATUS                  0x28UL
#define MALI_AS_TRANSCFG                0x30UL

#define MALI_AS_CMD_UPDATE              0x00000001UL
#define MALI_AS_CMD_FLUSH_PT            0x00000004UL
#define MALI_AS_LOCK_ALL_48BIT          0x000000000000002FULL

#define MALI_DOORBELL(n)                (0x080000UL + ((ULONG)(n) * 0x10000UL))

#define MALI_CMD_SOFT_RESET             0x00000101UL
#define MALI_CMD_HARD_RESET             0x00000201UL
#define MALI_IRQ_RESET_DONE             (1UL << 8)
#define MALI_COHERENCY_NONE             0x1FUL

// Mali LPAE MMU constants
#define MALI_AS_MEMATTR_VAL             0x00084C8D888D8F8FULL
#define MALI_AS_TRANSCFG_VAL            0x0000000042000006ULL
#define MALI_PTE_TABLE                  0x403ULL
#define MALI_PTE_LEAF_BASE              0x403ULL
#define MALI_PTE_SH_IS                  0x300ULL
#define MALI_PTE_AP_RW                  0x040ULL
#define MALI_PTE_AP_RO                  0x0C0ULL
#define MALI_PTE_ATTR_IDX5              (5ULL << 2)
#define MALI_PTE_UXN                    (1ULL << 54)
#define MALI_PTE_RW_CACHED              (MALI_PTE_UXN | MALI_PTE_LEAF_BASE | MALI_PTE_AP_RW)
#define MALI_PTE_RW_UNCACHED            (MALI_PTE_UXN | MALI_PTE_LEAF_BASE | MALI_PTE_AP_RW | MALI_PTE_ATTR_IDX5)

// CSF firmware & shared interface constants
#define CSF_FW_MAGIC                    0xC3F13A6EUL
#define CSF_FW_MAX_SIZE                 0x00100000UL
#define CSF_ARENA_SIZE                  0x00300000UL  // 3 MB persistent MCU arena
#define CSF_ARENA_PAGES                 (CSF_ARENA_SIZE / 0x1000UL) // 768 pages
#define CSF_SHARED_VA_BASE              0x04000000ULL
#define CSF_SHARED_VA_END               0x04010000ULL

// Persistent AS 0 slot mappings inside the 3 MB MCU arena (4 CSG slots x 4 queues)
#define MAX_CSG_SLOTS                   4UL
#define MAX_QUEUES_PER_GROUP            4UL
#define MAX_VM_SLOTS                    7UL           // AS 1..7
#define MAX_BO_PER_CLIENT               16384UL
#define MAX_BO_SIZE                     (1024ULL * 1024ULL * 1024ULL)  // 1 GB per BO
#define MAX_CLIENT_BO_BYTES             (6144ULL * 1024ULL * 1024ULL)  // 6 GB per client
#define VM_PT_ARENA_SIZE                0x00800000UL  // 8 MB fallback (2048 PT pages = ~4 GB VA)
#define VM_PT_ARENA_SIZE_LARGE          0x01000000UL  // 16 MB preferred (4096 PT pages = ~8 GB VA)
#define VM_PT_ARENA_PAGES               (VM_PT_ARENA_SIZE / 0x1000UL)
#define USER_MAX_GPU_VA                 0x00007FF000000000ULL
#define KERNEL_CSI_VA_BASE              0x00007FF800000000ULL
#define CSI_RING_BYTES                  0x00004000UL  // 16 KB (128 x 128B packets)
#define CSI_RING_PAGES                  (CSI_RING_BYTES / 0x1000UL)
#define CSI_RING_FENCE_BYTES            (CSI_RING_BYTES + 0x1000UL) // 20 KB (5 pages)
#define CSI_RING_OFF_MASK               0x3F80ULL

#define AS0_VA_CS_USER_IN(s, q)         (0x05000000ULL + ((((ULONGLONG)(s) * MAX_QUEUES_PER_GROUP) + (ULONGLONG)(q)) * 0x2000ULL))
#define AS0_VA_CS_USER_OUT(s, q)        (AS0_VA_CS_USER_IN(s, q) + 0x1000ULL)
#define AS0_VA_CSG_SUSPEND(s)           (0x05100000ULL + ((ULONGLONG)(s) * 0x20000ULL))
#define AS0_VA_CSG_PROTM_SUSPEND(s)     (AS0_VA_CSG_SUSPEND(s) + 0x10000ULL)
#define CSG_SUSPEND_BYTES               0x00010000UL  // 64 KB
#define CSG_SUSPEND_PAGES               (CSG_SUSPEND_BYTES / 0x1000UL)

// Stage 1b self-test fixed VAs
#define AS1_VA_RING                     0x00010000ULL
#define AS1_VA_OUTPUT                   0x00020000ULL
#define TEST_CANARY_INIT                0xDEAD0000DEAD0000ULL
#define TEST_EXPECT_QWORD0              0x68990720CAFEBABEULL
#define TEST_EXPECT_QWORD2              0x202612241337C0DEULL

// GLB interface offsets
#define GLB_VERSION                     0x0000UL
#define GLB_FEATURES                    0x0004UL
#define GLB_INPUT_VA                    0x0008UL
#define GLB_OUTPUT_VA                   0x000CUL
#define GLB_GROUP_NUM                   0x0010UL
#define GLB_GROUP_STRIDE                0x0014UL

#define GLB_REQ                         0x0000UL
#define GLB_ACK_IRQ_MASK                0x0004UL
#define GLB_DB_REQ                      0x0008UL
#define GLB_PROGRESS_TIMER              0x0010UL
#define GLB_PWROFF_TIMER                0x0014UL
#define GLB_ALLOC_EN_LO                 0x0018UL
#define GLB_ALLOC_EN_HI                 0x001CUL

#define GLB_ACK                         0x0000UL
#define GLB_DB_ACK                      0x0008UL

#define GLB_REQ_HALT_MASK               (1UL << 0)
#define GLB_REQ_CFG_MASK                0x0000000EUL
#define GLB_REQ_CFG_ALLOC_EN_MASK       (1UL << 2)
#define GLB_REQ_CFG_CORE_ATTR_MASK      0x0000000CUL
#define GLB_REQ_PING_MASK               (1UL << 8)
#define GLB_ACK_IRQ_MASK_VAL            0x44810F1EUL

#define CSG_REQ_START                   0x00000001UL
#define CSG_REQ_TERMINATE               0x00000002UL
#define CSG_REQ_EP_CFG_BIT              (1UL << 4)
#define CSG_REQ_STATUS_UPDATE_BIT       (1UL << 5)
#define CS_REQ_START                    0x00000001UL
#define CS_REQ_STOP                     0x00000002UL

#define GPU_LOG_RING_SIZE               32768UL
#define GPU_LOG_LINE_MAX                512UL

// Valhall v12 CSF instruction encoders (verified from Mesa src/panfrost/genxml/v12.xml)
static __forceinline ULONGLONG CsfNop(VOID) { return 0ULL; }
static __forceinline ULONGLONG CsfMove48(UCHAR Dst, ULONGLONG Imm48) {
    return (1ULL << 56) | ((ULONGLONG)Dst << 48) | (Imm48 & 0xFFFFFFFFFFFFULL);
}
static __forceinline ULONGLONG CsfMove32(UCHAR Dst, ULONG Imm32) {
    return (2ULL << 56) | ((ULONGLONG)Dst << 48) | (ULONGLONG)Imm32;
}
static __forceinline ULONGLONG CsfStoreMultiple(UCHAR Base, UCHAR Addr, USHORT Mask, SHORT Off) {
    return (21ULL << 56) | ((ULONGLONG)Base << 48) | ((ULONGLONG)Addr << 40) |
           ((ULONGLONG)Mask << 16) | (ULONGLONG)(USHORT)Off;
}
static __forceinline ULONGLONG CsfWait(USHORT WaitMask) {
    return (3ULL << 56) | ((ULONGLONG)WaitMask << 16);
}
static __forceinline ULONGLONG CsfCall(UCHAR AddrReg, UCHAR LenReg) {
    return (32ULL << 56) | ((ULONGLONG)AddrReg << 40) | ((ULONGLONG)LenReg << 32);
}
static __forceinline ULONGLONG CsfFlushCache2(UCHAR L2Mode, UCHAR LscMode, UCHAR OtherMode, USHORT WaitMask, UCHAR FlushIdReg, UCHAR SigSlot) {
    return (36ULL << 56) | ((ULONGLONG)(SigSlot & 0xFU) << 48) | ((ULONGLONG)FlushIdReg << 40) |
           ((ULONGLONG)WaitMask << 16) | ((ULONGLONG)(OtherMode & 0xFU) << 8) |
           ((ULONGLONG)(LscMode & 0xFU) << 4) | (ULONGLONG)(L2Mode & 0xFU);
}
static __forceinline ULONGLONG CsfSyncSet64(UCHAR Defer, UCHAR Sig, UCHAR Addr, UCHAR Data, USHORT WaitMask, UCHAR Scope, UCHAR Err) {
    return (52ULL << 56) | ((ULONGLONG)(Defer & 1U) << 52) | ((ULONGLONG)(Sig & 0xFU) << 48) |
           ((ULONGLONG)Addr << 40) | ((ULONGLONG)Data << 32) | ((ULONGLONG)WaitMask << 16) |
           ((ULONGLONG)(Scope & 3U) << 1) | (ULONGLONG)(Err & 1U);
}
static __forceinline ULONGLONG CsfSyncWait64(UCHAR Cond, UCHAR Addr, UCHAR Data, UCHAR ErrReject) {
    return (53ULL << 56) | ((ULONGLONG)Addr << 40) | ((ULONGLONG)Data << 32) |
           ((ULONGLONG)(Cond & 0xFU) << 28) | (ULONGLONG)(ErrReject & 1U);
}

typedef struct _CSF_ARENA {
    PUCHAR      BaseVa;
    ULONGLONG   BasePhys;
    ULONG       Size;
    ULONG       TotalPages;
    ULONG       UsedPages;
} CSF_ARENA, *PCSF_ARENA;

typedef struct _GPU_CLIENT_CONTEXT GPU_CLIENT_CONTEXT, *PGPU_CLIENT_CONTEXT;

typedef struct _GPU_BO {
    BOOLEAN     InUse;
    ULONG       Flags;
    ULONG       MapRefCount;
    ULONGLONG   Size;
    PMDL        Mdl;
    PVOID       UserVa;
    PVOID       KernelVa;
    PEPROCESS   OwnerProcess;
} GPU_BO, *PGPU_BO;

typedef struct _GPU_VM {
    BOOLEAN             InUse;
    ULONG               AsNum;       // 1..7
    PGPU_CLIENT_CONTEXT Owner;
    CSF_ARENA           PtArena;     // 512 KB WC page table pool (page 0 = L0)
    ULONGLONG           L0Phys;
} GPU_VM, *PGPU_VM;

typedef struct _GPU_QUEUE {
    ULONG               DbSlot;      // 1 + slot * MAX_QUEUES_PER_GROUP + q (1..16)
    PUCHAR              RingFenceVa; // 5 pages WC: pages0..3 = CSI ring (16KB), page4 = fence (4KB)
    ULONGLONG           RingFencePhys;
    ULONGLONG           RingGpuVa;
    ULONGLONG           FenceGpuVa;
    PUCHAR              CsiIn;
    PUCHAR              CsiOut;
    PUCHAR              CsUserIn;
    PUCHAR              CsUserOut;
    ULONGLONG           RingInsert;
    ULONGLONG           NextFence;
    ULONGLONG           RingEndAtSeq[128];
} GPU_QUEUE, *PGPU_QUEUE;

typedef struct _GPU_GROUP {
    BOOLEAN             InUse;
    ULONG               CsgSlot;     // 0..3
    ULONG               VmId;        // 1..7 (matches AsNum)
    ULONG               Priority;
    ULONG               QueueCount;  // 1..MAX_QUEUES_PER_GROUP
    ULONG               StateFlags;  // bit0=TIMEDOUT, bit1=FATAL_COUNT
    ULONG               FatalQueues;
    PGPU_CLIENT_CONTEXT Owner;
    PUCHAR              CsgIn;
    PUCHAR              CsgOut;
    GPU_QUEUE           Queues[MAX_QUEUES_PER_GROUP];
} GPU_GROUP, *PGPU_GROUP;

struct _GPU_CLIENT_CONTEXT {
    ULONG       ClientId;
    ULONGLONG   TotalBoBytes;
    PGPU_BO     Bos;         // Dynamically allocated array of MAX_BO_PER_CLIENT entries
};

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(GPU_CLIENT_CONTEXT, GetClientContext);

typedef struct _GPU_DEVICE_CONTEXT {
    WDFDEVICE       WdfDevice;
    WDFWAITLOCK     IpiLock;
    WDFWAITLOCK     RuntimeLock;
    WDFWAITLOCK     BoSyncLock;

    PUCHAR          GpuebSramBase;
    PUCHAR          MboxCtrlBase;
    PUCHAR          SpmBase;
    PUCHAR          ShmBase;
    PUCHAR          MaliBase;

    BOOLEAN         GpuebReady;
    BOOLEAN         ShmInitOk;
    BOOLEAN         PoweredOn;
    BOOLEAN         McuRunning;
    ULONG           GpuebMagic;
    ULONG           FusedShaderMask;
    ULONG           CurrentOppIdx;
    ULONG           CurrentStackOppIdx;
    LONG            OpenClients;
    ULONG           NextClientId;

    // Persistent Stage 2a MCU runtime state
    CSF_ARENA       McuArena;
    ULONGLONG       As0L0Phys;
    PUCHAR          SharedVa;
    PUCHAR          GlbInput;
    PUCHAR          GlbOutput;
    ULONG           GlbVersion;
    ULONG           GlbFeatures;
    ULONG           GlbGroupNum;
    ULONG           GlbGroupStride;
    PUCHAR          SlotUserInVa[MAX_CSG_SLOTS][MAX_QUEUES_PER_GROUP];
    PUCHAR          SlotUserOutVa[MAX_CSG_SLOTS][MAX_QUEUES_PER_GROUP];
    ULONG           ActiveGroupCount;

    GPU_VM          Vms[MAX_VM_SLOTS];       // index = asNum - 1
    GPU_GROUP       Groups[MAX_CSG_SLOTS];   // index = csgSlot

    MT6899_GPU_INFO      Info;
    MT6899_GPU_DEV_PROPS Props;
} GPU_DEVICE_CONTEXT, *PGPU_DEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(GPU_DEVICE_CONTEXT, GetGpuContext);

//
// IRQL-safe 32 KB ring buffer logger flushed at PASSIVE_LEVEL to \SystemRoot\mt6899gpu.log
//
static KSPIN_LOCK    g_GpuLogLock;
static KMUTEX        g_GpuLogFileMutex;
static BOOLEAN       g_GpuLogInit = FALSE;
static UCHAR         g_GpuLogRing[GPU_LOG_RING_SIZE];
static ULONG         g_GpuLogWr = 0;
static ULONG         g_GpuLogFlushed = 0;
static LARGE_INTEGER g_GpuLogStartTick;
static ULONG         g_GpuLogTickInc = 0;

static VOID GpuLogInit(VOID) {
    if (!g_GpuLogInit) {
        KeInitializeSpinLock(&g_GpuLogLock);
        KeInitializeMutex(&g_GpuLogFileMutex, 0);
        KeQueryTickCount(&g_GpuLogStartTick);
        g_GpuLogTickInc = KeQueryTimeIncrement();
        g_GpuLogWr = 0;
        g_GpuLogFlushed = 0;
        g_GpuLogInit = TRUE;
    }
}

static VOID GpuLogAppendBytes(_In_reads_bytes_(Len) const CHAR *Bytes, _In_ ULONG Len) {
    KIRQL oldIrql;
    KeAcquireSpinLock(&g_GpuLogLock, &oldIrql);
    for (ULONG i = 0; i < Len; i++) {
        g_GpuLogRing[g_GpuLogWr] = (UCHAR)Bytes[i];
        g_GpuLogWr = (g_GpuLogWr + 1UL) % GPU_LOG_RING_SIZE;
        if (g_GpuLogWr == g_GpuLogFlushed) {
            g_GpuLogFlushed = (g_GpuLogFlushed + 1UL) % GPU_LOG_RING_SIZE;
        }
    }
    KeReleaseSpinLock(&g_GpuLogLock, oldIrql);
}

static VOID GpuLog(_In_z_ const CHAR *Fmt, ...) {
    if (!g_GpuLogInit) return;

    CHAR line[GPU_LOG_LINE_MAX];
    LARGE_INTEGER now;
    KeQueryTickCount(&now);
    LONGLONG elapsedMs = ((now.QuadPart - g_GpuLogStartTick.QuadPart) * (LONGLONG)g_GpuLogTickInc) / 10000LL;
    if (elapsedMs < 0) elapsedMs = 0;

    CHAR *p = line;
    size_t rem = sizeof(line) - 3;
    if (NT_SUCCESS(RtlStringCbPrintfExA(p, rem, &p, &rem, 0, "[+%06I64dms I=%u] ", elapsedMs, (ULONG)KeGetCurrentIrql()))) {
        va_list ap;
        va_start(ap, Fmt);
        (VOID)RtlStringCbVPrintfExA(p, rem, &p, &rem, 0, Fmt, ap);
        va_end(ap);
    }
    size_t len = (size_t)(p - line);
    if (len > sizeof(line) - 3) len = sizeof(line) - 3;
    line[len++] = '\r';
    line[len++] = '\n';
    line[len] = '\0';

    GpuLogAppendBytes(line, (ULONG)len);
}

static VOID GpuLogFlushToFile(VOID) {
    if (!g_GpuLogInit || KeGetCurrentIrql() != PASSIVE_LEVEL) return;

    KeWaitForSingleObject(&g_GpuLogFileMutex, Executive, KernelMode, FALSE, NULL);

    UNICODE_STRING path;
    RtlInitUnicodeString(&path, L"\\SystemRoot\\mt6899gpu.log");
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    IO_STATUS_BLOCK iosb;
    HANDLE hFile = NULL;
    NTSTATUS st = ZwCreateFile(
        &hFile,
        FILE_APPEND_DATA | SYNCHRONIZE,
        &oa,
        &iosb,
        NULL,
        FILE_ATTRIBUTE_NORMAL,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        FILE_OPEN_IF,
        FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
        NULL,
        0
    );
    if (!NT_SUCCESS(st) || !hFile) {
        KeReleaseMutex(&g_GpuLogFileMutex, FALSE);
        return;
    }

    UCHAR chunk[2048];
    ULONG totalCopied = 0;
    BOOLEAN more = TRUE;
    while (more) {
        KIRQL oldIrql;
        ULONG n = 0;
        KeAcquireSpinLock(&g_GpuLogLock, &oldIrql);
        while (g_GpuLogFlushed != g_GpuLogWr && n < sizeof(chunk)) {
            chunk[n++] = g_GpuLogRing[g_GpuLogFlushed];
            g_GpuLogFlushed = (g_GpuLogFlushed + 1UL) % GPU_LOG_RING_SIZE;
        }
        more = (g_GpuLogFlushed != g_GpuLogWr);
        KeReleaseSpinLock(&g_GpuLogLock, oldIrql);

        if (n == 0) break;
        LARGE_INTEGER byteOffset;
        byteOffset.QuadPart = -1;
        st = ZwWriteFile(hFile, NULL, NULL, NULL, &iosb, chunk, n, &byteOffset, NULL);
        if (!NT_SUCCESS(st)) break;
        totalCopied += n;
        if (totalCopied >= GPU_LOG_RING_SIZE * 2UL) break;
    }

    ZwClose(hFile);
    KeReleaseMutex(&g_GpuLogFileMutex, FALSE);
}

//
// Low-level MMIO & delay helpers
//
static __forceinline VOID GpuDmaBarrier(VOID) {
    __asm__ __volatile__("dsb sy" ::: "memory");
}

static __forceinline ULONG GpuGetDcacheLineSize(VOID) {
    ULONGLONG ctr = 0;
    __asm__ __volatile__("mrs %0, ctr_el0" : "=r"(ctr));
    ULONG dminline = (ULONG)((ctr >> 16) & 0xFULL);
    ULONG line = 4UL << dminline;
    return (line >= 16UL && line <= 256UL) ? line : 64UL;
}

static VOID GpuCacheSyncKernelRange(_In_ PVOID KernelVa, _In_ ULONGLONG Size, _In_ ULONG SyncType) {
    if (!KernelVa || Size == 0ULL) return;
    ULONG line = GpuGetDcacheLineSize();
    ULONG_PTR start = ((ULONG_PTR)KernelVa) & ~((ULONG_PTR)line - 1ULL);
    ULONG_PTR end = ((ULONG_PTR)KernelVa + (ULONG_PTR)Size + (ULONG_PTR)line - 1ULL) & ~((ULONG_PTR)line - 1ULL);
    if (SyncType == MT6899_BO_SYNC_FLUSH) {
        for (ULONG_PTR p = start; p < end; p += line) {
            __asm__ __volatile__("dc cvac, %0" :: "r"(p) : "memory");
        }
    } else {
        for (ULONG_PTR p = start; p < end; p += line) {
            __asm__ __volatile__("dc civac, %0" :: "r"(p) : "memory");
        }
    }
    __asm__ __volatile__("dsb sy" ::: "memory");
}

static NTSTATUS GpuEnsureBoKernelVaLocked(_Inout_ PGPU_BO Bo) {
    if (Bo->KernelVa) return STATUS_SUCCESS;
    if (!Bo->Mdl) return STATUS_INVALID_HANDLE;
    MEMORY_CACHING_TYPE cacheType = ((Bo->Flags & MT6899_BO_FLAG_CACHED) != 0UL) ? MmCached : MmWriteCombined;
    PVOID kva = MmMapLockedPagesSpecifyCache(Bo->Mdl, KernelMode, cacheType, NULL, FALSE, NormalPagePriority);
    if (!kva) return STATUS_INSUFFICIENT_RESOURCES;
    Bo->KernelVa = kva;
    return STATUS_SUCCESS;
}

static __forceinline ULONG RegRead32(_In_ PUCHAR Base, _In_ ULONG Offset) {
    return READ_REGISTER_ULONG((volatile ULONG *)(Base + Offset));
}

static __forceinline VOID RegWrite32(_In_ PUCHAR Base, _In_ ULONG Offset, _In_ ULONG Val) {
    WRITE_REGISTER_ULONG((volatile ULONG *)(Base + Offset), Val);
}

static __forceinline ULONGLONG RegRead64(_In_ PUCHAR Base, _In_ ULONG Offset) {
    ULONG lo = RegRead32(Base, Offset);
    ULONG hi = RegRead32(Base, Offset + 4UL);
    return (ULONGLONG)lo | ((ULONGLONG)hi << 32);
}

static __forceinline VOID RegWrite64(_In_ PUCHAR Base, _In_ ULONG Offset, _In_ ULONGLONG Val) {
    RegWrite32(Base, Offset, (ULONG)(Val & 0xFFFFFFFFULL));
    RegWrite32(Base, Offset + 4UL, (ULONG)(Val >> 32));
}

static __forceinline VOID RingDoorbell(_In_ PUCHAR Mali, _In_ ULONG DbIdx) {
    GpuDmaBarrier();
    RegWrite32(Mali, MALI_DOORBELL(DbIdx), 1UL);
}

static VOID GpuDelayMs(_In_ ULONG Ms) {
    if (KeGetCurrentIrql() <= APC_LEVEL) {
        LARGE_INTEGER interval;
        interval.QuadPart = -(LONGLONG)Ms * 10000LL;
        KeDelayExecutionThread(KernelMode, FALSE, &interval);
    } else {
        KeStallExecutionProcessor(Ms * 1000UL);
    }
}

static VOID GpuWaitTimerCb(_In_ PEX_TIMER Timer, _In_opt_ PVOID Context) {
    UNREFERENCED_PARAMETER(Timer);
    if (Context) {
        KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    }
}

static ULONG GpuCheckGroupFencesLocked(
    _In_ PGPU_GROUP Grp,
    _In_ ULONG TouchedMask,
    _In_reads_(MAX_QUEUES_PER_GROUP) CONST ULONGLONG *TargetFence
) {
    ULONG doneMask = 0UL;
    GpuDmaBarrier();
    for (ULONG qi = 0; qi < Grp->QueueCount; qi++) {
        if ((TouchedMask & (1UL << qi)) != 0UL) {
            volatile ULONGLONG *fp = (volatile ULONGLONG *)(Grp->Queues[qi].RingFenceVa + CSI_RING_BYTES);
            if (*fp >= TargetFence[qi]) {
                doneMask |= (1UL << qi);
            }
        }
    }
    return doneMask;
}

static VOID GpuLogGroupTimeoutLocked(
    _In_ PGPU_DEVICE_CONTEXT Ctx,
    _In_ PGPU_GROUP Grp,
    _In_ CONST CHAR *Tag,
    _In_ ULONG EntryCount,
    _In_ ULONG TouchedMask,
    _In_ ULONG DoneMask,
    _In_reads_(MAX_QUEUES_PER_GROUP) CONST ULONGLONG *TargetFence,
    _In_ ULONG AsFaultStatus,
    _In_ ULONGLONG AsFaultAddr
) {
    Grp->StateFlags |= 1UL;
    Grp->FatalQueues |= (TouchedMask & ~DoneMask);
    ULONG suReq = *(volatile ULONG *)(Grp->CsgIn + 0x00UL);
    ULONG suAckBefore = *(volatile ULONG *)(Grp->CsgOut + 0x00UL);
    ULONG newSuReq = (suReq & ~CSG_REQ_STATUS_UPDATE_BIT) | ((~suAckBefore) & CSG_REQ_STATUS_UPDATE_BIT);
    *(volatile ULONG *)(Grp->CsgIn + 0x00UL) = newSuReq;
    ULONG gdbBit = 1UL << Grp->CsgSlot;
    ULONG gdbAck = *(volatile ULONG *)(Ctx->GlbOutput + GLB_DB_ACK);
    ULONG gdbReq = *(volatile ULONG *)(Ctx->GlbInput + GLB_DB_REQ);
    *(volatile ULONG *)(Ctx->GlbInput + GLB_DB_REQ) = (gdbReq & ~gdbBit) | ((~gdbAck) & gdbBit);
    RingDoorbell(Ctx->MaliBase, 0);
    for (ULONG su = 0; su < 30; su++) {
        GpuDmaBarrier();
        if (((*(volatile ULONG *)(Grp->CsgOut + 0x00UL) ^ newSuReq) & CSG_REQ_STATUS_UPDATE_BIT) == 0UL) break;
        GpuDelayMs(1);
    }
    PUCHAR m = Ctx->MaliBase;
    volatile ULONG *cg = (volatile ULONG *)Grp->CsgOut;
    GpuLog("ERROR: %s timeout slot=%u entries=%u touched=0x%X done=0x%X fault=0x%08X@0x%I64X csg=%08X %08X %08X %08X",
        Tag, Grp->CsgSlot, EntryCount, TouchedMask, DoneMask, AsFaultStatus, AsFaultAddr,
        cg[0], cg[1], cg[2], cg[3]);
    GpuLog("  HW: SHDR=0x%I64X TILR=0x%I64X L2R=0x%I64X GPUIRQ=0x%08X JOBIRQ=0x%08X MMUIRQ=0x%08X GPUFLT=0x%08X@0x%I64X GLBACK=0x%08X",
        RegRead64(m, MALI_SHADER_READY_LO), RegRead64(m, MALI_TILER_READY_LO), RegRead64(m, MALI_L2_READY_LO),
        RegRead32(m, MALI_GPU_IRQ_RAWSTAT), RegRead32(m, MALI_JOB_IRQ_RAWSTAT), RegRead32(m, MALI_MMU_IRQ_RAWSTAT),
        RegRead32(m, MALI_GPU_FAULTSTATUS), RegRead64(m, MALI_GPU_FAULTADDRESS_LO),
        *(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK));
    for (ULONG qi = 0; qi < Grp->QueueCount; qi++) {
        if ((TouchedMask & (1UL << qi)) != 0UL) {
            PGPU_QUEUE q = &Grp->Queues[qi];
            volatile ULONG *co = (volatile ULONG *)q->CsiOut;
            ULONGLONG gotF = *(volatile ULONGLONG *)(q->RingFenceVa + CSI_RING_BYTES);
            ULONGLONG ext = *(volatile ULONGLONG *)(q->CsUserOut + 0x00UL);
            GpuLog("  Q%u: target=%I64u got=%I64u ins=%I64u ext=%I64u",
                qi, TargetFence[qi], gotF, q->RingInsert, ext);
            GpuLog("  Q%u CsiOut[0..7]:   %08X %08X %08X %08X %08X %08X %08X %08X",
                qi, co[0], co[1], co[2], co[3], co[4], co[5], co[6], co[7]);
            GpuLog("  Q%u CsiOut[8..15]:  %08X %08X %08X %08X %08X %08X %08X %08X",
                qi, co[8], co[9], co[10], co[11], co[12], co[13], co[14], co[15]);
        }
    }
    GpuLogFlushToFile();
}

static NTSTATUS GpuWaitGroupFences(
    _In_ PGPU_DEVICE_CONTEXT Ctx,
    _In_ PGPU_CLIENT_CONTEXT Cli,
    _In_ ULONG GroupHandle,
    _In_ ULONG TouchedMask,
    _In_reads_(MAX_QUEUES_PER_GROUP) CONST ULONGLONG *TargetFence,
    _In_ ULONG TimeoutMs,
    _In_ CONST CHAR *Tag,
    _In_ ULONG EntryCount,
    _Out_ PULONG OutCompleted,
    _Out_ PULONG OutAsFaultStatus,
    _Out_ PULONGLONG OutAsFaultAddr,
    _Out_ PULONGLONG OutElapsedUs,
    _In_ ULONG SingleQueueIdx,
    _Out_opt_ PULONGLONG OutSingleFenceVal,
    _Out_opt_ PULONGLONG OutSingleCsExtract
) {
    *OutCompleted = 0UL;
    *OutAsFaultStatus = 0UL;
    *OutAsFaultAddr = 0ULL;
    *OutElapsedUs = 0ULL;
    if (OutSingleFenceVal) *OutSingleFenceVal = 0ULL;
    if (OutSingleCsExtract) *OutSingleCsExtract = 0ULL;

    if (GroupHandle < 1UL || GroupHandle > MAX_CSG_SLOTS) {
        return STATUS_INVALID_PARAMETER;
    }

    LARGE_INTEGER freq;
    LARGE_INTEGER t0 = KeQueryPerformanceCounter(&freq);

    WdfWaitLockAcquire(Ctx->RuntimeLock, NULL);
    PGPU_GROUP grp = &Ctx->Groups[GroupHandle - 1UL];
    if (!grp->InUse || grp->Owner != Cli || !Ctx->McuRunning) {
        WdfWaitLockRelease(Ctx->RuntimeLock);
        return STATUS_INVALID_HANDLE;
    }

    ULONG validMask = (grp->QueueCount >= 32UL) ? 0xFFFFFFFFUL : ((1UL << grp->QueueCount) - 1UL);
    ULONG waitMask = TouchedMask & validMask;
    if (waitMask == 0UL) {
        *OutCompleted = 1UL;
        WdfWaitLockRelease(Ctx->RuntimeLock);
        return STATUS_SUCCESS;
    }

    ULONG doneMask = GpuCheckGroupFencesLocked(grp, waitMask, TargetFence);
    if (doneMask != waitMask && TimeoutMs == 0UL) {
        WdfWaitLockRelease(Ctx->RuntimeLock);
        return STATUS_SUCCESS;
    }

    if (doneMask != waitMask) {
        for (ULONG sp = 0; sp < 20UL; sp++) {
            KeStallExecutionProcessor(1);
            doneMask = GpuCheckGroupFencesLocked(grp, waitMask, TargetFence);
            if (doneMask == waitMask) break;
        }
    }

    KEVENT ev;
    PEX_TIMER tmr = NULL;
    if (doneMask != waitMask) {
        KeInitializeEvent(&ev, SynchronizationEvent, FALSE);
        tmr = ExAllocateTimer(GpuWaitTimerCb, &ev, EX_TIMER_HIGH_RESOLUTION);
        ULONGLONG timeoutTicks = (freq.QuadPart > 0)
            ? (((ULONGLONG)TimeoutMs * (ULONGLONG)freq.QuadPart) / 1000ULL)
            : ((ULONGLONG)TimeoutMs * 10000ULL);

        for (;;) {
            WdfWaitLockRelease(Ctx->RuntimeLock);
            KeClearEvent(&ev);
            if (tmr) {
                ExSetTimer(tmr, -2500LL, 0, NULL);
                KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
            } else {
                GpuDelayMs(1);
            }

            WdfWaitLockAcquire(Ctx->RuntimeLock, NULL);
            grp = &Ctx->Groups[GroupHandle - 1UL];
            if (!grp->InUse || grp->Owner != Cli || !Ctx->McuRunning) {
                WdfWaitLockRelease(Ctx->RuntimeLock);
                if (tmr) ExDeleteTimer(tmr, TRUE, TRUE, NULL);
                return STATUS_INVALID_HANDLE;
            }
            doneMask = GpuCheckGroupFencesLocked(grp, waitMask, TargetFence);
            if (doneMask == waitMask) break;

            LARGE_INTEGER now = KeQueryPerformanceCounter(NULL);
            if ((ULONGLONG)(now.QuadPart - t0.QuadPart) >= timeoutTicks) break;
        }
    }

    LARGE_INTEGER t1 = KeQueryPerformanceCounter(NULL);
    ULONGLONG elapsedUs = (freq.QuadPart > 0)
        ? (ULONGLONG)(((t1.QuadPart - t0.QuadPart) * 1000000LL) / freq.QuadPart)
        : 0ULL;

    GpuDmaBarrier();
    ULONG asBase = MALI_AS_BASE(grp->VmId);
    ULONG faultStatus = RegRead32(Ctx->MaliBase, asBase + MALI_AS_FAULTSTATUS);
    ULONGLONG faultAddr = RegRead64(Ctx->MaliBase, asBase + MALI_AS_FAULTADDRESS);
    *OutElapsedUs = elapsedUs;
    *OutAsFaultStatus = faultStatus;
    *OutAsFaultAddr = faultAddr;
    if (SingleQueueIdx < grp->QueueCount) {
        PGPU_QUEUE sq = &grp->Queues[SingleQueueIdx];
        if (OutSingleFenceVal) *OutSingleFenceVal = *(volatile ULONGLONG *)(sq->RingFenceVa + CSI_RING_BYTES);
        if (OutSingleCsExtract) *OutSingleCsExtract = *(volatile ULONGLONG *)(sq->CsUserOut + 0x00UL);
    }

    NTSTATUS resultSt;
    if (doneMask != waitMask) {
        *OutCompleted = 0UL;
        GpuLogGroupTimeoutLocked(Ctx, grp, Tag, EntryCount, waitMask, doneMask, TargetFence, faultStatus, faultAddr);
        resultSt = STATUS_IO_TIMEOUT;
    } else {
        *OutCompleted = 1UL;
        if (faultStatus != 0UL) {
            grp->StateFlags |= 2UL;
            grp->FatalQueues |= waitMask;
        }
        resultSt = STATUS_SUCCESS;
    }

    WdfWaitLockRelease(Ctx->RuntimeLock);
    if (tmr) {
        ExDeleteTimer(tmr, TRUE, TRUE, NULL);
    }
    return resultSt;
}

static PUCHAR MapPhys(_In_ ULONGLONG Phys, _In_ ULONG Size, _In_ ULONG Protect) {
    PHYSICAL_ADDRESS pa;
    pa.QuadPart = (LONGLONG)Phys;
    return (PUCHAR)MmMapIoSpaceEx(pa, Size, Protect);
}

static VOID UnmapAll(_In_ PGPU_DEVICE_CONTEXT Ctx) {
    if (Ctx->MaliBase)      { MmUnmapIoSpace(Ctx->MaliBase, MALI_REG_LEN);             Ctx->MaliBase = NULL; }
    if (Ctx->ShmBase)       { MmUnmapIoSpace(Ctx->ShmBase, GPUEB_SHM_LEN);             Ctx->ShmBase = NULL; }
    if (Ctx->SpmBase)       { MmUnmapIoSpace(Ctx->SpmBase, SPM_BASE_LEN);              Ctx->SpmBase = NULL; }
    if (Ctx->MboxCtrlBase)  { MmUnmapIoSpace(Ctx->MboxCtrlBase, GPUEB_MBOX0_CTRL_LEN); Ctx->MboxCtrlBase = NULL; }
    if (Ctx->GpuebSramBase) { MmUnmapIoSpace(Ctx->GpuebSramBase, GPUEB_SRAM_PAGE_LEN); Ctx->GpuebSramBase = NULL; }
}

//
// GPUEB MBOX0 Pin 1 (IPI_ID_GPUFREQ)
//
static NTSTATUS GpuEbSendFreqIpi(
    _In_ PGPU_DEVICE_CONTEXT Ctx,
    _In_reads_(8) const ULONG TxWords[8],
    _Out_writes_(8) ULONG RxWords[8]
) {
    RtlZeroMemory(RxWords, sizeof(ULONG) * 8UL);
    if (!Ctx->GpuebSramBase || !Ctx->MboxCtrlBase) {
        return STATUS_DEVICE_NOT_READY;
    }

    WdfWaitLockAcquire(Ctx->IpiLock, NULL);

    BOOLEAN idle = FALSE;
    ULONG sendSta = 0;
    for (int i = 0; i < 500; i++) {
        sendSta = RegRead32(Ctx->MboxCtrlBase, OFF_MBOX0_SEND);
        if (sendSta == 0xFFFFFFFFUL || sendSta == 0xDEADFEEDUL) {
            WdfWaitLockRelease(Ctx->IpiLock);
            return STATUS_IO_DEVICE_ERROR;
        }
        if ((sendSta & GPUFREQ_PIN_BIT) == 0) {
            idle = TRUE;
            break;
        }
        GpuDelayMs(1);
    }
    if (!idle) {
        WdfWaitLockRelease(Ctx->IpiLock);
        return STATUS_DEVICE_BUSY;
    }

    ULONG recvSta = RegRead32(Ctx->MboxCtrlBase, OFF_MBOX0_RECV);
    if ((recvSta & GPUFREQ_PIN_BIT) != 0 && recvSta != 0xFFFFFFFFUL) {
        RegWrite32(Ctx->MboxCtrlBase, OFF_MBOX0_CLR, GPUFREQ_PIN_BIT);
        GpuDmaBarrier();
    }

    for (ULONG i = 0; i < 8UL; i++) {
        RegWrite32(Ctx->GpuebSramBase, OFF_MBOX0_SEND_PIN1 + (i * 4UL), TxWords[i]);
    }
    GpuDmaBarrier();
    RegWrite32(Ctx->MboxCtrlBase, OFF_MBOX0_SET, GPUFREQ_PIN_BIT);

    BOOLEAN got = FALSE;
    for (int i = 0; i < 1000; i++) {
        recvSta = RegRead32(Ctx->MboxCtrlBase, OFF_MBOX0_RECV);
        if (recvSta == 0xFFFFFFFFUL) {
            WdfWaitLockRelease(Ctx->IpiLock);
            return STATUS_IO_DEVICE_ERROR;
        }
        if ((recvSta & GPUFREQ_PIN_BIT) != 0) {
            got = TRUE;
            break;
        }
        GpuDelayMs(1);
    }

    if (!got) {
        GpuLog("ERROR: IPI RX timeout cmd=%u (send=0x%08X recv=0x%08X)",
            TxWords[1],
            RegRead32(Ctx->MboxCtrlBase, OFF_MBOX0_SEND),
            RegRead32(Ctx->MboxCtrlBase, OFF_MBOX0_RECV));
        WdfWaitLockRelease(Ctx->IpiLock);
        return STATUS_IO_TIMEOUT;
    }

    for (ULONG i = 0; i < 8UL; i++) {
        RxWords[i] = RegRead32(Ctx->GpuebSramBase, OFF_MBOX0_RECV_PIN1 + (i * 4UL));
    }
    GpuDmaBarrier();
    RegWrite32(Ctx->MboxCtrlBase, OFF_MBOX0_CLR, GPUFREQ_PIN_BIT);

    WdfWaitLockRelease(Ctx->IpiLock);
    return STATUS_SUCCESS;
}

static NTSTATUS GpuEbPowerControl(_In_ PGPU_DEVICE_CONTEXT Ctx, _In_ BOOLEAN Enable, _Out_ PLONG OutReply) {
    *OutReply = -1;
    if (!Ctx->GpuebReady) return STATUS_DEVICE_NOT_READY;
    ULONG tx[8] = { Ctx->GpuebMagic, GPUFREQ_CMD_POWER_CTRL, 0, 0, Enable ? 1UL : 0UL, 0, 0, 0 };
    ULONG rx[8];
    NTSTATUS st = GpuEbSendFreqIpi(Ctx, tx, rx);
    if (!NT_SUCCESS(st)) {
        GpuLog("CMD_POWER_CONTROL(%u) transport fail 0x%08X", Enable ? 1 : 0, st);
        return st;
    }
    *OutReply = (LONG)rx[0];
    if (Ctx->SpmBase) Ctx->Info.Mfg0PwrConAfter = RegRead32(Ctx->SpmBase, OFF_MFG0_PWR_CON);
    GpuLog("CMD_POWER_CONTROL(%u) reply=%ld MFG0_PWR_CON=0x%08X",
        Enable ? 1 : 0, *OutReply, Ctx->Info.Mfg0PwrConAfter);
    return STATUS_SUCCESS;
}

static NTSTATUS GpuEbDualCommitOpp(_In_ PGPU_DEVICE_CONTEXT Ctx, _In_ ULONG GpuOppIdx, _In_ ULONG StackOppIdx, _Out_ PLONG OutReply) {
    *OutReply = -1;
    if (!Ctx->GpuebReady) return STATUS_DEVICE_NOT_READY;
    if (GpuOppIdx > 40UL) GpuOppIdx = 40UL;
    if (StackOppIdx > 40UL) StackOppIdx = 40UL;
    // Verified from gpufreq_dual_commit in mtk_gpufreq_wrapper.ko: cmd=9, d[4]=topOpp, d[5]=stackOpp
    ULONG tx[8] = { Ctx->GpuebMagic, GPUFREQ_CMD_DUAL_COMMIT, 0, 0, GpuOppIdx, StackOppIdx, 0, 0 };
    ULONG rx[8];
    NTSTATUS st = GpuEbSendFreqIpi(Ctx, tx, rx);
    if (!NT_SUCCESS(st)) {
        GpuLog("CMD_DUAL_COMMIT(%u,%u) transport fail 0x%08X", GpuOppIdx, StackOppIdx, st);
        return st;
    }
    *OutReply = (LONG)rx[0];
    GpuLog("CMD_DUAL_COMMIT(%u,%u) reply=%ld rx=%08X %08X %08X %08X",
        GpuOppIdx, StackOppIdx, *OutReply, rx[0], rx[1], rx[2], rx[3]);
    if (*OutReply >= 0) {
        Ctx->CurrentOppIdx = GpuOppIdx;
        Ctx->CurrentStackOppIdx = StackOppIdx;
        Ctx->Props.CurrentOppIdx = GpuOppIdx;
    }
    return STATUS_SUCCESS;
}

static VOID GpuDumpShmDiagnostics(_In_ PGPU_DEVICE_CONTEXT Ctx) {
    if (!Ctx->ShmBase) return;
    volatile ULONG *shm = (volatile ULONG *)Ctx->ShmBase;
    ULONG pwrCtrlSupp = shm[OFF_SHM_PWR_CTRL_SUPP / 4UL];
    ULONG shaderMask = shm[OFF_SHM_SHADER_PRESENT / 4UL];
    Ctx->Info.ShmPwrCtrlSupport = pwrCtrlSupp;
    Ctx->FusedShaderMask = (shaderMask != 0UL && shaderMask != 0xFFFFFFFFUL) ? shaderMask : 0x00150055UL;
    GpuLog("SHM: [0]=%08X pwrCtrlSupp=%u shaderMask=0x%08X", shm[0], pwrCtrlSupp, Ctx->FusedShaderMask);
}

static VOID GpuPopulateProps(_In_ PGPU_DEVICE_CONTEXT Ctx) {
    if (!Ctx->PoweredOn || !Ctx->MaliBase) return;
    PUCHAR m = Ctx->MaliBase;
    ULONG gpuId = RegRead32(m, MALI_GPU_ID);
    ULONG l2Feat = RegRead32(m, MALI_L2_FEATURES);
    ULONG coreFeat = RegRead32(m, MALI_CORE_FEATURES);
    ULONG tilerFeat = RegRead32(m, MALI_TILER_FEATURES);
    ULONG memFeat = RegRead32(m, MALI_MEM_FEATURES);
    ULONG mmuFeat = RegRead32(m, MALI_MMU_FEATURES);
    ULONG asPresent = RegRead32(m, MALI_AS_PRESENT);
    ULONG csfId = RegRead32(m, MALI_CSF_ID);
    ULONG maxThr = RegRead32(m, MALI_THREAD_MAX_THREADS);
    ULONG maxWg = RegRead32(m, MALI_THREAD_MAX_WORKGROUP_SIZE);
    ULONG maxBar = RegRead32(m, MALI_THREAD_MAX_BARRIER_SIZE);
    ULONG thrFeat = RegRead32(m, MALI_THREAD_FEATURES);
    ULONG cohFeat = RegRead32(m, MALI_COHERENCY_FEATURES);
    ULONGLONG gpuFeat = RegRead64(m, MALI_GPU_FEATURES_LO);
    ULONGLONG shaderPres = RegRead64(m, MALI_SHADER_PRESENT_LO) & (ULONGLONG)Ctx->FusedShaderMask;
    ULONGLONG tilerPres = RegRead64(m, MALI_TILER_PRESENT_LO);
    ULONGLONG l2Pres = RegRead64(m, MALI_L2_PRESENT_LO);

    Ctx->Info.GpuId            = gpuId;
    Ctx->Info.L2Features       = l2Feat;
    Ctx->Info.TilerFeatures    = tilerFeat;
    Ctx->Info.MemFeatures      = memFeat;
    Ctx->Info.MmuFeatures      = mmuFeat;
    Ctx->Info.AsPresent        = asPresent;
    Ctx->Info.ThreadMaxThreads = maxThr;
    Ctx->Info.ShaderPresent    = shaderPres;
    Ctx->Info.TilerPresent     = tilerPres;
    Ctx->Info.L2Present        = l2Pres;
    Ctx->Info.L2Ready          = RegRead64(m, MALI_L2_READY_LO);
    Ctx->Info.McuControl       = RegRead32(m, MALI_MCU_CONTROL);
    Ctx->Info.McuStatus        = RegRead32(m, MALI_MCU_STATUS);
    Ctx->Info.GpuIrqRawstat    = RegRead32(m, MALI_GPU_IRQ_RAWSTAT);
    if (gpuId != 0UL && gpuId != 0xFFFFFFFFUL && gpuId != 0xDEADFEEDUL) {
        Ctx->Info.Flags |= MT6899_GPU_FLAG_GPU_ID_OK;
    }

    PMT6899_GPU_DEV_PROPS p = &Ctx->Props;
    p->StructSize             = sizeof(*p);
    p->GpuId                  = gpuId;
    p->GpuRev                 = gpuId & 0xFFFUL;
    p->CsfId                  = csfId;
    p->L2Features             = l2Feat;
    p->CoreFeatures           = coreFeat;
    p->TilerFeatures          = tilerFeat;
    p->MemFeatures            = memFeat;
    p->MmuFeatures            = mmuFeat;
    p->ThreadFeatures         = thrFeat;
    p->MaxThreads             = maxThr;
    p->ThreadMaxWorkgroupSize = maxWg;
    p->ThreadMaxBarrierSize   = maxBar;
    p->CoherencyFeatures      = cohFeat;
    p->SelectedCoherency      = MALI_COHERENCY_NONE;
    for (ULONG i = 0; i < 4UL; i++) {
        p->TextureFeatures[i] = RegRead32(m, MALI_TEXTURE_FEATURES_0 + (i * 4UL));
    }
    p->AsPresent              = asPresent;
    p->ShaderPresent          = shaderPres;
    p->L2Present              = l2Pres;
    p->TilerPresent           = tilerPres;
    p->GpuFeatures            = gpuFeat;
    p->CsgSlotCount           = MAX_CSG_SLOTS;
    p->CsSlotCount            = 8UL;
    p->CsRegCount             = ((gpuId >> 28) >= 0xCUL) ? 128UL : 96UL;
    p->ScoreboardSlotCount    = ((gpuId >> 28) >= 0xBUL) ? 16UL : 8UL;
    p->UnpreservedCsRegCount  = 4UL;
    p->CurrentOppIdx          = Ctx->CurrentOppIdx;
    p->MmuPageSizeBitmap      = 0x1000ULL;
    p->TimestampFreqHz        = 13000000ULL; // PLATFORM_AGT_FREQUENCY_KHZ=13000

    GpuLog("PROPS ID=0x%08X CSF=0x%08X MMUF=0x%08X L2F=0x%08X COHF=0x%08X SHADER=0x%I64X MAXTHR=%u WG=%u",
        gpuId, csfId, mmuFeat, l2Feat, cohFeat, shaderPres, maxThr, maxWg);
}

//
// Contiguous arena & ARMv8 48-bit 4-level LPAE MMU helpers
//
static NTSTATUS ArenaAllocPages(
    _Inout_ PCSF_ARENA Arena,
    _In_ ULONG NumPages,
    _Out_ PUCHAR *OutVa,
    _Out_ PULONGLONG OutPhys
) {
    *OutVa = NULL;
    *OutPhys = 0;
    if (NumPages == 0 || NumPages > (Arena->TotalPages - Arena->UsedPages)) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    ULONG startIdx = Arena->UsedPages;
    Arena->UsedPages += NumPages;
    ULONG off = startIdx * 0x1000UL;
    *OutVa = Arena->BaseVa + off;
    *OutPhys = Arena->BasePhys + (ULONGLONG)off;
    return STATUS_SUCCESS;
}

static NTSTATUS LpaeMapPage(
    _Inout_ PCSF_ARENA Arena,
    _In_ ULONGLONG L0Phys,
    _In_ ULONGLONG GpuVa,
    _In_ ULONGLONG PhysAddr,
    _In_ ULONGLONG PteAttr
) {
    if (L0Phys < Arena->BasePhys || (L0Phys - Arena->BasePhys) >= Arena->Size) {
        return STATUS_INVALID_PARAMETER;
    }
    ULONG idx[4];
    idx[0] = (ULONG)((GpuVa >> 39) & 0x1FFULL);
    idx[1] = (ULONG)((GpuVa >> 30) & 0x1FFULL);
    idx[2] = (ULONG)((GpuVa >> 21) & 0x1FFULL);
    idx[3] = (ULONG)((GpuVa >> 12) & 0x1FFULL);

    ULONGLONG tblPhys = L0Phys;
    for (ULONG level = 0; level < 3; level++) {
        volatile ULONGLONG *tblVa = (volatile ULONGLONG *)(Arena->BaseVa + (tblPhys - Arena->BasePhys));
        ULONGLONG entry = tblVa[idx[level]];
        if ((entry & 0x3ULL) != 0x3ULL) {
            PUCHAR childVa = NULL;
            ULONGLONG childPhys = 0;
            NTSTATUS st = ArenaAllocPages(Arena, 1, &childVa, &childPhys);
            if (!NT_SUCCESS(st)) return st;
            RtlZeroMemory(childVa, 0x1000UL);
            entry = (childPhys & 0x0000FFFFFFFFF000ULL) | MALI_PTE_TABLE;
            tblVa[idx[level]] = entry;
        }
        tblPhys = entry & 0x0000FFFFFFFFF000ULL;
        if (tblPhys < Arena->BasePhys || (tblPhys - Arena->BasePhys) >= Arena->Size) {
            return STATUS_INTERNAL_ERROR;
        }
    }

    volatile ULONGLONG *l3Va = (volatile ULONGLONG *)(Arena->BaseVa + (tblPhys - Arena->BasePhys));
    l3Va[idx[3]] = (PhysAddr & 0x0000FFFFFFFFF000ULL) | PteAttr;
    return STATUS_SUCCESS;
}

static VOID LpaeUnmapPage(_In_ PCSF_ARENA Arena, _In_ ULONGLONG L0Phys, _In_ ULONGLONG GpuVa) {
    if (L0Phys < Arena->BasePhys || (L0Phys - Arena->BasePhys) >= Arena->Size) return;
    ULONG idx[4];
    idx[0] = (ULONG)((GpuVa >> 39) & 0x1FFULL);
    idx[1] = (ULONG)((GpuVa >> 30) & 0x1FFULL);
    idx[2] = (ULONG)((GpuVa >> 21) & 0x1FFULL);
    idx[3] = (ULONG)((GpuVa >> 12) & 0x1FFULL);

    ULONGLONG tblPhys = L0Phys;
    for (ULONG level = 0; level < 3; level++) {
        volatile ULONGLONG *tblVa = (volatile ULONGLONG *)(Arena->BaseVa + (tblPhys - Arena->BasePhys));
        ULONGLONG entry = tblVa[idx[level]];
        if ((entry & 0x3ULL) != 0x3ULL) return;
        tblPhys = entry & 0x0000FFFFFFFFF000ULL;
        if (tblPhys < Arena->BasePhys || (tblPhys - Arena->BasePhys) >= Arena->Size) return;
    }

    volatile ULONGLONG *l3Va = (volatile ULONGLONG *)(Arena->BaseVa + (tblPhys - Arena->BasePhys));
    l3Va[idx[3]] = 0ULL;
}

static ULONGLONG FwFlagsToPteAttr(_In_ ULONG Flags) {
    ULONGLONG attr = MALI_PTE_LEAF_BASE;
    if ((Flags & 0x2UL) != 0) attr |= MALI_PTE_AP_RW;
    else if ((Flags & 0x1UL) != 0) attr |= MALI_PTE_AP_RO;
    if ((Flags & 0x4UL) == 0) attr |= MALI_PTE_UXN;
    if (((Flags >> 3) & 3UL) != 1UL) attr |= MALI_PTE_ATTR_IDX5;
    return attr;
}

static ULONGLONG VmFlagsToPteAttr(_In_ ULONG Flags) {
    ULONGLONG attr = MALI_PTE_LEAF_BASE | MALI_PTE_SH_IS;
    attr |= ((Flags & MT6899_VM_FLAG_READONLY) != 0) ? MALI_PTE_AP_RO : MALI_PTE_AP_RW;
    if ((Flags & MT6899_VM_FLAG_NOEXEC) != 0) attr |= MALI_PTE_UXN;
    if ((Flags & MT6899_VM_FLAG_UNCACHED) != 0) attr |= MALI_PTE_ATTR_IDX5;
    return attr;
}

static NTSTATUS MaliWaitAsIdle(_In_ PUCHAR Mali, _In_ ULONG AsNum, _In_ ULONG TimeoutMs) {
    ULONG base = MALI_AS_BASE(AsNum);
    for (ULONG i = 0; i < TimeoutMs; i++) {
        if ((RegRead32(Mali, base + MALI_AS_STATUS) & 1UL) == 0) return STATUS_SUCCESS;
        GpuDelayMs(1);
    }
    return STATUS_IO_TIMEOUT;
}

static NTSTATUS MaliConfigureAs(_In_ PUCHAR Mali, _In_ ULONG AsNum, _In_ ULONGLONG L0Phys) {
    ULONG base = MALI_AS_BASE(AsNum);
    RegWrite64(Mali, base + MALI_AS_TRANSCFG, MALI_AS_TRANSCFG_VAL);
    RegWrite64(Mali, base + MALI_AS_TRANSTAB, L0Phys & 0x0000FFFFFFFFF000ULL);
    RegWrite64(Mali, base + MALI_AS_MEMATTR, MALI_AS_MEMATTR_VAL);
    GpuDmaBarrier();
    NTSTATUS st = MaliWaitAsIdle(Mali, AsNum, 100);
    if (!NT_SUCCESS(st)) return st;
    RegWrite32(Mali, base + MALI_AS_COMMAND, MALI_AS_CMD_UPDATE);
    GpuDmaBarrier();
    return MaliWaitAsIdle(Mali, AsNum, 100);
}

static VOID MaliFlushAsTlb(_In_ PUCHAR Mali, _In_ ULONG AsNum) {
    ULONG base = MALI_AS_BASE(AsNum);
    GpuDmaBarrier();
    (VOID)MaliWaitAsIdle(Mali, AsNum, 50);
    RegWrite64(Mali, base + MALI_AS_LOCKADDR, MALI_AS_LOCK_ALL_48BIT);
    GpuDmaBarrier();
    RegWrite32(Mali, base + MALI_AS_COMMAND, MALI_AS_CMD_FLUSH_PT);
    GpuDmaBarrier();
    (VOID)MaliWaitAsIdle(Mali, AsNum, 50);
}

static VOID MaliDisableAs(_In_ PUCHAR Mali, _In_ ULONG AsNum) {
    ULONG base = MALI_AS_BASE(AsNum);
    RegWrite64(Mali, base + MALI_AS_TRANSTAB, 0ULL);
    RegWrite64(Mali, base + MALI_AS_TRANSCFG, 0ULL);
    GpuDmaBarrier();
    RegWrite32(Mali, base + MALI_AS_COMMAND, MALI_AS_CMD_UPDATE);
    GpuDmaBarrier();
    (VOID)MaliWaitAsIdle(Mali, AsNum, 50);
}

static NTSTATUS GpuReadFirmwareFile(_Outptr_result_bytebuffer_(*OutSize) PUCHAR *OutBuf, _Out_ PULONG OutSize) {
    *OutBuf = NULL;
    *OutSize = 0;

    UNICODE_STRING path;
    RtlInitUnicodeString(&path, L"\\SystemRoot\\System32\\drivers\\mali_csffw.bin");
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    HANDLE hFile = NULL;
    IO_STATUS_BLOCK iosb;
    NTSTATUS st = ZwCreateFile(&hFile, GENERIC_READ | SYNCHRONIZE, &oa, &iosb, NULL,
        FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_OPEN,
        FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
    if (!NT_SUCCESS(st)) return st;

    FILE_STANDARD_INFORMATION fsi;
    RtlZeroMemory(&fsi, sizeof(fsi));
    st = ZwQueryInformationFile(hFile, &iosb, &fsi, sizeof(fsi), FileStandardInformation);
    if (!NT_SUCCESS(st) || fsi.EndOfFile.QuadPart <= 0x14 || fsi.EndOfFile.QuadPart > (LONGLONG)CSF_FW_MAX_SIZE) {
        ZwClose(hFile);
        return NT_SUCCESS(st) ? STATUS_INVALID_IMAGE_FORMAT : st;
    }

    ULONG sz = (ULONG)fsi.EndOfFile.QuadPart;
    PUCHAR buf = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, sz, MT6899_GPU_TAG);
    if (!buf) {
        ZwClose(hFile);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    LARGE_INTEGER offset;
    offset.QuadPart = 0;
    st = ZwReadFile(hFile, NULL, NULL, NULL, &iosb, buf, sz, &offset, NULL);
    ZwClose(hFile);
    if (!NT_SUCCESS(st) || iosb.Information != sz) {
        ExFreePoolWithTag(buf, MT6899_GPU_TAG);
        return NT_SUCCESS(st) ? STATUS_END_OF_FILE : st;
    }
    *OutBuf = buf;
    *OutSize = sz;
    return STATUS_SUCCESS;
}

static NTSTATUS GpuLoadCsfFirmware(
    _In_ const UCHAR *FwBuf,
    _In_ ULONG FwSize,
    _Inout_ PCSF_ARENA Arena,
    _In_ ULONGLONG As0L0Phys,
    _Out_ PUCHAR *OutSharedVa,
    _Out_ PULONG OutSectionsMapped
) {
    *OutSharedVa = NULL;
    *OutSectionsMapped = 0;
    if (FwSize < 0x18) return STATUS_INVALID_IMAGE_FORMAT;
    ULONG magic = *(const ULONG *)(FwBuf + 0x00);
    ULONG hdrSize = *(const ULONG *)(FwBuf + 0x10);
    if (magic != CSF_FW_MAGIC || hdrSize < 0x18 || hdrSize > FwSize) return STATUS_INVALID_IMAGE_FORMAT;

    ULONG pos = 0x14UL;
    ULONG mapped = 0;
    while (pos + 4UL <= hdrSize) {
        ULONG ehdr = *(const ULONG *)(FwBuf + pos);
        ULONG etype = ehdr & 0xFFUL;
        ULONG esize = (ehdr >> 8) & 0xFFFFUL;
        if (esize < 4UL || pos + esize > hdrSize) break;
        if (etype == 0UL) {
            if (esize < 24UL) return STATUS_INVALID_IMAGE_FORMAT;
            const ULONG *p = (const ULONG *)(FwBuf + pos + 4UL);
            ULONG flags = p[0], vaStart = p[1], vaEnd = p[2], dataStart = p[3], dataEnd = p[4];
            if (vaEnd <= vaStart || (vaStart & 0xFFFUL) != 0 || (vaEnd & 0xFFFUL) != 0 ||
                dataEnd < dataStart || dataEnd > FwSize || (dataEnd - dataStart) > (vaEnd - vaStart)) {
                return STATUS_INVALID_IMAGE_FORMAT;
            }
            ULONG secBytes = vaEnd - vaStart;
            ULONG secPages = secBytes / 0x1000UL;
            PUCHAR secVa = NULL;
            ULONGLONG secPhys = 0;
            NTSTATUS st = ArenaAllocPages(Arena, secPages, &secVa, &secPhys);
            if (!NT_SUCCESS(st)) return st;
            RtlZeroMemory(secVa, secBytes);
            if (dataEnd > dataStart) RtlCopyMemory(secVa, FwBuf + dataStart, dataEnd - dataStart);
            ULONGLONG pteAttr = FwFlagsToPteAttr(flags);
            for (ULONG pg = 0; pg < secPages; pg++) {
                st = LpaeMapPage(Arena, As0L0Phys,
                    (ULONGLONG)vaStart + ((ULONGLONG)pg * 0x1000ULL),
                    secPhys + ((ULONGLONG)pg * 0x1000ULL), pteAttr);
                if (!NT_SUCCESS(st)) return st;
            }
            if (vaStart == (ULONG)CSF_SHARED_VA_BASE) *OutSharedVa = secVa;
            mapped++;
        }
        pos += esize;
    }
    *OutSectionsMapped = mapped;
    return (*OutSharedVa != NULL) ? STATUS_SUCCESS : STATUS_INVALID_IMAGE_FORMAT;
}

static __forceinline BOOLEAN IsSharedVaValid(_In_ ULONG Va, _In_ ULONG MinBytes) {
    return (Va >= (ULONG)CSF_SHARED_VA_BASE) &&
           (Va < (ULONG)CSF_SHARED_VA_END) &&
           (((ULONG)CSF_SHARED_VA_END - Va) >= MinBytes);
}

//
// Persistent On-Demand Mali Runtime (Power ON -> Reset -> L2 -> AS0 -> MCU -> GLB_INIT/PING)
// Caller must hold Ctx->RuntimeLock!
//
static VOID GpuTeardownGroupHwLocked(_In_ PGPU_DEVICE_CONTEXT Ctx, _Inout_ PGPU_GROUP Grp) {
    ULONG qCount = Grp->QueueCount;
    if (qCount > MAX_QUEUES_PER_GROUP) qCount = MAX_QUEUES_PER_GROUP;

    if (Ctx->McuRunning && Ctx->SharedVa && Ctx->GlbInput && Ctx->GlbOutput && Grp->CsgIn && Grp->CsgOut) {
        ULONG dbMask = 0UL;
        for (ULONG qi = 0; qi < qCount; qi++) {
            PGPU_QUEUE q = &Grp->Queues[qi];
            if (q->CsiIn) {
                ULONG req = *(volatile ULONG *)(q->CsiIn + 0x00UL);
                *(volatile ULONG *)(q->CsiIn + 0x00UL) = (req & ~7UL) | CS_REQ_STOP;
                dbMask |= (1UL << qi);
            }
        }
        if (dbMask != 0UL) {
            ULONG dbAck = *(volatile ULONG *)(Grp->CsgOut + 0x08UL);
            ULONG dbReq = *(volatile ULONG *)(Grp->CsgIn + 0x08UL);
            *(volatile ULONG *)(Grp->CsgIn + 0x08UL) = (dbReq & ~dbMask) | ((~dbAck) & dbMask);
        }
        ULONG req = *(volatile ULONG *)(Grp->CsgIn + 0x00UL);
        *(volatile ULONG *)(Grp->CsgIn + 0x00UL) = (req & ~7UL) | CSG_REQ_TERMINATE;
        ULONG gdbBit = 1UL << Grp->CsgSlot;
        ULONG gdbAck = *(volatile ULONG *)(Ctx->GlbOutput + GLB_DB_ACK);
        ULONG gdbReq = *(volatile ULONG *)(Ctx->GlbInput + GLB_DB_REQ);
        *(volatile ULONG *)(Ctx->GlbInput + GLB_DB_REQ) = (gdbReq & ~gdbBit) | ((~gdbAck) & gdbBit);
        RingDoorbell(Ctx->MaliBase, 0);
        for (ULONG i = 0; i < 200; i++) {
            GpuDmaBarrier();
            if ((*(volatile ULONG *)(Grp->CsgOut + 0x00UL) & 7UL) == CSG_REQ_TERMINATE) break;
            GpuDelayMs(1);
        }
    }

    BOOLEAN flushed = FALSE;
    PGPU_VM vm = (Grp->VmId >= 1UL && Grp->VmId <= MAX_VM_SLOTS) ? &Ctx->Vms[Grp->VmId - 1UL] : NULL;
    for (ULONG qi = 0; qi < qCount; qi++) {
        PGPU_QUEUE q = &Grp->Queues[qi];
        if (vm && vm->InUse && vm->PtArena.BaseVa && q->RingGpuVa != 0ULL) {
            for (ULONG pg = 0; pg < CSI_RING_PAGES; pg++) {
                LpaeUnmapPage(&vm->PtArena, vm->L0Phys, q->RingGpuVa + ((ULONGLONG)pg << 12));
            }
            LpaeUnmapPage(&vm->PtArena, vm->L0Phys, q->FenceGpuVa);
            flushed = TRUE;
        }
        if (q->RingFenceVa) {
            MmFreeContiguousMemorySpecifyCache(q->RingFenceVa, CSI_RING_FENCE_BYTES, MmWriteCombined);
            q->RingFenceVa = NULL;
        }
    }
    if (flushed && vm && Ctx->PoweredOn && Ctx->MaliBase) {
        MaliFlushAsTlb(Ctx->MaliBase, vm->AsNum);
    }
    if (Grp->InUse && Ctx->ActiveGroupCount > 0UL) {
        Ctx->ActiveGroupCount--;
    }
    RtlZeroMemory(Grp, sizeof(*Grp));
}

static VOID GpuShutdownRuntimeLocked(_In_ PGPU_DEVICE_CONTEXT Ctx) {
    for (ULONG s = 0; s < MAX_CSG_SLOTS; s++) {
        if (Ctx->Groups[s].InUse) {
            GpuTeardownGroupHwLocked(Ctx, &Ctx->Groups[s]);
        }
    }

    if (Ctx->PoweredOn && Ctx->MaliBase) {
        PUCHAR m = Ctx->MaliBase;
        if (Ctx->McuRunning && Ctx->GlbInput && Ctx->GlbOutput) {
            *(volatile ULONG *)(Ctx->GlbInput + GLB_ALLOC_EN_LO) = 0UL;
            *(volatile ULONG *)(Ctx->GlbInput + GLB_ALLOC_EN_HI) = 0UL;
            ULONG aAck = *(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK);
            ULONG aReq = (*(volatile ULONG *)(Ctx->GlbInput + GLB_REQ) & ~GLB_REQ_CFG_ALLOC_EN_MASK) |
                         ((~aAck) & GLB_REQ_CFG_ALLOC_EN_MASK);
            *(volatile ULONG *)(Ctx->GlbInput + GLB_REQ) = aReq;
            RingDoorbell(m, 0);
            for (ULONG i = 0; i < 100; i++) {
                GpuDmaBarrier();
                if (((*(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK) ^ aReq) & GLB_REQ_CFG_ALLOC_EN_MASK) == 0UL) break;
                GpuDelayMs(1);
            }

            ULONG gAck = *(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK);
            ULONG gReq = *(volatile ULONG *)(Ctx->GlbInput + GLB_REQ);
            gReq = (gReq & ~GLB_REQ_HALT_MASK) | ((~gAck) & GLB_REQ_HALT_MASK);
            *(volatile ULONG *)(Ctx->GlbInput + GLB_REQ) = gReq;
            RingDoorbell(m, 0);
            for (ULONG i = 0; i < 200; i++) {
                GpuDmaBarrier();
                if (((*(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK) ^ gReq) & GLB_REQ_HALT_MASK) == 0UL) break;
                GpuDelayMs(1);
            }
        }
        if (Ctx->McuRunning) {
            RegWrite32(m, MALI_MCU_CONTROL, 0UL);
            GpuDmaBarrier();
            for (ULONG i = 0; i < 200; i++) {
                if (RegRead32(m, MALI_MCU_STATUS) == 0UL) break;
                GpuDelayMs(1);
            }
            GpuLog("Runtime MCU disabled: MCU_STA=%u", RegRead32(m, MALI_MCU_STATUS));
        }
        ULONGLONG shdrOff = RegRead64(m, MALI_SHADER_READY_LO);
        if (shdrOff != 0ULL) {
            RegWrite64(m, MALI_SHADER_PWROFF_LO, shdrOff);
            GpuDmaBarrier();
            for (ULONG i = 0; i < 100; i++) {
                if (RegRead64(m, MALI_SHADER_READY_LO) == 0ULL && RegRead64(m, MALI_SHADER_PWRTRANS_LO) == 0ULL) break;
                GpuDelayMs(1);
            }
        }
        ULONGLONG tilerOff = RegRead64(m, MALI_TILER_READY_LO);
        if (tilerOff != 0ULL) {
            RegWrite64(m, MALI_TILER_PWROFF_LO, tilerOff);
            GpuDmaBarrier();
            for (ULONG i = 0; i < 100; i++) {
                if (RegRead64(m, MALI_TILER_READY_LO) == 0ULL && RegRead64(m, MALI_TILER_PWRTRANS_LO) == 0ULL) break;
                GpuDelayMs(1);
            }
        }
        ULONGLONG l2MaskOff = (Ctx->Info.L2Present != 0ULL) ? Ctx->Info.L2Present : 1ULL;
        RegWrite64(m, MALI_L2_PWROFF_LO, l2MaskOff);
        GpuDmaBarrier();
        for (ULONG i = 0; i < 100; i++) {
            if (RegRead64(m, MALI_L2_READY_LO) == 0ULL && RegRead64(m, MALI_L2_PWRTRANS_LO) == 0ULL) break;
            GpuDelayMs(1);
        }
        GpuLog("Runtime domains powered off: SHDR=0x%I64X TILR=0x%I64X L2=0x%I64X",
            RegRead64(m, MALI_SHADER_READY_LO),
            RegRead64(m, MALI_TILER_READY_LO),
            RegRead64(m, MALI_L2_READY_LO));

        ULONGLONG shdrRem = RegRead64(m, MALI_SHADER_READY_LO);
        ULONGLONG tilrRem = RegRead64(m, MALI_TILER_READY_LO);
        ULONGLONG l2Rem = RegRead64(m, MALI_L2_READY_LO);
        ULONG mmuIrqRem = RegRead32(m, MALI_MMU_IRQ_RAWSTAT);
        ULONG mcuRem = RegRead32(m, MALI_MCU_STATUS);
        if (shdrRem != 0ULL || tilrRem != 0ULL || l2Rem != 0ULL ||
            mmuIrqRem != 0UL || mcuRem != 0UL) {
            GpuLog("WARN: Dirty shutdown state SHDR=0x%I64X TILR=0x%I64X L2=0x%I64X MMUIRQ=0x%08X MCU_STA=%u -> issuing HARD_RESET",
                shdrRem, tilrRem, l2Rem, mmuIrqRem, mcuRem);
            RegWrite32(m, MALI_GPU_IRQ_CLEAR, 0xFFFFFFFFUL);
            RegWrite32(m, MALI_JOB_IRQ_CLEAR, 0xFFFFFFFFUL);
            RegWrite32(m, MALI_MMU_IRQ_CLEAR, 0xFFFFFFFFUL);
            GpuDmaBarrier();
            RegWrite32(m, MALI_GPU_COMMAND, MALI_CMD_HARD_RESET);
            GpuDmaBarrier();
            BOOLEAN hrOk = FALSE;
            for (ULONG i = 0; i < 200; i++) {
                if ((RegRead32(m, MALI_GPU_IRQ_RAWSTAT) & MALI_IRQ_RESET_DONE) != 0UL) {
                    hrOk = TRUE;
                    break;
                }
                GpuDelayMs(1);
            }
            RegWrite32(m, MALI_GPU_IRQ_CLEAR, 0xFFFFFFFFUL);
            RegWrite32(m, MALI_JOB_IRQ_CLEAR, 0xFFFFFFFFUL);
            RegWrite32(m, MALI_MMU_IRQ_CLEAR, 0xFFFFFFFFUL);
            GpuDmaBarrier();
            GpuLog("HARD_RESET complete: ok=%u SHDR=0x%I64X TILR=0x%I64X L2=0x%I64X MMUIRQ=0x%08X MCU_STA=%u",
                hrOk ? 1UL : 0UL,
                RegRead64(m, MALI_SHADER_READY_LO),
                RegRead64(m, MALI_TILER_READY_LO),
                RegRead64(m, MALI_L2_READY_LO),
                RegRead32(m, MALI_MMU_IRQ_RAWSTAT),
                RegRead32(m, MALI_MCU_STATUS));
        }
    }

    Ctx->McuRunning = FALSE;
    Ctx->SharedVa = NULL;
    Ctx->GlbInput = NULL;
    Ctx->GlbOutput = NULL;
    for (ULONG s = 0; s < MAX_CSG_SLOTS; s++) {
        for (ULONG q = 0; q < MAX_QUEUES_PER_GROUP; q++) {
            Ctx->SlotUserInVa[s][q] = NULL;
            Ctx->SlotUserOutVa[s][q] = NULL;
        }
    }

    if (Ctx->McuArena.BaseVa) {
        MmFreeContiguousMemorySpecifyCache(Ctx->McuArena.BaseVa, Ctx->McuArena.Size, MmWriteCombined);
        RtlZeroMemory(&Ctx->McuArena, sizeof(Ctx->McuArena));
    }

    if (Ctx->PoweredOn && Ctx->GpuebReady) {
        LONG offReply = -1;
        (VOID)GpuEbPowerControl(Ctx, FALSE, &offReply);
        Ctx->PoweredOn = FALSE;
        Ctx->CurrentOppIdx = 40UL;
        Ctx->CurrentStackOppIdx = 40UL;
        Ctx->Props.CurrentOppIdx = 40UL;
        Ctx->Info.Flags &= ~(MT6899_GPU_FLAG_MFG_PWR_ON | MT6899_GPU_FLAG_L2_PWRON_OK |
                             MT6899_GPU_FLAG_MCU_BOOT_OK | MT6899_GPU_FLAG_GLB_INIT_OK |
                             MT6899_GPU_FLAG_GLB_PING_OK);
    }
    GpuLogFlushToFile();
}

static NTSTATUS GpuEnsureRuntimeReadyLocked(_In_ PGPU_DEVICE_CONTEXT Ctx) {
    if (Ctx->PoweredOn && Ctx->McuRunning) {
        return STATUS_SUCCESS;
    }
    if (!Ctx->GpuebReady || !Ctx->ShmInitOk || !Ctx->MaliBase) {
        return STATUS_DEVICE_NOT_READY;
    }

    GpuLog("==== Starting persistent Mali-G720 CSF runtime ====");
    PUCHAR fwBuf = NULL;
    ULONG fwSize = 0;
    NTSTATUS st = GpuReadFirmwareFile(&fwBuf, &fwSize);
    if (!NT_SUCCESS(st)) {
        GpuLog("ERROR: read mali_csffw.bin failed 0x%08X", st);
        return st;
    }

    PHYSICAL_ADDRESS lowAddr, highAddr, boundary;
    lowAddr.QuadPart = 0;
    highAddr.QuadPart = 0x0000FFFFFFFFFFFFLL;
    boundary.QuadPart = 0;
    Ctx->McuArena.BaseVa = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(
        CSF_ARENA_SIZE, lowAddr, highAddr, boundary, MmWriteCombined);
    if (!Ctx->McuArena.BaseVa) {
        ExFreePoolWithTag(fwBuf, MT6899_GPU_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Ctx->McuArena.BasePhys = (ULONGLONG)MmGetPhysicalAddress(Ctx->McuArena.BaseVa).QuadPart;
    Ctx->McuArena.Size = CSF_ARENA_SIZE;
    Ctx->McuArena.TotalPages = CSF_ARENA_PAGES;
    Ctx->McuArena.UsedPages = 0;
    RtlZeroMemory(Ctx->McuArena.BaseVa, CSF_ARENA_SIZE);

    PUCHAR as0L0Va = NULL;
    st = ArenaAllocPages(&Ctx->McuArena, 1, &as0L0Va, &Ctx->As0L0Phys);
    ULONG secs = 0;
    if (NT_SUCCESS(st)) {
        st = GpuLoadCsfFirmware(fwBuf, fwSize, &Ctx->McuArena, Ctx->As0L0Phys, &Ctx->SharedVa, &secs);
    }
    ExFreePoolWithTag(fwBuf, MT6899_GPU_TAG);
    fwBuf = NULL;
    if (!NT_SUCCESS(st)) goto fail;

    // Reserve per-CSG user I/O (4 * 4 * 2 pages = 128 KB) and suspend/protm buffers (4 * 32 pages = 512 KB)
    for (ULONG s = 0; s < MAX_CSG_SLOTS; s++) {
        for (ULONG q = 0; q < MAX_QUEUES_PER_GROUP; q++) {
            PUCHAR uIn = NULL, uOut = NULL;
            ULONGLONG uInP = 0, uOutP = 0;
            st = ArenaAllocPages(&Ctx->McuArena, 1, &uIn, &uInP);
            if (NT_SUCCESS(st)) st = ArenaAllocPages(&Ctx->McuArena, 1, &uOut, &uOutP);
            if (!NT_SUCCESS(st)) goto fail;
            Ctx->SlotUserInVa[s][q] = uIn;
            Ctx->SlotUserOutVa[s][q] = uOut;
            st = LpaeMapPage(&Ctx->McuArena, Ctx->As0L0Phys, AS0_VA_CS_USER_IN(s, q), uInP, MALI_PTE_RW_UNCACHED);
            if (NT_SUCCESS(st)) st = LpaeMapPage(&Ctx->McuArena, Ctx->As0L0Phys, AS0_VA_CS_USER_OUT(s, q), uOutP, MALI_PTE_RW_UNCACHED);
            if (!NT_SUCCESS(st)) goto fail;
        }
        PUCHAR sBuf = NULL, pBuf = NULL;
        ULONGLONG sP = 0, pP = 0;
        st = ArenaAllocPages(&Ctx->McuArena, CSG_SUSPEND_PAGES, &sBuf, &sP);
        if (NT_SUCCESS(st)) st = ArenaAllocPages(&Ctx->McuArena, CSG_SUSPEND_PAGES, &pBuf, &pP);
        if (!NT_SUCCESS(st)) goto fail;

        for (ULONG pg = 0; NT_SUCCESS(st) && pg < CSG_SUSPEND_PAGES; pg++) {
            st = LpaeMapPage(&Ctx->McuArena, Ctx->As0L0Phys,
                AS0_VA_CSG_SUSPEND(s) + ((ULONGLONG)pg * 0x1000ULL),
                sP + ((ULONGLONG)pg * 0x1000ULL), MALI_PTE_RW_CACHED);
            if (NT_SUCCESS(st)) {
                st = LpaeMapPage(&Ctx->McuArena, Ctx->As0L0Phys,
                    AS0_VA_CSG_PROTM_SUSPEND(s) + ((ULONGLONG)pg * 0x1000ULL),
                    pP + ((ULONGLONG)pg * 0x1000ULL), MALI_PTE_RW_CACHED);
            }
        }
        if (!NT_SUCCESS(st)) goto fail;
    }
    GpuLog("MCU arena used %u/%u pages (%u KB)",
        Ctx->McuArena.UsedPages, Ctx->McuArena.TotalPages, Ctx->McuArena.UsedPages * 4UL);

    LONG pwrReply = -1;
    st = GpuEbPowerControl(Ctx, TRUE, &pwrReply);
    if (!NT_SUCCESS(st) || pwrReply < 0) {
        st = NT_SUCCESS(st) ? STATUS_POWER_STATE_INVALID : st;
        goto fail;
    }
    Ctx->PoweredOn = TRUE;
    Ctx->Info.PowerOnStatus = (ULONG)pwrReply;
    Ctx->Info.Flags |= MT6899_GPU_FLAG_MFG_PWR_ON;

    GpuPopulateProps(Ctx);
    PUCHAR m = Ctx->MaliBase;
    RegWrite32(m, MALI_GPU_IRQ_MASK, 0UL);
    RegWrite32(m, MALI_JOB_IRQ_MASK, 0UL);
    RegWrite32(m, MALI_MMU_IRQ_MASK, 0UL);
    RegWrite32(m, MALI_GPU_IRQ_CLEAR, 0xFFFFFFFFUL);
    RegWrite32(m, MALI_JOB_IRQ_CLEAR, 0xFFFFFFFFUL);
    RegWrite32(m, MALI_MMU_IRQ_CLEAR, 0xFFFFFFFFUL);
    GpuDmaBarrier();

    RegWrite32(m, MALI_GPU_COMMAND, MALI_CMD_SOFT_RESET);
    GpuDmaBarrier();
    BOOLEAN resetOk = FALSE;
    for (ULONG i = 0; i < 200; i++) {
        if ((RegRead32(m, MALI_GPU_IRQ_RAWSTAT) & MALI_IRQ_RESET_DONE) != 0) { resetOk = TRUE; break; }
        GpuDelayMs(1);
    }
    if (!resetOk) {
        RegWrite32(m, MALI_GPU_IRQ_CLEAR, 0xFFFFFFFFUL);
        GpuDmaBarrier();
        RegWrite32(m, MALI_GPU_COMMAND, MALI_CMD_HARD_RESET);
        GpuDmaBarrier();
        for (ULONG i = 0; i < 200; i++) {
            if ((RegRead32(m, MALI_GPU_IRQ_RAWSTAT) & MALI_IRQ_RESET_DONE) != 0) { resetOk = TRUE; break; }
            GpuDelayMs(1);
        }
    }
    RegWrite32(m, MALI_GPU_IRQ_CLEAR, 0xFFFFFFFFUL);
    RegWrite32(m, MALI_GPU_IRQ_MASK, 0UL);
    RegWrite32(m, MALI_JOB_IRQ_MASK, 0UL);
    RegWrite32(m, MALI_MMU_IRQ_MASK, 0UL);
    if (!resetOk) { st = STATUS_IO_TIMEOUT; goto fail; }
    Ctx->Info.Flags |= MT6899_GPU_FLAG_RESET_OK;

    ULONG cohOld = RegRead32(m, MALI_COHERENCY_ENABLE);
    RegWrite32(m, MALI_COHERENCY_ENABLE, (cohOld & ~0x1FUL) | MALI_COHERENCY_NONE);
    RegWrite32(m, MALI_ASN_HASH_0, 0x0BUL);
    RegWrite32(m, MALI_ASN_HASH_1, 0x0EUL);
    RegWrite32(m, MALI_ASN_HASH_2, 0x00UL);
    GpuDmaBarrier();

    ULONGLONG l2Mask = (Ctx->Info.L2Present != 0ULL) ? Ctx->Info.L2Present : 1ULL;
    RegWrite64(m, MALI_L2_PWRON_LO, l2Mask);
    GpuDmaBarrier();
    BOOLEAN l2Ok = FALSE;
    for (ULONG i = 0; i < 200; i++) {
        if ((RegRead64(m, MALI_L2_READY_LO) & l2Mask) == l2Mask && RegRead64(m, MALI_L2_PWRTRANS_LO) == 0ULL) {
            l2Ok = TRUE;
            break;
        }
        GpuDelayMs(1);
    }
    if (!l2Ok) { st = STATUS_IO_TIMEOUT; goto fail; }
    Ctx->Info.Flags |= MT6899_GPU_FLAG_L2_PWRON_OK;

    ULONGLONG tilerMask = (Ctx->Info.TilerPresent != 0ULL) ? Ctx->Info.TilerPresent : 1ULL;
    RegWrite64(m, MALI_TILER_PWRON_LO, tilerMask);
    GpuDmaBarrier();
    BOOLEAN tilerOk = FALSE;
    for (ULONG i = 0; i < 200; i++) {
        if ((RegRead64(m, MALI_TILER_READY_LO) & tilerMask) == tilerMask &&
            RegRead64(m, MALI_TILER_PWRTRANS_LO) == 0ULL) {
            tilerOk = TRUE;
            break;
        }
        GpuDelayMs(1);
    }
    if (!tilerOk) {
        GpuLog("WARN: Tiler PWRON timeout TILR=0x%I64X TRANS=0x%I64X",
            RegRead64(m, MALI_TILER_READY_LO), RegRead64(m, MALI_TILER_PWRTRANS_LO));
    }

    GpuDmaBarrier();
    st = MaliConfigureAs(m, 0, Ctx->As0L0Phys);
    if (!NT_SUCCESS(st)) goto fail;

    ULONG preGlbInVa = *(volatile ULONG *)(Ctx->SharedVa + GLB_INPUT_VA);
    if (IsSharedVaValid(preGlbInVa, 0x20)) {
        volatile ULONG *pre = (volatile ULONG *)(Ctx->SharedVa + (preGlbInVa - (ULONG)CSF_SHARED_VA_BASE));
        pre[0] &= ~GLB_REQ_HALT_MASK;
    }
    RegWrite32(m, MALI_JOB_IRQ_CLEAR, 0xFFFFFFFFUL);
    RegWrite32(m, MALI_MMU_IRQ_CLEAR, 0xFFFFFFFFUL);
    RegWrite32(m, MALI_GPU_IRQ_CLEAR, 0xFFFFFFFFUL);
    RegWrite32(m, MALI_MCU_CONTROL, 2UL);
    GpuDmaBarrier();

    BOOLEAN bootOk = FALSE;
    for (ULONG i = 0; i < 1000; i++) {
        if ((RegRead32(m, MALI_JOB_IRQ_RAWSTAT) & MALI_JOB_IRQ_GLOBAL_IF) != 0) { bootOk = TRUE; break; }
        if (RegRead32(m, MALI_MCU_STATUS) == 3UL || RegRead32(m, MALI_MMU_IRQ_RAWSTAT) != 0UL) break;
        GpuDelayMs(1);
    }
    RegWrite32(m, MALI_JOB_IRQ_CLEAR, MALI_JOB_IRQ_GLOBAL_IF);
    if (!bootOk) {
        GpuLog("ERROR: Runtime MCU boot fail STA=%u JOB=%08X MMU=%08X",
            RegRead32(m, MALI_MCU_STATUS), RegRead32(m, MALI_JOB_IRQ_RAWSTAT), RegRead32(m, MALI_MMU_IRQ_RAWSTAT));
        st = STATUS_IO_TIMEOUT;
        goto fail;
    }
    Ctx->McuRunning = TRUE;
    Ctx->Info.Flags |= MT6899_GPU_FLAG_MCU_BOOT_OK;

    Ctx->GlbVersion     = *(volatile ULONG *)(Ctx->SharedVa + GLB_VERSION);
    Ctx->GlbFeatures    = *(volatile ULONG *)(Ctx->SharedVa + GLB_FEATURES);
    ULONG glbInVa       = *(volatile ULONG *)(Ctx->SharedVa + GLB_INPUT_VA);
    ULONG glbOutVa      = *(volatile ULONG *)(Ctx->SharedVa + GLB_OUTPUT_VA);
    Ctx->GlbGroupNum    = *(volatile ULONG *)(Ctx->SharedVa + GLB_GROUP_NUM);
    Ctx->GlbGroupStride = *(volatile ULONG *)(Ctx->SharedVa + GLB_GROUP_STRIDE);
    if (!IsSharedVaValid(glbInVa, 0x40) || !IsSharedVaValid(glbOutVa, 0x40)) {
        st = STATUS_INVALID_IMAGE_FORMAT;
        goto fail;
    }
    Ctx->GlbInput  = Ctx->SharedVa + (glbInVa  - (ULONG)CSF_SHARED_VA_BASE);
    Ctx->GlbOutput = Ctx->SharedVa + (glbOutVa - (ULONG)CSF_SHARED_VA_BASE);

    RegWrite32(m, MALI_SHADER_PWRFEATURES, 1UL);
    *(volatile ULONG *)(Ctx->GlbInput + GLB_ALLOC_EN_LO)    = Ctx->FusedShaderMask;
    *(volatile ULONG *)(Ctx->GlbInput + GLB_ALLOC_EN_HI)    = 0UL;
    *(volatile ULONG *)(Ctx->GlbInput + GLB_PWROFF_TIMER)   = 0UL;
    *(volatile ULONG *)(Ctx->GlbInput + GLB_PROGRESS_TIMER) = 0x00100000UL;
    *(volatile ULONG *)(Ctx->GlbInput + GLB_ACK_IRQ_MASK)   = GLB_ACK_IRQ_MASK_VAL;

    ULONG gAck = *(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK);
    ULONG gReq = (*(volatile ULONG *)(Ctx->GlbInput + GLB_REQ) & ~GLB_REQ_CFG_MASK) | ((~gAck) & GLB_REQ_CFG_MASK);
    *(volatile ULONG *)(Ctx->GlbInput + GLB_REQ) = gReq;
    RingDoorbell(m, 0);
    BOOLEAN initOk = FALSE;
    for (ULONG i = 0; i < 500; i++) {
        GpuDmaBarrier();
        if (((*(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK) ^ gReq) & GLB_REQ_CFG_MASK) == 0UL) { initOk = TRUE; break; }
        GpuDelayMs(1);
    }
    if (!initOk) { st = STATUS_IO_TIMEOUT; goto fail; }
    Ctx->Info.Flags |= MT6899_GPU_FLAG_GLB_INIT_OK;

    ULONGLONG shaderMask = (ULONGLONG)Ctx->FusedShaderMask;
    RegWrite64(m, MALI_SHADER_PWRON_LO, shaderMask);
    GpuDmaBarrier();
    BOOLEAN shdrOk = FALSE;
    for (ULONG i = 0; i < 200; i++) {
        if ((RegRead64(m, MALI_SHADER_READY_LO) & shaderMask) == shaderMask &&
            RegRead64(m, MALI_SHADER_PWRTRANS_LO) == 0ULL) {
            shdrOk = TRUE;
            break;
        }
        GpuDelayMs(1);
    }
    if (!shdrOk) {
        GpuLog("ERROR: Shader PWRON timeout want=0x%I64X SHDR=0x%I64X TRANS=0x%I64X",
            shaderMask, RegRead64(m, MALI_SHADER_READY_LO), RegRead64(m, MALI_SHADER_PWRTRANS_LO));
        st = STATUS_IO_TIMEOUT;
        goto fail;
    }

    ULONGLONG shaderReady = RegRead64(m, MALI_SHADER_READY_LO) & shaderMask;
    *(volatile ULONG *)(Ctx->GlbInput + GLB_ALLOC_EN_LO) = (ULONG)(shaderReady & 0xFFFFFFFFULL);
    *(volatile ULONG *)(Ctx->GlbInput + GLB_ALLOC_EN_HI) = (ULONG)(shaderReady >> 32);
    gAck = *(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK);
    gReq = (*(volatile ULONG *)(Ctx->GlbInput + GLB_REQ) & ~GLB_REQ_CFG_ALLOC_EN_MASK) |
           ((~gAck) & GLB_REQ_CFG_ALLOC_EN_MASK);
    *(volatile ULONG *)(Ctx->GlbInput + GLB_REQ) = gReq;
    RingDoorbell(m, 0);
    BOOLEAN attrOk = FALSE;
    for (ULONG i = 0; i < 500; i++) {
        GpuDmaBarrier();
        if (((*(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK) ^ gReq) & GLB_REQ_CFG_CORE_ATTR_MASK) == 0UL) {
            attrOk = TRUE;
            break;
        }
        GpuDelayMs(1);
    }
    if (!attrOk) {
        GpuLog("ERROR: GLB core attr notify timeout GLB_ACK=0x%08X gReq=0x%08X",
            *(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK), gReq);
        st = STATUS_IO_TIMEOUT;
        goto fail;
    }

    // GLB_PING sanity check
    gAck = *(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK);
    gReq = (*(volatile ULONG *)(Ctx->GlbInput + GLB_REQ) & ~GLB_REQ_PING_MASK) | ((~gAck) & GLB_REQ_PING_MASK);
    *(volatile ULONG *)(Ctx->GlbInput + GLB_REQ) = gReq;
    RingDoorbell(m, 0);
    BOOLEAN pingOk = FALSE;
    for (ULONG i = 0; i < 500; i++) {
        GpuDmaBarrier();
        if (((*(volatile ULONG *)(Ctx->GlbOutput + GLB_ACK) ^ gReq) & GLB_REQ_PING_MASK) == 0UL) { pingOk = TRUE; break; }
        GpuDelayMs(1);
    }
    if (!pingOk) { st = STATUS_IO_TIMEOUT; goto fail; }
    Ctx->Info.Flags |= MT6899_GPU_FLAG_GLB_PING_OK;

    // Re-attach any pre-existing VMs after wake
    for (ULONG i = 0; i < MAX_VM_SLOTS; i++) {
        if (Ctx->Vms[i].InUse) {
            (VOID)MaliConfigureAs(m, Ctx->Vms[i].AsNum, Ctx->Vms[i].L0Phys);
        }
    }

    ULONG csg0Feat = *(volatile ULONG *)(Ctx->SharedVa + 0x1000UL);
    ULONG csi0Feat = *(volatile ULONG *)(Ctx->SharedVa + 0x1040UL);
    GpuLog("==== Runtime READY: GLB ver=0x%08X feat=0x%08X groups=%u stride=0x%X CSG0F=0x%08X CSI0F=0x%08X ====",
        Ctx->GlbVersion, Ctx->GlbFeatures, Ctx->GlbGroupNum, Ctx->GlbGroupStride, csg0Feat, csi0Feat);
    GpuLog("  PWR: L2P=0x%I64X TILERP=0x%I64X L2R=0x%I64X SHDR=0x%I64X TILR=0x%I64X",
        Ctx->Info.L2Present, Ctx->Info.TilerPresent,
        RegRead64(m, MALI_L2_READY_LO), RegRead64(m, MALI_SHADER_READY_LO), RegRead64(m, MALI_TILER_READY_LO));
    GpuLogFlushToFile();
    return STATUS_SUCCESS;

fail:
    GpuLog("ERROR: GpuEnsureRuntimeReadyLocked failed st=0x%08X", st);
    GpuShutdownRuntimeLocked(Ctx);
    return st;
}

//
// Stage 1b self-test IOCTL (runs cleanly, powers off)
//
static NTSTATUS GpuRunStage1b(
    _In_ PGPU_DEVICE_CONTEXT Ctx,
    _In_ ULONG InFlags,
    _Out_ PMT6899_GPU_STAGE1B_RESULT Res
) {
    UNREFERENCED_PARAMETER(InFlags);
    RtlZeroMemory(Res, sizeof(*Res));
    Res->StructSize = sizeof(*Res);
    Res->PowerOnReply = -1;
    Res->PowerOffReply = -1;

    WdfWaitLockAcquire(Ctx->RuntimeLock, NULL);
    if (Ctx->ActiveGroupCount > 0UL) {
        WdfWaitLockRelease(Ctx->RuntimeLock);
        Res->FailStep = 2;
        Res->FailStatus = STATUS_DEVICE_BUSY;
        return STATUS_SUCCESS;
    }
    if (Ctx->PoweredOn || Ctx->McuRunning) {
        GpuShutdownRuntimeLocked(Ctx);
    }
    NTSTATUS st = GpuEnsureRuntimeReadyLocked(Ctx);
    Res->StageFlags = Ctx->Info.Flags;
    Res->GpuId = Ctx->Props.GpuId;
    Res->L2Ready = Ctx->Info.L2Ready;
    Res->GlbVersion = Ctx->GlbVersion;
    Res->GlbFeatures = Ctx->GlbFeatures;
    Res->GlbGroupNum = Ctx->GlbGroupNum;
    Res->GlbGroupStride = Ctx->GlbGroupStride;
    if (!NT_SUCCESS(st)) {
        Res->FailStep = 30;
        Res->FailStatus = st;
    } else {
        Res->PowerOnReply = (LONG)Ctx->Info.PowerOnStatus;
        Res->McuStatusAfterBoot = RegRead32(Ctx->MaliBase, MALI_MCU_STATUS);
        GpuShutdownRuntimeLocked(Ctx);
        Res->PowerOffReply = 0;
        Res->StageFlags |= MT6899_GPU_FLAG_PWR_OFF_OK;
    }
    WdfWaitLockRelease(Ctx->RuntimeLock);
    return STATUS_SUCCESS;
}

//
// Stage 2a Resource Cleanup Helpers
//
static VOID ClientUnmapAndFreeBo(_Inout_ PGPU_CLIENT_CONTEXT Cli, _Inout_ PGPU_BO Bo) {
    if (!Bo->InUse) return;
    if (Bo->UserVa && Bo->Mdl && Bo->OwnerProcess == PsGetCurrentProcess()) {
        __try {
            MmUnmapLockedPages(Bo->UserVa, Bo->Mdl);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            GpuLog("WARN: MmUnmapLockedPages exception on cleanup");
        }
        Bo->UserVa = NULL;
    }
    if (Bo->KernelVa && Bo->Mdl) {
        MmUnmapLockedPages(Bo->KernelVa, Bo->Mdl);
        Bo->KernelVa = NULL;
    }
    if (Bo->Mdl) {
        MmFreePagesFromMdl(Bo->Mdl);
        ExFreePool(Bo->Mdl);
        Bo->Mdl = NULL;
    }
    if (Cli->TotalBoBytes >= Bo->Size) Cli->TotalBoBytes -= Bo->Size;
    else Cli->TotalBoBytes = 0;
    RtlZeroMemory(Bo, sizeof(*Bo));
}

static VOID GpuDestroyVmLocked(_In_ PGPU_DEVICE_CONTEXT Ctx, _Inout_ PGPU_VM Vm) {
    if (!Vm->InUse) return;
    // Tear down any groups bound to this VM first
    for (ULONG s = 0; s < MAX_CSG_SLOTS; s++) {
        if (Ctx->Groups[s].InUse && Ctx->Groups[s].VmId == Vm->AsNum) {
            GpuTeardownGroupHwLocked(Ctx, &Ctx->Groups[s]);
        }
    }
    if (Ctx->PoweredOn && Ctx->MaliBase) {
        MaliDisableAs(Ctx->MaliBase, Vm->AsNum);
    }
    if (Vm->PtArena.BaseVa) {
        MmFreeContiguousMemorySpecifyCache(Vm->PtArena.BaseVa, Vm->PtArena.Size, MmWriteCombined);
    }
    RtlZeroMemory(Vm, sizeof(*Vm));
}

//
// WDF File Object Callbacks (Zero-Idle automatic shutdown on last client close!)
//
static VOID GpuEvtFileCreate(
    _In_ WDFDEVICE Device,
    _In_ WDFREQUEST Request,
    _In_ WDFFILEOBJECT FileObject
) {
    PGPU_DEVICE_CONTEXT ctx = GetGpuContext(Device);
    PGPU_CLIENT_CONTEXT cli = GetClientContext(FileObject);
    RtlZeroMemory(cli, sizeof(*cli));
    cli->Bos = (PGPU_BO)ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(GPU_BO) * MAX_BO_PER_CLIENT, MT6899_GPU_TAG);
    if (!cli->Bos) {
        WdfRequestComplete(Request, STATUS_INSUFFICIENT_RESOURCES);
        return;
    }
    cli->ClientId = (ULONG)InterlockedIncrement((volatile LONG *)&ctx->NextClientId);
    LONG cnt = InterlockedIncrement(&ctx->OpenClients);
    GpuLog("FileCreate client=%u openClients=%ld", cli->ClientId, cnt);
    WdfRequestComplete(Request, STATUS_SUCCESS);
}

static VOID GpuEvtFileCleanup(_In_ WDFFILEOBJECT FileObject) {
    PGPU_DEVICE_CONTEXT ctx = GetGpuContext(WdfFileObjectGetDevice(FileObject));
    PGPU_CLIENT_CONTEXT cli = GetClientContext(FileObject);
    GpuLog("FileCleanup client=%u (unmapping BOs & freeing resources)", cli->ClientId);

    WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
    for (ULONG s = 0; s < MAX_CSG_SLOTS; s++) {
        if (ctx->Groups[s].InUse && ctx->Groups[s].Owner == cli) {
            GpuTeardownGroupHwLocked(ctx, &ctx->Groups[s]);
        }
    }
    for (ULONG i = 0; i < MAX_VM_SLOTS; i++) {
        if (ctx->Vms[i].InUse && ctx->Vms[i].Owner == cli) {
            GpuDestroyVmLocked(ctx, &ctx->Vms[i]);
        }
    }
    WdfWaitLockRelease(ctx->RuntimeLock);

    // Must unmap user-mode VA while still in owning process context!
    if (cli->Bos) {
        WdfWaitLockAcquire(ctx->BoSyncLock, NULL);
        for (ULONG i = 0; i < MAX_BO_PER_CLIENT; i++) {
            if (cli->Bos[i].InUse) {
                ClientUnmapAndFreeBo(cli, &cli->Bos[i]);
            }
        }
        WdfWaitLockRelease(ctx->BoSyncLock);
    }
}

static VOID GpuEvtFileClose(_In_ WDFFILEOBJECT FileObject) {
    PGPU_DEVICE_CONTEXT ctx = GetGpuContext(WdfFileObjectGetDevice(FileObject));
    PGPU_CLIENT_CONTEXT cli = GetClientContext(FileObject);
    if (cli->Bos) {
        ExFreePoolWithTag(cli->Bos, MT6899_GPU_TAG);
        cli->Bos = NULL;
    }
    if (cli->ClientId == 0UL) return; // failed FileCreate
    LONG rem = InterlockedDecrement(&ctx->OpenClients);
    GpuLog("FileClose client=%u openClients=%ld", cli->ClientId, rem);
    if (rem <= 0) {
        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        if (ctx->OpenClients <= 0 && (ctx->PoweredOn || ctx->McuRunning)) {
            GpuLog("Last client closed -> zero-idle auto power-off");
            GpuShutdownRuntimeLocked(ctx);
        }
        WdfWaitLockRelease(ctx->RuntimeLock);
    }
}

//
// WDF PnP Hardware Bring-Up / Teardown (ZERO-IDLE!)
//
static NTSTATUS GpuEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesRaw);
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PGPU_DEVICE_CONTEXT ctx = GetGpuContext(Device);

    GpuLog("==== mt6899gpu v2.2.1.2 PrepareHardware (PanVK 48b VA + async2 GPU SyncWait64 + selective flush + WBRAWA 0x8F + HARD_RESET dirty shutdown guard + zero-spin EX_TIMER + parallel IOCTL + WB_MMAP, zero-idle) ====");
    RtlZeroMemory(&ctx->Info, sizeof(ctx->Info));
    RtlZeroMemory(&ctx->Props, sizeof(ctx->Props));
    ctx->Info.StructSize = sizeof(ctx->Info);
    ctx->Info.DriverVersion = MT6899GPU_DRIVER_VERSION;
    ctx->Props.StructSize = sizeof(ctx->Props);
    ctx->GpuebReady = FALSE;
    ctx->ShmInitOk = FALSE;
    ctx->PoweredOn = FALSE;
    ctx->McuRunning = FALSE;
    ctx->GpuebMagic = 0;
    ctx->FusedShaderMask = 0x00150055UL;
    ctx->CurrentOppIdx = 40UL;
    ctx->CurrentStackOppIdx = 40UL;

    ctx->GpuebSramBase = MapPhys(GPUEB_SRAM_PAGE_PHYS, GPUEB_SRAM_PAGE_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    ctx->MboxCtrlBase  = MapPhys(GPUEB_MBOX0_CTRL_PHYS, GPUEB_MBOX0_CTRL_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    ctx->SpmBase       = MapPhys(SPM_BASE_PHYS, SPM_BASE_LEN, PAGE_READWRITE | PAGE_NOCACHE);
    ctx->ShmBase       = MapPhys(GPUEB_SHM_PHYS, GPUEB_SHM_LEN, PAGE_READWRITE | PAGE_WRITECOMBINE);
    ctx->MaliBase      = MapPhys(MALI_REG_PHYS, MALI_REG_LEN, PAGE_READWRITE | PAGE_NOCACHE);

    if (ctx->SpmBase) {
        ctx->Info.Mfg0PwrConBefore = RegRead32(ctx->SpmBase, OFF_MFG0_PWR_CON);
        ctx->Info.Mfg0PwrConAfter = ctx->Info.Mfg0PwrConBefore;
    }
    if (!ctx->GpuebSramBase || !ctx->MboxCtrlBase) {
        GpuLog("WARN: missing GPUEB SRAM/MBOX mapping");
        GpuLogFlushToFile();
        return STATUS_SUCCESS;
    }

    ULONG gpr13 = RegRead32(ctx->GpuebSramBase, OFF_GPUEB_GPR13);
    ctx->GpuebMagic = gpr13;
    ctx->Info.GpuebMagic = gpr13;
    if (gpr13 == 0UL || gpr13 == 0xFFFFFFFFUL || gpr13 == 0xDEADFEEDUL) {
        GpuLog("WARN: GPUEB GPR13 invalid (0x%08X)", gpr13);
        GpuLogFlushToFile();
        return STATUS_SUCCESS;
    }
    ctx->GpuebReady = TRUE;
    ctx->Info.Flags |= MT6899_GPU_FLAG_GPUEB_READY;

    RegWrite32(ctx->GpuebSramBase, OFF_GPUEB_GPR13, gpr13);
    GpuDmaBarrier();
    if (!ctx->ShmBase) {
        GpuLogFlushToFile();
        return STATUS_SUCCESS;
    }
    RtlZeroMemory(ctx->ShmBase, GPUEB_SHM_LEN);
    GpuDmaBarrier();

    ULONG initTx[8] = { gpr13, GPUFREQ_CMD_INIT_SHM, 0, 0, (ULONG)GPUEB_SHM_PHYS, 0, GPUEB_SHM_LEN, 0 };
    ULONG initRx[8];
    NTSTATUS st = GpuEbSendFreqIpi(ctx, initTx, initRx);
    ctx->Info.ShmInitStatus = NT_SUCCESS(st) ? initRx[0] : (ULONG)st;
    if (NT_SUCCESS(st) && (LONG)initRx[0] >= 0) {
        ctx->ShmInitOk = TRUE;
        ctx->Info.Flags |= MT6899_GPU_FLAG_SHM_INIT_OK;
        GpuDumpShmDiagnostics(ctx);
    }

    GpuLog("==== PrepareHardware complete Flags=0x%08X PoweredOn=0 ====", ctx->Info.Flags);
    GpuLogFlushToFile();
    return STATUS_SUCCESS;
}

static NTSTATUS GpuEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated
) {
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PGPU_DEVICE_CONTEXT ctx = GetGpuContext(Device);

    WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
    GpuShutdownRuntimeLocked(ctx);
    for (ULONG i = 0; i < MAX_VM_SLOTS; i++) {
        if (ctx->Vms[i].InUse) GpuDestroyVmLocked(ctx, &ctx->Vms[i]);
    }
    WdfWaitLockRelease(ctx->RuntimeLock);

    UnmapAll(ctx);
    return STATUS_SUCCESS;
}

//
// Buffered IOCTL Dispatcher (\\.\MT6899GPU, PASSIVE_LEVEL)
//
static VOID GpuEvtIoDeviceControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode
) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    PGPU_DEVICE_CONTEXT ctx = GetGpuContext(WdfIoQueueGetDevice(Queue));
    WDFFILEOBJECT fileObj = WdfRequestGetFileObject(Request);
    PGPU_CLIENT_CONTEXT cli = fileObj ? GetClientContext(fileObj) : NULL;
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    size_t infoBytes = 0;

    switch (IoControlCode) {
    // ------------------------------------------------------------------
    // Stage 1a/1b compatible IOCTLs
    // ------------------------------------------------------------------
    case IOCTL_MT6899GPU_GET_INFO: {
        PMT6899_GPU_INFO outInfo = NULL;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_INFO), (PVOID *)&outInfo, NULL);
        if (!NT_SUCCESS(st)) break;
        if (ctx->SpmBase) ctx->Info.Mfg0PwrConAfter = RegRead32(ctx->SpmBase, OFF_MFG0_PWR_CON);
        if (ctx->PoweredOn && ctx->MaliBase) {
            ctx->Info.McuControl = RegRead32(ctx->MaliBase, MALI_MCU_CONTROL);
            ctx->Info.McuStatus = RegRead32(ctx->MaliBase, MALI_MCU_STATUS);
            ctx->Info.GpuIrqRawstat = RegRead32(ctx->MaliBase, MALI_GPU_IRQ_RAWSTAT);
            ctx->Info.L2Ready = RegRead64(ctx->MaliBase, MALI_L2_READY_LO);
        }
        *outInfo = ctx->Info;
        infoBytes = sizeof(MT6899_GPU_INFO);
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_POWER_CTRL: {
        PULONG inEnable = NULL;
        PLONG outReply = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(ULONG), (PVOID *)&inEnable, NULL);
        if (!NT_SUCCESS(st)) break;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(LONG), (PVOID *)&outReply, NULL);
        if (!NT_SUCCESS(st)) break;
        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        if (*inEnable != 0UL) {
            st = GpuEnsureRuntimeReadyLocked(ctx);
            *outReply = NT_SUCCESS(st) ? 0 : -1;
        } else {
            GpuShutdownRuntimeLocked(ctx);
            *outReply = 0;
            st = STATUS_SUCCESS;
        }
        WdfWaitLockRelease(ctx->RuntimeLock);
        infoBytes = sizeof(LONG);
        break;
    }

    case IOCTL_MT6899GPU_READ_REG: {
        PULONG inOff = NULL, outVal = NULL;
        if (!ctx->PoweredOn || !ctx->MaliBase) { st = STATUS_DEVICE_POWERED_OFF; break; }
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(ULONG), (PVOID *)&inOff, NULL);
        if (!NT_SUCCESS(st)) break;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), (PVOID *)&outVal, NULL);
        if (!NT_SUCCESS(st)) break;
        if (*inOff >= MALI_REG_LEN || (*inOff & 3UL) != 0) { st = STATUS_INVALID_PARAMETER; break; }
        *outVal = RegRead32(ctx->MaliBase, *inOff);
        infoBytes = sizeof(ULONG);
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_WRITE_REG: {
        PMT6899_GPU_REG_WRITE inWr = NULL;
        if (!ctx->PoweredOn || !ctx->MaliBase) { st = STATUS_DEVICE_POWERED_OFF; break; }
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_REG_WRITE), (PVOID *)&inWr, NULL);
        if (!NT_SUCCESS(st)) break;
        if (inWr->Offset >= MALI_REG_LEN || (inWr->Offset & 3UL) != 0) { st = STATUS_INVALID_PARAMETER; break; }
        RegWrite32(ctx->MaliBase, inWr->Offset, inWr->Value);
        GpuDmaBarrier();
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_RUN_STAGE1B: {
        ULONG inFlags = 0UL;
        if (InputBufferLength >= sizeof(ULONG)) {
            PULONG pFlags = NULL;
            if (NT_SUCCESS(WdfRequestRetrieveInputBuffer(Request, sizeof(ULONG), (PVOID *)&pFlags, NULL)) && pFlags) {
                inFlags = *pFlags;
            }
        }
        PMT6899_GPU_STAGE1B_RESULT outRes = NULL;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_STAGE1B_RESULT), (PVOID *)&outRes, NULL);
        if (!NT_SUCCESS(st)) break;
        st = GpuRunStage1b(ctx, inFlags, outRes);
        infoBytes = sizeof(MT6899_GPU_STAGE1B_RESULT);
        break;
    }

    // ------------------------------------------------------------------
    // Stage 2a Panthor-compatible UABI IOCTLs
    // ------------------------------------------------------------------
    case IOCTL_MT6899GPU_DEV_QUERY: {
        PMT6899_GPU_DEV_PROPS outProps = NULL;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_DEV_PROPS), (PVOID *)&outProps, NULL);
        if (!NT_SUCCESS(st)) break;
        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        if (ctx->Props.GpuId == 0UL) {
            st = GpuEnsureRuntimeReadyLocked(ctx);
        } else {
            st = STATUS_SUCCESS;
        }
        if (NT_SUCCESS(st)) {
            ctx->Props.CurrentOppIdx = ctx->CurrentOppIdx;
            *outProps = ctx->Props;
            infoBytes = sizeof(MT6899_GPU_DEV_PROPS);
        }
        WdfWaitLockRelease(ctx->RuntimeLock);
        break;
    }

    case IOCTL_MT6899GPU_SET_OPP: {
        PMT6899_GPU_SET_OPP_IN inOpp = NULL;
        PMT6899_GPU_SET_OPP_OUT outOpp = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_SET_OPP_IN), (PVOID *)&inOpp, NULL);
        if (!NT_SUCCESS(st)) break;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_SET_OPP_OUT), (PVOID *)&outOpp, NULL);
        if (!NT_SUCCESS(st)) break;

        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        if (!ctx->PoweredOn) {
            st = GpuEnsureRuntimeReadyLocked(ctx);
            if (!NT_SUCCESS(st)) { WdfWaitLockRelease(ctx->RuntimeLock); break; }
        }
        LONG reply = -1;
        st = GpuEbDualCommitOpp(ctx, inOpp->GpuOppIdx, inOpp->StackOppIdx, &reply);
        outOpp->Reply = reply;
        outOpp->AppliedGpuOpp = ctx->CurrentOppIdx;
        outOpp->AppliedStackOpp = ctx->CurrentStackOppIdx;
        infoBytes = sizeof(MT6899_GPU_SET_OPP_OUT);
        WdfWaitLockRelease(ctx->RuntimeLock);
        GpuLogFlushToFile();
        break;
    }

    case IOCTL_MT6899GPU_BO_CREATE: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_BO_CREATE_IN inBo = NULL;
        PMT6899_GPU_BO_CREATE_OUT outBo = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_BO_CREATE_IN), (PVOID *)&inBo, NULL);
        if (!NT_SUCCESS(st)) break;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_BO_CREATE_OUT), (PVOID *)&outBo, NULL);
        if (!NT_SUCCESS(st)) break;

        ULONGLONG sz = (inBo->Size + 0xFFFULL) & ~0xFFFULL;
        ULONG boFlags = inBo->Flags;
        ULONG slot = MAX_BO_PER_CLIENT;

        WdfWaitLockAcquire(ctx->BoSyncLock, NULL);
        if (sz == 0ULL || sz > MAX_BO_SIZE || (cli->TotalBoBytes + sz) > MAX_CLIENT_BO_BYTES) {
            ULONGLONG curTotal = cli->TotalBoBytes;
            WdfWaitLockRelease(ctx->BoSyncLock);
            GpuLog("ERROR: BO_CREATE limit cli=%u sz=0x%I64X total=0x%I64X flags=0x%X", cli->ClientId, sz, curTotal, boFlags);
            GpuLogFlushToFile();
            st = STATUS_INVALID_PARAMETER;
            break;
        }
        for (ULONG i = 0; i < MAX_BO_PER_CLIENT; i++) {
            if (!cli->Bos[i].InUse) { slot = i; break; }
        }
        if (slot == MAX_BO_PER_CLIENT) {
            ULONGLONG curTotal = cli->TotalBoBytes;
            WdfWaitLockRelease(ctx->BoSyncLock);
            GpuLog("ERROR: BO_CREATE slots full (%u) cli=%u sz=0x%I64X total=0x%I64X", MAX_BO_PER_CLIENT, cli->ClientId, sz, curTotal);
            GpuLogFlushToFile();
            st = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        RtlZeroMemory(&cli->Bos[slot], sizeof(GPU_BO));
        cli->Bos[slot].InUse = TRUE;
        cli->Bos[slot].Flags = boFlags;
        cli->Bos[slot].Size = sz;
        cli->TotalBoBytes += sz;
        WdfWaitLockRelease(ctx->BoSyncLock);

        PHYSICAL_ADDRESS lowAddr, highAddr, skipBytes;
        lowAddr.QuadPart = 0;
        highAddr.QuadPart = 0x0000FFFFFFFFFFFFLL;
        skipBytes.QuadPart = 0;
        MEMORY_CACHING_TYPE cacheType = ((boFlags & MT6899_BO_FLAG_CACHED) != 0UL) ? MmCached : MmWriteCombined;
        PMDL mdl = MmAllocatePagesForMdlEx(lowAddr, highAddr, skipBytes, (SIZE_T)sz,
            cacheType, MM_ALLOCATE_FULLY_REQUIRED);
        if (!mdl) {
            WdfWaitLockAcquire(ctx->BoSyncLock, NULL);
            if (cli->TotalBoBytes >= sz) cli->TotalBoBytes -= sz;
            else cli->TotalBoBytes = 0;
            RtlZeroMemory(&cli->Bos[slot], sizeof(GPU_BO));
            ULONGLONG curTotal = cli->TotalBoBytes;
            WdfWaitLockRelease(ctx->BoSyncLock);
            GpuLog("ERROR: BO_CREATE MmAllocatePagesForMdlEx failed cli=%u sz=0x%I64X total=0x%I64X flags=0x%X", cli->ClientId, sz, curTotal, boFlags);
            GpuLogFlushToFile();
            st = STATUS_NO_MEMORY;
            break;
        }

        WdfWaitLockAcquire(ctx->BoSyncLock, NULL);
        cli->Bos[slot].Mdl = mdl;
        cli->Bos[slot].OwnerProcess = PsGetCurrentProcess();

        if ((boFlags & MT6899_BO_FLAG_CACHED) != 0UL) {
            NTSTATUS mapSt = GpuEnsureBoKernelVaLocked(&cli->Bos[slot]);
            if (NT_SUCCESS(mapSt)) {
                GpuCacheSyncKernelRange(cli->Bos[slot].KernelVa, sz, MT6899_BO_SYNC_FLUSH_INVALIDATE);
            } else {
                ClientUnmapAndFreeBo(cli, &cli->Bos[slot]);
            }
            if (!NT_SUCCESS(mapSt)) {
                ULONGLONG curTotal = cli->TotalBoBytes;
                WdfWaitLockRelease(ctx->BoSyncLock);
                GpuLog("ERROR: BO_CREATE KernelVa map failed st=0x%08X cli=%u sz=0x%I64X total=0x%I64X", mapSt, cli->ClientId, sz, curTotal);
                GpuLogFlushToFile();
                st = STATUS_NO_MEMORY;
                break;
            }
        }
        WdfWaitLockRelease(ctx->BoSyncLock);

        outBo->Handle = slot + 1UL;
        outBo->Reserved = 0;
        outBo->Size = sz;
        infoBytes = sizeof(MT6899_GPU_BO_CREATE_OUT);
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_BO_DESTROY: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_HANDLE_IN inH = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_HANDLE_IN), (PVOID *)&inH, NULL);
        if (!NT_SUCCESS(st)) break;
        if (inH->Handle == 0UL || inH->Handle > MAX_BO_PER_CLIENT) { st = STATUS_INVALID_HANDLE; break; }
        WdfWaitLockAcquire(ctx->BoSyncLock, NULL);
        PGPU_BO bo = &cli->Bos[inH->Handle - 1UL];
        if (!bo->InUse || !bo->Mdl) {
            WdfWaitLockRelease(ctx->BoSyncLock);
            st = STATUS_INVALID_HANDLE;
            break;
        }
        ClientUnmapAndFreeBo(cli, bo);
        WdfWaitLockRelease(ctx->BoSyncLock);
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_BO_MAP_CPU: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_HANDLE_IN inH = NULL;
        PMT6899_GPU_BO_MAP_OUT outMap = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_HANDLE_IN), (PVOID *)&inH, NULL);
        if (!NT_SUCCESS(st)) break;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_BO_MAP_OUT), (PVOID *)&outMap, NULL);
        if (!NT_SUCCESS(st)) break;
        if (inH->Handle == 0UL || inH->Handle > MAX_BO_PER_CLIENT) { st = STATUS_INVALID_HANDLE; break; }

        WdfWaitLockAcquire(ctx->BoSyncLock, NULL);
        PGPU_BO bo = &cli->Bos[inH->Handle - 1UL];
        if (!bo->InUse || !bo->Mdl) {
            WdfWaitLockRelease(ctx->BoSyncLock);
            st = STATUS_INVALID_HANDLE;
            break;
        }

        if (!bo->UserVa) {
            PVOID uva = NULL;
            MEMORY_CACHING_TYPE cacheType = ((bo->Flags & MT6899_BO_FLAG_CACHED) != 0UL) ? MmCached : MmWriteCombined;
            __try {
                uva = MmMapLockedPagesSpecifyCache(bo->Mdl, UserMode, cacheType, NULL, FALSE, NormalPagePriority);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                uva = NULL;
                st = GetExceptionCode();
                GpuLog("ERROR: MmMapLockedPagesSpecifyCache exception 0x%08X", st);
            }
            if (!uva) {
                WdfWaitLockRelease(ctx->BoSyncLock);
                if (NT_SUCCESS(st)) st = STATUS_NO_MEMORY;
                break;
            }
            bo->UserVa = uva;
            bo->OwnerProcess = PsGetCurrentProcess();
            bo->MapRefCount = 1UL;
        } else {
            bo->MapRefCount++;
        }
        outMap->UserVa = (ULONGLONG)(ULONG_PTR)bo->UserVa;
        outMap->Size = bo->Size;
        WdfWaitLockRelease(ctx->BoSyncLock);
        infoBytes = sizeof(MT6899_GPU_BO_MAP_OUT);
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_BO_UNMAP_CPU: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_HANDLE_IN inH = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_HANDLE_IN), (PVOID *)&inH, NULL);
        if (!NT_SUCCESS(st)) break;
        if (inH->Handle == 0UL || inH->Handle > MAX_BO_PER_CLIENT) { st = STATUS_INVALID_HANDLE; break; }
        WdfWaitLockAcquire(ctx->BoSyncLock, NULL);
        PGPU_BO bo = &cli->Bos[inH->Handle - 1UL];
        if (!bo->InUse || !bo->Mdl) {
            WdfWaitLockRelease(ctx->BoSyncLock);
            st = STATUS_INVALID_HANDLE;
            break;
        }
        if (bo->MapRefCount > 0UL) bo->MapRefCount--;
        if (bo->MapRefCount == 0UL && bo->UserVa && bo->Mdl && bo->OwnerProcess == PsGetCurrentProcess()) {
            MmUnmapLockedPages(bo->UserVa, bo->Mdl);
            bo->UserVa = NULL;
        }
        WdfWaitLockRelease(ctx->BoSyncLock);
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_BO_SYNC: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_BO_SYNC_IN inS = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_BO_SYNC_IN), (PVOID *)&inS, NULL);
        if (!NT_SUCCESS(st)) break;
        if (inS->OpCount > MT6899_MAX_SYNC_OPS) {
            st = STATUS_INVALID_PARAMETER;
            break;
        }
        WdfWaitLockAcquire(ctx->BoSyncLock, NULL);
        st = STATUS_SUCCESS;
        for (ULONG i = 0; i < inS->OpCount; i++) {
            const MT6899_GPU_BO_SYNC_OP *op = &inS->Ops[i];
            if (op->BoHandle < 1UL || op->BoHandle > MAX_BO_PER_CLIENT) {
                st = STATUS_INVALID_HANDLE;
                break;
            }
            PGPU_BO bo = &cli->Bos[op->BoHandle - 1UL];
            if (!bo->InUse || !bo->Mdl || (bo->Flags & MT6899_BO_FLAG_CACHED) == 0UL)
                continue;
            if (op->Offset >= bo->Size)
                continue;
            ULONGLONG len = op->Size;
            if (len == 0ULL || len > (bo->Size - op->Offset))
                len = bo->Size - op->Offset;
            NTSTATUS mst = GpuEnsureBoKernelVaLocked(bo);
            if (!NT_SUCCESS(mst)) {
                st = mst;
                break;
            }
            GpuCacheSyncKernelRange((PUCHAR)bo->KernelVa + op->Offset, len, op->Type);
        }
        WdfWaitLockRelease(ctx->BoSyncLock);
        infoBytes = 0;
        break;
    }

    case IOCTL_MT6899GPU_VM_CREATE: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_VM_CREATE_OUT outVm = NULL;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_VM_CREATE_OUT), (PVOID *)&outVm, NULL);
        if (!NT_SUCCESS(st)) break;

        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        st = GpuEnsureRuntimeReadyLocked(ctx);
        if (!NT_SUCCESS(st)) { WdfWaitLockRelease(ctx->RuntimeLock); break; }

        ULONG idx = MAX_VM_SLOTS;
        for (ULONG i = 0; i < MAX_VM_SLOTS; i++) {
            if (!ctx->Vms[i].InUse) { idx = i; break; }
        }
        if (idx == MAX_VM_SLOTS) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }

        PHYSICAL_ADDRESS lowAddr, highAddr, boundary;
        lowAddr.QuadPart = 0;
        highAddr.QuadPart = 0x0000FFFFFFFFFFFFLL;
        boundary.QuadPart = 0;
        ULONG ptArenaSize = VM_PT_ARENA_SIZE_LARGE;
        PUCHAR ptVa = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(
            ptArenaSize, lowAddr, highAddr, boundary, MmWriteCombined);
        if (!ptVa) {
            ptArenaSize = VM_PT_ARENA_SIZE;
            ptVa = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(
                ptArenaSize, lowAddr, highAddr, boundary, MmWriteCombined);
        }
        if (!ptVa) {
            GpuLog("ERROR: VM_CREATE PT arena alloc failed");
            WdfWaitLockRelease(ctx->RuntimeLock);
            GpuLogFlushToFile();
            st = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        RtlZeroMemory(ptVa, ptArenaSize);

        PGPU_VM vm = &ctx->Vms[idx];
        vm->InUse = TRUE;
        vm->AsNum = idx + 1UL;
        vm->Owner = cli;
        vm->PtArena.BaseVa = ptVa;
        vm->PtArena.BasePhys = (ULONGLONG)MmGetPhysicalAddress(ptVa).QuadPart;
        vm->PtArena.Size = ptArenaSize;
        vm->PtArena.TotalPages = ptArenaSize / 0x1000UL;
        vm->PtArena.UsedPages = 1UL; // page 0 = L0
        vm->L0Phys = vm->PtArena.BasePhys;

        st = MaliConfigureAs(ctx->MaliBase, vm->AsNum, vm->L0Phys);
        if (!NT_SUCCESS(st)) {
            GpuDestroyVmLocked(ctx, vm);
            WdfWaitLockRelease(ctx->RuntimeLock);
            break;
        }

        outVm->VmId = vm->AsNum;
        outVm->AsNum = vm->AsNum;
        infoBytes = sizeof(MT6899_GPU_VM_CREATE_OUT);
        WdfWaitLockRelease(ctx->RuntimeLock);
        GpuLog("VM_CREATE vmId=%u asNum=%u L0=0x%I64X ptMB=%u", vm->AsNum, vm->AsNum, vm->L0Phys, ptArenaSize >> 20);
        break;
    }

    case IOCTL_MT6899GPU_VM_DESTROY: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_HANDLE_IN inH = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_HANDLE_IN), (PVOID *)&inH, NULL);
        if (!NT_SUCCESS(st)) break;
        if (inH->Handle < 1UL || inH->Handle > MAX_VM_SLOTS) { st = STATUS_INVALID_HANDLE; break; }
        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        PGPU_VM vm = &ctx->Vms[inH->Handle - 1UL];
        if (!vm->InUse || vm->Owner != cli) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_INVALID_HANDLE;
            break;
        }
        GpuDestroyVmLocked(ctx, vm);
        WdfWaitLockRelease(ctx->RuntimeLock);
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_VM_BIND: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_VM_BIND_IN inB = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_VM_BIND_IN), (PVOID *)&inB, NULL);
        if (!NT_SUCCESS(st)) break;
        if (inB->VmId < 1UL || inB->VmId > MAX_VM_SLOTS ||
            inB->Size == 0ULL || (inB->Size & 0xFFFULL) != 0ULL ||
            (inB->GpuVa & 0xFFFULL) != 0ULL || inB->GpuVa >= USER_MAX_GPU_VA ||
            inB->Size > (USER_MAX_GPU_VA - inB->GpuVa)) {
            st = STATUS_INVALID_PARAMETER;
            break;
        }

        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        PGPU_VM vm = &ctx->Vms[inB->VmId - 1UL];
        if (!vm->InUse || vm->Owner != cli) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_INVALID_HANDLE;
            break;
        }

        ULONG numPages = (ULONG)(inB->Size >> 12);
        if (inB->Op == MT6899_VM_OP_MAP) {
            if (inB->BoHandle == 0UL || inB->BoHandle > MAX_BO_PER_CLIENT || (inB->BoOffset & 0xFFFULL) != 0ULL) {
                WdfWaitLockRelease(ctx->RuntimeLock);
                st = STATUS_INVALID_PARAMETER;
                break;
            }
            WdfWaitLockAcquire(ctx->BoSyncLock, NULL);
            PGPU_BO bo = &cli->Bos[inB->BoHandle - 1UL];
            if (!bo->InUse || !bo->Mdl || inB->BoOffset > bo->Size || inB->Size > (bo->Size - inB->BoOffset)) {
                WdfWaitLockRelease(ctx->BoSyncLock);
                WdfWaitLockRelease(ctx->RuntimeLock);
                st = STATUS_INVALID_PARAMETER;
                break;
            }
            PPFN_NUMBER pfns = MmGetMdlPfnArray(bo->Mdl);
            ULONG startPg = (ULONG)(inB->BoOffset >> 12);
            ULONGLONG pteAttr = VmFlagsToPteAttr(inB->Flags);
            st = STATUS_SUCCESS;
            for (ULONG pg = 0; pg < numPages; pg++) {
                ULONGLONG pa = ((ULONGLONG)pfns[startPg + pg]) << 12;
                st = LpaeMapPage(&vm->PtArena, vm->L0Phys, inB->GpuVa + ((ULONGLONG)pg << 12), pa, pteAttr);
                if (!NT_SUCCESS(st)) {
                    GpuLog("ERROR: VM_BIND LpaeMapPage fail st=0x%08X vm=%u va=0x%I64X sz=0x%I64X used=%u/%u",
                        st, inB->VmId, inB->GpuVa, inB->Size, vm->PtArena.UsedPages, vm->PtArena.TotalPages);
                    break;
                }
            }
            WdfWaitLockRelease(ctx->BoSyncLock);
        } else if (inB->Op == MT6899_VM_OP_UNMAP) {
            for (ULONG pg = 0; pg < numPages; pg++) {
                LpaeUnmapPage(&vm->PtArena, vm->L0Phys, inB->GpuVa + ((ULONGLONG)pg << 12));
            }
            st = STATUS_SUCCESS;
        } else {
            st = STATUS_INVALID_PARAMETER;
        }

        if (NT_SUCCESS(st) && ctx->PoweredOn && ctx->MaliBase) {
            MaliFlushAsTlb(ctx->MaliBase, vm->AsNum);
        }
        WdfWaitLockRelease(ctx->RuntimeLock);
        if (!NT_SUCCESS(st)) {
            GpuLogFlushToFile();
        }
        break;
    }

    case IOCTL_MT6899GPU_GROUP_CREATE: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_GROUP_CREATE_IN inG = NULL;
        PMT6899_GPU_GROUP_CREATE_OUT outG = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_GROUP_CREATE_IN), (PVOID *)&inG, NULL);
        if (!NT_SUCCESS(st)) break;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_GROUP_CREATE_OUT), (PVOID *)&outG, NULL);
        if (!NT_SUCCESS(st)) break;
        ULONG qCount = inG->QueueCount;
        if (qCount == 0UL) qCount = 1UL;
        if (inG->VmId < 1UL || inG->VmId > MAX_VM_SLOTS || qCount > MAX_QUEUES_PER_GROUP) {
            st = STATUS_INVALID_PARAMETER;
            break;
        }

        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        st = GpuEnsureRuntimeReadyLocked(ctx);
        if (!NT_SUCCESS(st)) { WdfWaitLockRelease(ctx->RuntimeLock); break; }

        PGPU_VM vm = &ctx->Vms[inG->VmId - 1UL];
        if (!vm->InUse || vm->Owner != cli) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_INVALID_HANDLE;
            break;
        }

        ULONG slot = MAX_CSG_SLOTS;
        for (ULONG s = 0; s < MAX_CSG_SLOTS; s++) {
            if (!ctx->Groups[s].InUse) { slot = s; break; }
        }
        if (slot == MAX_CSG_SLOTS) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }

        ULONG csgCapsOff = 0x1000UL + (slot * ctx->GlbGroupStride);
        ULONG csgInVa  = *(volatile ULONG *)(ctx->SharedVa + csgCapsOff + 0x04UL);
        ULONG csgOutVa = *(volatile ULONG *)(ctx->SharedVa + csgCapsOff + 0x08UL);
        if (!IsSharedVaValid(csgInVa, 0x80) || !IsSharedVaValid(csgOutVa, 0x40)) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_INVALID_IMAGE_FORMAT;
            break;
        }

        PGPU_GROUP grp = &ctx->Groups[slot];
        RtlZeroMemory(grp, sizeof(*grp));
        grp->InUse = TRUE;
        grp->CsgSlot = slot;
        grp->VmId = vm->AsNum;
        grp->Priority = inG->Priority;
        grp->QueueCount = qCount;
        grp->Owner = cli;
        grp->CsgIn  = ctx->SharedVa + (csgInVa  - (ULONG)CSF_SHARED_VA_BASE);
        grp->CsgOut = ctx->SharedVa + (csgOutVa - (ULONG)CSF_SHARED_VA_BASE);
        ctx->ActiveGroupCount++;

        PHYSICAL_ADDRESS lowAddr, highAddr, boundary;
        lowAddr.QuadPart = 0;
        highAddr.QuadPart = 0x0000FFFFFFFFFFFFLL;
        boundary.QuadPart = 0;

        ULONG dbMask = 0UL;
        st = STATUS_SUCCESS;
        for (ULONG qi = 0; qi < qCount; qi++) {
            ULONG csiOff = csgCapsOff + 0x40UL + (qi * 0x0CUL);
            ULONG csiInVa  = *(volatile ULONG *)(ctx->SharedVa + csiOff + 0x04UL);
            ULONG csiOutVa = *(volatile ULONG *)(ctx->SharedVa + csiOff + 0x08UL);
            if (!IsSharedVaValid(csiInVa, 0x60) || !IsSharedVaValid(csiOutVa, 0x40)) {
                GpuLog("ERROR: invalid CSI[%u] VA inVa=0x%08X outVa=0x%08X (csgCapsOff=0x%X)",
                    qi, csiInVa, csiOutVa, csgCapsOff);
                st = STATUS_INVALID_IMAGE_FORMAT;
                break;
            }
            PUCHAR rfVa = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(CSI_RING_FENCE_BYTES, lowAddr, highAddr, boundary, MmWriteCombined);
            if (!rfVa) { st = STATUS_INSUFFICIENT_RESOURCES; break; }
            RtlZeroMemory(rfVa, CSI_RING_FENCE_BYTES);
            ULONGLONG rfPhys = (ULONGLONG)MmGetPhysicalAddress(rfVa).QuadPart;

            PGPU_QUEUE q = &grp->Queues[qi];
            q->DbSlot = 1UL + (slot * MAX_QUEUES_PER_GROUP) + qi;
            q->RingFenceVa = rfVa;
            q->RingFencePhys = rfPhys;
            q->RingGpuVa = KERNEL_CSI_VA_BASE + ((ULONGLONG)slot * 0x40000ULL) + ((ULONGLONG)qi * 0x8000ULL);
            q->FenceGpuVa = q->RingGpuVa + CSI_RING_BYTES;
            q->CsiIn  = ctx->SharedVa + (csiInVa  - (ULONG)CSF_SHARED_VA_BASE);
            q->CsiOut = ctx->SharedVa + (csiOutVa - (ULONG)CSF_SHARED_VA_BASE);
            q->CsUserIn  = ctx->SlotUserInVa[slot][qi];
            q->CsUserOut = ctx->SlotUserOutVa[slot][qi];
            q->RingInsert = 0ULL;
            q->NextFence = 0ULL;

            for (ULONG pg = 0; NT_SUCCESS(st) && pg < CSI_RING_PAGES; pg++) {
                st = LpaeMapPage(&vm->PtArena, vm->L0Phys,
                    q->RingGpuVa + ((ULONGLONG)pg << 12),
                    rfPhys + ((ULONGLONG)pg << 12), MALI_PTE_RW_UNCACHED);
            }
            if (NT_SUCCESS(st)) {
                st = LpaeMapPage(&vm->PtArena, vm->L0Phys, q->FenceGpuVa, rfPhys + CSI_RING_BYTES, MALI_PTE_RW_UNCACHED);
            }
            if (!NT_SUCCESS(st)) break;

            RtlZeroMemory(q->CsUserIn, 0x1000UL);
            RtlZeroMemory(q->CsUserOut, 0x1000UL);

            *(volatile ULONGLONG *)(q->CsiIn + 0x10UL) = q->RingGpuVa;
            *(volatile ULONG *)(q->CsiIn + 0x18UL)     = CSI_RING_BYTES;
            *(volatile ULONGLONG *)(q->CsiIn + 0x30UL) = AS0_VA_CS_USER_IN(slot, qi);
            *(volatile ULONGLONG *)(q->CsiIn + 0x38UL) = AS0_VA_CS_USER_OUT(slot, qi);
            *(volatile ULONG *)(q->CsiIn + 0x04UL)     = (q->DbSlot << 8);
            *(volatile ULONG *)(q->CsiIn + 0x08UL)     = 0xFFFFFFFFUL;
            *(volatile ULONG *)(q->CsiIn + 0x00UL)     = CS_REQ_START;
            dbMask |= (1UL << qi);
        }
        if (!NT_SUCCESS(st)) {
            GpuTeardownGroupHwLocked(ctx, grp);
            WdfWaitLockRelease(ctx->RuntimeLock);
            break;
        }
        MaliFlushAsTlb(ctx->MaliBase, vm->AsNum);

        ULONG csgDbAck = *(volatile ULONG *)(grp->CsgOut + 0x08UL);
        ULONG csgDbReq = *(volatile ULONG *)(grp->CsgIn + 0x08UL);
        *(volatile ULONG *)(grp->CsgIn + 0x08UL) = (csgDbReq & ~dbMask) | ((~csgDbAck) & dbMask);

        ULONG compMask = (ULONG)((inG->ComputeCoreMask != 0ULL ? inG->ComputeCoreMask : (ULONGLONG)ctx->FusedShaderMask) & (ULONGLONG)ctx->FusedShaderMask);
        ULONG fragMask = (ULONG)((inG->FragmentCoreMask != 0ULL ? inG->FragmentCoreMask : (ULONGLONG)ctx->FusedShaderMask) & (ULONGLONG)ctx->FusedShaderMask);
        if (compMask == 0UL) compMask = ctx->FusedShaderMask;
        if (fragMask == 0UL) fragMask = ctx->FusedShaderMask;

        *(volatile ULONG *)(grp->CsgIn + 0x20UL)     = compMask;
        *(volatile ULONG *)(grp->CsgIn + 0x24UL)     = 0UL;
        *(volatile ULONG *)(grp->CsgIn + 0x28UL)     = fragMask;
        *(volatile ULONG *)(grp->CsgIn + 0x2CUL)     = 0UL;
        *(volatile ULONG *)(grp->CsgIn + 0x30UL)     = 1UL;
        *(volatile ULONG *)(grp->CsgIn + 0x34UL)     = (7UL | (7UL << 8) | (1UL << 16) | ((inG->Priority & 0xFUL) << 28));
        *(volatile ULONGLONG *)(grp->CsgIn + 0x40UL) = AS0_VA_CSG_SUSPEND(slot);
        *(volatile ULONGLONG *)(grp->CsgIn + 0x48UL) = AS0_VA_CSG_PROTM_SUSPEND(slot);
        *(volatile ULONG *)(grp->CsgIn + 0x50UL)     = vm->AsNum;
        *(volatile ULONG *)(grp->CsgIn + 0x54UL)     = 0UL;
        *(volatile ULONG *)(grp->CsgIn + 0x04UL)     = 0xFFFFFFFFUL;

        ULONG csgAck = *(volatile ULONG *)(grp->CsgOut + 0x00UL);
        *(volatile ULONG *)(grp->CsgIn + 0x00UL) = CSG_REQ_START | ((~csgAck) & CSG_REQ_EP_CFG_BIT);

        ULONG gdbBit = 1UL << slot;
        ULONG gdbAck = *(volatile ULONG *)(ctx->GlbOutput + GLB_DB_ACK);
        ULONG gdbReq = *(volatile ULONG *)(ctx->GlbInput + GLB_DB_REQ);
        *(volatile ULONG *)(ctx->GlbInput + GLB_DB_REQ) = (gdbReq & ~gdbBit) | ((~gdbAck) & gdbBit);
        RingDoorbell(ctx->MaliBase, 0);

        BOOLEAN ok = FALSE;
        for (ULONG i = 0; i < 500; i++) {
            GpuDmaBarrier();
            BOOLEAN allStarted = ((*(volatile ULONG *)(grp->CsgOut + 0x00UL) & 7UL) == CSG_REQ_START);
            for (ULONG qi = 0; allStarted && qi < qCount; qi++) {
                if ((*(volatile ULONG *)(grp->Queues[qi].CsiOut + 0x00UL) & 7UL) != CS_REQ_START) {
                    allStarted = FALSE;
                }
            }
            if (allStarted) { ok = TRUE; break; }
            GpuDelayMs(1);
        }
        if (!ok) {
            GpuLog("ERROR: GROUP_CREATE slot=%u qCount=%u start timeout csgAck=0x%08X",
                slot, qCount, *(volatile ULONG *)(grp->CsgOut));
            for (ULONG qi = 0; qi < qCount; qi++) {
                GpuLog("  CSI[%u] ack=0x%08X", qi, *(volatile ULONG *)(grp->Queues[qi].CsiOut));
            }
            GpuTeardownGroupHwLocked(ctx, grp);
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_IO_TIMEOUT;
            break;
        }

        outG->GroupHandle = slot + 1UL;
        outG->CsgSlot = slot;
        outG->AsNum = vm->AsNum;
        outG->QueueCount = qCount;
        infoBytes = sizeof(MT6899_GPU_GROUP_CREATE_OUT);
        WdfWaitLockRelease(ctx->RuntimeLock);
        GpuLog("GROUP_CREATE handle=%u slot=%u qCount=%u as=%u mask=0x%X",
            outG->GroupHandle, slot, qCount, vm->AsNum, compMask);
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_GROUP_DESTROY: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_HANDLE_IN inH = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_HANDLE_IN), (PVOID *)&inH, NULL);
        if (!NT_SUCCESS(st)) break;
        if (inH->Handle < 1UL || inH->Handle > MAX_CSG_SLOTS) { st = STATUS_INVALID_HANDLE; break; }
        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        PGPU_GROUP grp = &ctx->Groups[inH->Handle - 1UL];
        if (!grp->InUse || grp->Owner != cli) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_INVALID_HANDLE;
            break;
        }
        GpuTeardownGroupHwLocked(ctx, grp);
        WdfWaitLockRelease(ctx->RuntimeLock);
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_GROUP_SUBMIT: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_GROUP_SUBMIT_IN inS = NULL;
        PMT6899_GPU_GROUP_SUBMIT_OUT outS = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_GROUP_SUBMIT_IN), (PVOID *)&inS, NULL);
        if (!NT_SUCCESS(st)) break;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_GROUP_SUBMIT_OUT), (PVOID *)&outS, NULL);
        if (!NT_SUCCESS(st)) break;

        if (inS->GroupHandle < 1UL || inS->GroupHandle > MAX_CSG_SLOTS ||
            inS->QueueIdx >= MAX_QUEUES_PER_GROUP ||
            inS->StreamSize == 0UL || (inS->StreamSize & 7UL) != 0UL ||
            (inS->StreamGpuVa & 7ULL) != 0ULL) {
            st = STATUS_INVALID_PARAMETER;
            break;
        }
        ULONG timeoutMs = inS->TimeoutMs;
        if (timeoutMs == 0UL) timeoutMs = 2000UL;
        if (timeoutMs > 5000UL) timeoutMs = 5000UL;

        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        PGPU_GROUP grp = &ctx->Groups[inS->GroupHandle - 1UL];
        if (!grp->InUse || grp->Owner != cli || !ctx->McuRunning || inS->QueueIdx >= grp->QueueCount) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_INVALID_HANDLE;
            break;
        }

        PGPU_QUEUE q = &grp->Queues[inS->QueueIdx];
        ULONGLONG nextSeq = ++q->NextFence;
        ULONG ringOff = (ULONG)(q->RingInsert & CSI_RING_OFF_MASK);
        volatile ULONGLONG *pkt = (volatile ULONGLONG *)(q->RingFenceVa + ringOff);
        pkt[0] = CsfMove48(124, inS->StreamGpuVa);
        pkt[1] = CsfMove32(126, inS->StreamSize);
        pkt[2] = CsfCall(124, 126);
        pkt[3] = CsfWait(0xFFFFU);
        pkt[4] = CsfMove32(126, 0UL);
        pkt[5] = CsfFlushCache2(3, 3, 2, 0x0000U, 126, 0);
        pkt[6] = CsfMove48(124, q->FenceGpuVa);
        pkt[7] = CsfMove32(126, (ULONG)(nextSeq & 0xFFFFFFFFULL));
        pkt[8] = CsfMove32(127, (ULONG)(nextSeq >> 32));
        pkt[9] = CsfSyncSet64(0, 0, 124, 126, 0x0000U, 0, 0);
        for (ULONG ni = 10; ni < 16; ni++) pkt[ni] = CsfNop();

        q->RingInsert += 128ULL;
        q->RingEndAtSeq[nextSeq & 127ULL] = q->RingInsert;
        *(volatile ULONGLONG *)(q->CsUserIn + 0x00UL) = q->RingInsert;
        RingDoorbell(ctx->MaliBase, q->DbSlot);
        WdfWaitLockRelease(ctx->RuntimeLock);

        ULONGLONG targetFence[MAX_QUEUES_PER_GROUP] = { 0, 0, 0, 0 };
        targetFence[inS->QueueIdx] = nextSeq;
        ULONG completed = 0UL;
        st = GpuWaitGroupFences(ctx, cli, inS->GroupHandle, (1UL << inS->QueueIdx), targetFence, timeoutMs,
            "GROUP_SUBMIT", 1UL, &completed, &outS->AsFaultStatus, &outS->AsFaultAddr, &outS->ElapsedUs,
            inS->QueueIdx, &outS->FenceValue, &outS->CsExtract);
        outS->Reserved = 0;
        infoBytes = sizeof(MT6899_GPU_GROUP_SUBMIT_OUT);
        break;
    }

    case IOCTL_MT6899GPU_GROUP_GET_STATE: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_HANDLE_IN inH = NULL;
        PMT6899_GPU_GROUP_STATE_OUT outSt = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_HANDLE_IN), (PVOID *)&inH, NULL);
        if (!NT_SUCCESS(st)) break;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_GROUP_STATE_OUT), (PVOID *)&outSt, NULL);
        if (!NT_SUCCESS(st)) break;
        if (inH->Handle < 1UL || inH->Handle > MAX_CSG_SLOTS) { st = STATUS_INVALID_HANDLE; break; }

        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        PGPU_GROUP grp = &ctx->Groups[inH->Handle - 1UL];
        if (!grp->InUse || grp->Owner != cli) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_INVALID_HANDLE;
            break;
        }
        ULONG asBase = MALI_AS_BASE(grp->VmId);
        outSt->StateFlags = grp->StateFlags;
        outSt->FatalQueues = grp->FatalQueues;
        outSt->AsFaultStatus = (ctx->PoweredOn && ctx->MaliBase) ? RegRead32(ctx->MaliBase, asBase + MALI_AS_FAULTSTATUS) : 0UL;
        outSt->Reserved = 0;
        outSt->AsFaultAddr = (ctx->PoweredOn && ctx->MaliBase) ? RegRead64(ctx->MaliBase, asBase + MALI_AS_FAULTADDRESS) : 0ULL;
        WdfWaitLockRelease(ctx->RuntimeLock);
        infoBytes = sizeof(MT6899_GPU_GROUP_STATE_OUT);
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_GET_TIMESTAMP: {
        PMT6899_GPU_TIMESTAMP_OUT outTs = NULL;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_TIMESTAMP_OUT), (PVOID *)&outTs, NULL);
        if (!NT_SUCCESS(st)) break;
        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        if (!ctx->PoweredOn || !ctx->MaliBase) {
            st = GpuEnsureRuntimeReadyLocked(ctx);
            if (!NT_SUCCESS(st)) { WdfWaitLockRelease(ctx->RuntimeLock); break; }
        }
        outTs->GpuTimestamp = RegRead64(ctx->MaliBase, MALI_TIMESTAMP_LO);
        outTs->CycleCount = RegRead64(ctx->MaliBase, MALI_CYCLE_COUNT_LO);
        outTs->TimestampFreqHz = ctx->Props.TimestampFreqHz ? ctx->Props.TimestampFreqHz : 13000000ULL;
        WdfWaitLockRelease(ctx->RuntimeLock);
        infoBytes = sizeof(MT6899_GPU_TIMESTAMP_OUT);
        st = STATUS_SUCCESS;
        break;
    }

    case IOCTL_MT6899GPU_GROUP_SUBMIT_BATCH:
    case IOCTL_MT6899GPU_GROUP_SUBMIT_ASYNC:
    case IOCTL_MT6899GPU_GROUP_SUBMIT_ASYNC2: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        BOOLEAN isAsync2 = (IoControlCode == IOCTL_MT6899GPU_GROUP_SUBMIT_ASYNC2);
        BOOLEAN isAsync = isAsync2 || (IoControlCode == IOCTL_MT6899GPU_GROUP_SUBMIT_ASYNC);
        PMT6899_GPU_GROUP_SUBMIT_BATCH_OUT outB = NULL;
        PMT6899_GPU_GROUP_SUBMIT_ASYNC_OUT outA = NULL;
        ULONG groupHandle = 0UL;
        ULONG entryCount = 0UL;
        ULONG flags = 0UL;
        ULONG timeoutMs = 0UL;
        ULONG waitMask = 0UL;
        ULONGLONG waitFence[MAX_QUEUES_PER_GROUP] = { 0, 0, 0, 0 };
        MT6899_GPU_BATCH_ENTRY savedEntries[MT6899_MAX_BATCH_ENTRIES];

        if (isAsync2) {
            PMT6899_GPU_GROUP_SUBMIT_ASYNC2_IN inA2 = NULL;
            st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_GROUP_SUBMIT_ASYNC2_IN), (PVOID *)&inA2, NULL);
            if (!NT_SUCCESS(st)) break;
            st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_GROUP_SUBMIT_ASYNC_OUT), (PVOID *)&outA, NULL);
            if (!NT_SUCCESS(st)) break;
            groupHandle = inA2->GroupHandle;
            entryCount = inA2->EntryCount;
            flags = inA2->Flags;
            timeoutMs = inA2->TimeoutMs;
            waitMask = inA2->WaitMask;
            for (ULONG qi = 0; qi < MAX_QUEUES_PER_GROUP; qi++) {
                waitFence[qi] = inA2->WaitFence[qi];
            }
            if (entryCount > 0UL && entryCount <= MT6899_MAX_BATCH_ENTRIES) {
                for (ULONG i = 0; i < entryCount; i++) savedEntries[i] = inA2->Entries[i];
            }
        } else {
            PMT6899_GPU_GROUP_SUBMIT_BATCH_IN inB = NULL;
            st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_GROUP_SUBMIT_BATCH_IN), (PVOID *)&inB, NULL);
            if (!NT_SUCCESS(st)) break;
            if (isAsync) {
                st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_GROUP_SUBMIT_ASYNC_OUT), (PVOID *)&outA, NULL);
            } else {
                st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_GROUP_SUBMIT_BATCH_OUT), (PVOID *)&outB, NULL);
            }
            if (!NT_SUCCESS(st)) break;
            groupHandle = inB->GroupHandle;
            entryCount = inB->EntryCount;
            flags = inB->Flags;
            timeoutMs = inB->TimeoutMs;
            if (entryCount > 0UL && entryCount <= MT6899_MAX_BATCH_ENTRIES) {
                for (ULONG i = 0; i < entryCount; i++) savedEntries[i] = inB->Entries[i];
            }
        }

        if (groupHandle < 1UL || groupHandle > MAX_CSG_SLOTS ||
            entryCount == 0UL || entryCount > MT6899_MAX_BATCH_ENTRIES) {
            st = STATUS_INVALID_PARAMETER;
            break;
        }
        if (timeoutMs == 0UL) timeoutMs = 5000UL;
        if (timeoutMs > 15000UL) timeoutMs = 15000UL;

        ULONG addCnt[MAX_QUEUES_PER_GROUP] = { 0, 0, 0, 0 };
        ULONG lastEntryForQueue[MAX_QUEUES_PER_GROUP];
        for (ULONG qi = 0; qi < MAX_QUEUES_PER_GROUP; qi++) lastEntryForQueue[qi] = entryCount;
        ULONG batchTouchedMask = 0UL;
        BOOLEAN badEntry = FALSE;
        for (ULONG i = 0; i < entryCount; i++) {
            if (savedEntries[i].QueueIdx >= MAX_QUEUES_PER_GROUP ||
                savedEntries[i].StreamSize == 0UL || (savedEntries[i].StreamSize & 7UL) != 0UL ||
                (savedEntries[i].StreamGpuVa & 7ULL) != 0ULL) {
                badEntry = TRUE;
                break;
            }
            addCnt[savedEntries[i].QueueIdx]++;
            lastEntryForQueue[savedEntries[i].QueueIdx] = i;
            batchTouchedMask |= (1UL << savedEntries[i].QueueIdx);
        }
        if (badEntry) {
            st = STATUS_INVALID_PARAMETER;
            break;
        }

        LARGE_INTEGER freq;
        LARGE_INTEGER t0 = KeQueryPerformanceCounter(&freq);
        ULONGLONG timeoutTicks = (freq.QuadPart > 0)
            ? (((ULONGLONG)timeoutMs * (ULONGLONG)freq.QuadPart) / 1000ULL)
            : ((ULONGLONG)timeoutMs * 10000ULL);
        KEVENT ringEv;
        PEX_TIMER ringTmr = NULL;
        BOOLEAN ringTmrInit = FALSE;

        WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
        PGPU_GROUP grp = &ctx->Groups[groupHandle - 1UL];
        if (!grp->InUse || grp->Owner != cli || !ctx->McuRunning) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_INVALID_HANDLE;
            break;
        }
        for (ULONG i = 0; i < entryCount; i++) {
            if (savedEntries[i].QueueIdx >= grp->QueueCount) {
                badEntry = TRUE;
                break;
            }
        }
        for (ULONG pj = 0; !badEntry && pj < MAX_QUEUES_PER_GROUP; pj++) {
            if ((waitMask & (1UL << pj)) != 0UL) {
                if (pj >= grp->QueueCount || waitFence[pj] > grp->Queues[pj].NextFence) {
                    badEntry = TRUE;
                    break;
                }
            }
        }
        if (badEntry) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            st = STATUS_INVALID_PARAMETER;
            break;
        }

        // Ring backpressure: ensure all touched queues have room within the 128-slot ring
        ULONG extraPkt = (waitMask != 0UL) ? 1UL : 0UL;
        BOOLEAN ringTimedOut = FALSE;
        for (;;) {
            BOOLEAN ringFull = FALSE;
            GpuDmaBarrier();
            for (ULONG qi = 0; qi < grp->QueueCount; qi++) {
                if (addCnt[qi] > 0UL) {
                    PGPU_QUEUE q = &grp->Queues[qi];
                    ULONGLONG doneSeq = *(volatile ULONGLONG *)(q->RingFenceVa + CSI_RING_BYTES);
                    ULONGLONG doneRing = (doneSeq == 0ULL) ? 0ULL : q->RingEndAtSeq[doneSeq & 127ULL];
                    ULONGLONG usedSlots = (q->RingInsert >= doneRing) ? ((q->RingInsert - doneRing) >> 7) : 128ULL;
                    if ((q->NextFence - doneSeq) + (ULONGLONG)addCnt[qi] >= 112ULL ||
                        usedSlots + (ULONGLONG)addCnt[qi] + (ULONGLONG)extraPkt >= 112ULL) {
                        ringFull = TRUE;
                        break;
                    }
                }
            }
            if (!ringFull) break;

            LARGE_INTEGER now = KeQueryPerformanceCounter(NULL);
            if ((ULONGLONG)(now.QuadPart - t0.QuadPart) >= timeoutTicks) {
                ringTimedOut = TRUE;
                break;
            }
            WdfWaitLockRelease(ctx->RuntimeLock);
            if (!ringTmrInit) {
                KeInitializeEvent(&ringEv, SynchronizationEvent, FALSE);
                ringTmr = ExAllocateTimer(GpuWaitTimerCb, &ringEv, EX_TIMER_HIGH_RESOLUTION);
                ringTmrInit = TRUE;
            }
            KeClearEvent(&ringEv);
            if (ringTmr) {
                ExSetTimer(ringTmr, -2500LL, 0, NULL);
                KeWaitForSingleObject(&ringEv, Executive, KernelMode, FALSE, NULL);
            } else {
                GpuDelayMs(1);
            }
            WdfWaitLockAcquire(ctx->RuntimeLock, NULL);
            grp = &ctx->Groups[groupHandle - 1UL];
            if (!grp->InUse || grp->Owner != cli || !ctx->McuRunning) {
                WdfWaitLockRelease(ctx->RuntimeLock);
                if (ringTmr) ExDeleteTimer(ringTmr, TRUE, TRUE, NULL);
                st = STATUS_INVALID_HANDLE;
                goto submit_done;
            }
        }

        if (ringTimedOut) {
            WdfWaitLockRelease(ctx->RuntimeLock);
            if (ringTmr) ExDeleteTimer(ringTmr, TRUE, TRUE, NULL);
            GpuLog("ERROR: GROUP_SUBMIT ring backpressure timeout handle=%u entries=%u", groupHandle, entryCount);
            GpuLogFlushToFile();
            st = STATUS_IO_TIMEOUT;
            break;
        }

        // Emit optional GPU-side cross-subqueue CsfSyncWait64 preamble packet before work entries
        if (waitMask != 0UL) {
            for (ULONG qi = 0; qi < grp->QueueCount; qi++) {
                if ((batchTouchedMask & (1UL << qi)) == 0UL) continue;
                ULONG needCnt = 0UL;
                ULONG needQs[MAX_QUEUES_PER_GROUP];
                for (ULONG pj = 0; pj < grp->QueueCount; pj++) {
                    if (pj == qi || (waitMask & (1UL << pj)) == 0UL || waitFence[pj] == 0ULL) continue;
                    ULONGLONG pjDone = *(volatile ULONGLONG *)(grp->Queues[pj].RingFenceVa + CSI_RING_BYTES);
                    if (pjDone < waitFence[pj]) {
                        needQs[needCnt++] = pj;
                    }
                }
                if (needCnt > 0UL && needCnt <= 3UL) {
                    PGPU_QUEUE q = &grp->Queues[qi];
                    ULONG ringOff = (ULONG)(q->RingInsert & CSI_RING_OFF_MASK);
                    volatile ULONGLONG *pkt = (volatile ULONGLONG *)(q->RingFenceVa + ringOff);
                    ULONG k = 0UL;
                    for (ULONG ni = 0; ni < needCnt; ni++) {
                        ULONG pj = needQs[ni];
                        ULONGLONG waitGt = waitFence[pj] - 1ULL;
                        pkt[k++] = CsfMove48(124, grp->Queues[pj].FenceGpuVa);
                        pkt[k++] = CsfMove32(126, (ULONG)(waitGt & 0xFFFFFFFFULL));
                        pkt[k++] = CsfMove32(127, (ULONG)(waitGt >> 32));
                        pkt[k++] = CsfSyncWait64(1, 124, 126, 0);
                    }
                    while (k < 16UL) pkt[k++] = CsfNop();
                    q->RingInsert += 128ULL;
                }
            }
        }

        ULONGLONG targetFence[MAX_QUEUES_PER_GROUP] = { 0, 0, 0, 0 };
        ULONG touchedMask = 0UL;
        for (ULONG i = 0; i < entryCount; i++) {
            const MT6899_GPU_BATCH_ENTRY *e = &savedEntries[i];
            ULONG qi = e->QueueIdx;
            PGPU_QUEUE q = &grp->Queues[qi];
            ULONGLONG nextSeq = ++q->NextFence;
            ULONG ringOff = (ULONG)(q->RingInsert & CSI_RING_OFF_MASK);
            BOOLEAN isLast = (i == lastEntryForQueue[qi]);
            BOOLEAN skipFlush = !isLast ||
                ((qi == 0UL) && ((flags & MT6899_SUBMIT_FLAG_SKIP_VT_FLUSH) != 0UL) &&
                 ((batchTouchedMask & (1UL << 1)) != 0UL));
            volatile ULONGLONG *pkt = (volatile ULONGLONG *)(q->RingFenceVa + ringOff);
            pkt[0] = CsfMove48(124, e->StreamGpuVa);
            pkt[1] = CsfMove32(126, e->StreamSize);
            pkt[2] = CsfCall(124, 126);
            pkt[3] = CsfWait(0xFFFFU);
            if (skipFlush) {
                pkt[4] = CsfNop();
                pkt[5] = CsfNop();
            } else if ((flags & MT6899_SUBMIT_FLAG_CLEAN_ONLY) != 0UL) {
                pkt[4] = CsfMove32(126, 0UL);
                pkt[5] = CsfFlushCache2(1, 1, 0, 0x0000U, 126, 0);
            } else {
                pkt[4] = CsfMove32(126, 0UL);
                pkt[5] = CsfFlushCache2(3, 3, 2, 0x0000U, 126, 0);
            }
            pkt[6] = CsfMove48(124, q->FenceGpuVa);
            pkt[7] = CsfMove32(126, (ULONG)(nextSeq & 0xFFFFFFFFULL));
            pkt[8] = CsfMove32(127, (ULONG)(nextSeq >> 32));
            pkt[9] = CsfSyncSet64(0, 0, 124, 126, 0x0000U, 0, 0);
            for (ULONG ni = 10; ni < 16; ni++) pkt[ni] = CsfNop();
            q->RingInsert += 128ULL;
            q->RingEndAtSeq[nextSeq & 127ULL] = q->RingInsert;
            targetFence[qi] = nextSeq;
            touchedMask |= (1UL << qi);
        }

        GpuDmaBarrier();
        for (ULONG qi = 0; qi < grp->QueueCount; qi++) {
            if ((touchedMask & (1UL << qi)) != 0UL) {
                PGPU_QUEUE q = &grp->Queues[qi];
                *(volatile ULONGLONG *)(q->CsUserIn + 0x00UL) = q->RingInsert;
                RingDoorbell(ctx->MaliBase, q->DbSlot);
            }
        }
        WdfWaitLockRelease(ctx->RuntimeLock);
        if (ringTmr) {
            ExDeleteTimer(ringTmr, TRUE, TRUE, NULL);
            ringTmr = NULL;
        }

        if (isAsync) {
            outA->SubmittedCount = entryCount;
            outA->TouchedMask = touchedMask;
            for (ULONG qi = 0; qi < MAX_QUEUES_PER_GROUP; qi++) {
                outA->TargetFence[qi] = targetFence[qi];
            }
            infoBytes = sizeof(MT6899_GPU_GROUP_SUBMIT_ASYNC_OUT);
            st = STATUS_SUCCESS;
        } else {
            ULONG completed = 0UL;
            st = GpuWaitGroupFences(ctx, cli, groupHandle, touchedMask, targetFence, timeoutMs,
                "GROUP_SUBMIT_BATCH", entryCount, &completed, &outB->AsFaultStatus, &outB->AsFaultAddr,
                &outB->ElapsedUs, MAX_QUEUES_PER_GROUP, NULL, NULL);
            outB->CompletedCount = completed ? entryCount : 0UL;
            infoBytes = sizeof(MT6899_GPU_GROUP_SUBMIT_BATCH_OUT);
        }
    submit_done:
        break;
    }

    case IOCTL_MT6899GPU_GROUP_WAIT: {
        if (!cli) { st = STATUS_INVALID_HANDLE; break; }
        PMT6899_GPU_GROUP_WAIT_IN inW = NULL;
        PMT6899_GPU_GROUP_WAIT_OUT outW = NULL;
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(MT6899_GPU_GROUP_WAIT_IN), (PVOID *)&inW, NULL);
        if (!NT_SUCCESS(st)) break;
        st = WdfRequestRetrieveOutputBuffer(Request, sizeof(MT6899_GPU_GROUP_WAIT_OUT), (PVOID *)&outW, NULL);
        if (!NT_SUCCESS(st)) break;

        if (inW->GroupHandle < 1UL || inW->GroupHandle > MAX_CSG_SLOTS || inW->TouchedMask == 0UL) {
            st = STATUS_INVALID_PARAMETER;
            break;
        }
        ULONG timeoutMs = inW->TimeoutMs;
        if (timeoutMs > 15000UL) timeoutMs = 15000UL;
        ULONGLONG targetFence[MAX_QUEUES_PER_GROUP];
        for (ULONG qi = 0; qi < MAX_QUEUES_PER_GROUP; qi++) {
            targetFence[qi] = inW->TargetFence[qi];
        }
        st = GpuWaitGroupFences(ctx, cli, inW->GroupHandle, inW->TouchedMask, targetFence, timeoutMs,
            "GROUP_WAIT", 0UL, &outW->Completed, &outW->AsFaultStatus, &outW->AsFaultAddr,
            &outW->ElapsedUs, MAX_QUEUES_PER_GROUP, NULL, NULL);
        infoBytes = sizeof(MT6899_GPU_GROUP_WAIT_OUT);
        break;
    }

    default:
        st = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }

    WdfRequestCompleteWithInformation(Request, st, infoBytes);
}

static NTSTATUS GpuEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit
) {
    UNREFERENCED_PARAMETER(Driver);

    UNICODE_STRING devName;
    RtlInitUnicodeString(&devName, MT6899GPU_DEVICE_NAME);
    NTSTATUS st = WdfDeviceInitAssignName(DeviceInit, &devName);
    if (!NT_SUCCESS(st)) return st;

    static const GUID guidDevClassSystem = {
        0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 }
    };
    DECLARE_CONST_UNICODE_STRING(devSddl,
        L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGWGX;;;WD)(A;;GRGWGX;;;RC)(A;;GRGWGX;;;AC)");
    WdfDeviceInitSetDeviceClass(DeviceInit, &guidDevClassSystem);
    st = WdfDeviceInitAssignSDDLString(DeviceInit, &devSddl);
    if (!NT_SUCCESS(st)) return st;

    WDF_PNPPOWER_EVENT_CALLBACKS pnpCb;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnpCb);
    pnpCb.EvtDevicePrepareHardware = GpuEvtPrepareHardware;
    pnpCb.EvtDeviceReleaseHardware = GpuEvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnpCb);

    WDF_FILEOBJECT_CONFIG fileCfg;
    WDF_FILEOBJECT_CONFIG_INIT(&fileCfg, GpuEvtFileCreate, GpuEvtFileClose, GpuEvtFileCleanup);
    WDF_OBJECT_ATTRIBUTES fileAttrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&fileAttrs, GPU_CLIENT_CONTEXT);
    WdfDeviceInitSetFileObjectConfig(DeviceInit, &fileCfg, &fileAttrs);

    WDF_OBJECT_ATTRIBUTES attrs;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attrs, GPU_DEVICE_CONTEXT);

    WDFDEVICE device;
    st = WdfDeviceCreate(&DeviceInit, &attrs, &device);
    if (!NT_SUCCESS(st)) return st;

    PGPU_DEVICE_CONTEXT ctx = GetGpuContext(device);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->WdfDevice = device;

    st = WdfWaitLockCreate(WDF_NO_OBJECT_ATTRIBUTES, &ctx->IpiLock);
    if (!NT_SUCCESS(st)) return st;
    st = WdfWaitLockCreate(WDF_NO_OBJECT_ATTRIBUTES, &ctx->RuntimeLock);
    if (!NT_SUCCESS(st)) return st;
    st = WdfWaitLockCreate(WDF_NO_OBJECT_ATTRIBUTES, &ctx->BoSyncLock);
    if (!NT_SUCCESS(st)) return st;

    UNICODE_STRING symLink;
    RtlInitUnicodeString(&symLink, MT6899GPU_SYMLINK_NAME);
    st = WdfDeviceCreateSymbolicLink(device, &symLink);
    if (!NT_SUCCESS(st)) return st;

    WDF_IO_QUEUE_CONFIG qCfg;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qCfg, WdfIoQueueDispatchParallel);
    qCfg.EvtIoDeviceControl = GpuEvtIoDeviceControl;

    WDF_OBJECT_ATTRIBUTES qAttrs;
    WDF_OBJECT_ATTRIBUTES_INIT(&qAttrs);
    qAttrs.ExecutionLevel = WdfExecutionLevelPassive;

    return WdfIoQueueCreate(device, &qCfg, &qAttrs, WDF_NO_HANDLE);
}

NTSTATUS DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath
) {
    GpuLogInit();
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, GpuEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
