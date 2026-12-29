#pragma once

#ifndef _KERNEL_MODE
#include <windows.h>
#include <winioctl.h>
#endif

#define MT6899GPU_DRIVER_VERSION    0x0002020BUL

#define MT6899GPU_DEVICE_NAME       L"\\Device\\MT6899GPU"
#define MT6899GPU_SYMLINK_NAME      L"\\DosDevices\\MT6899GPU"
#define MT6899GPU_USER_PATH         "\\\\.\\MT6899GPU"

#define MT6899GPU_MALI_REG_LEN      0x00200000UL  // 2 MB: regs + Doorbells 0..23

// Status flags in MT6899_GPU_INFO.Flags and MT6899_GPU_STAGE1B_RESULT.StageFlags
#define MT6899_GPU_FLAG_GPUEB_READY (1UL << 0)
#define MT6899_GPU_FLAG_SHM_INIT_OK (1UL << 1)
#define MT6899_GPU_FLAG_MFG_PWR_ON  (1UL << 2)
#define MT6899_GPU_FLAG_GPU_ID_OK   (1UL << 3)
#define MT6899_GPU_FLAG_RESET_OK    (1UL << 4)
#define MT6899_GPU_FLAG_L2_PWRON_OK (1UL << 5)
#define MT6899_GPU_FLAG_MCU_BOOT_OK (1UL << 6)
#define MT6899_GPU_FLAG_GLB_INIT_OK (1UL << 7)
#define MT6899_GPU_FLAG_GLB_PING_OK (1UL << 8)
#define MT6899_GPU_FLAG_CS_EXEC_OK  (1UL << 9)
#define MT6899_GPU_FLAG_PWR_OFF_OK  (1UL << 10)

// VM bind operations & flags
#define MT6899_VM_OP_MAP            1UL
#define MT6899_VM_OP_UNMAP          2UL

#define MT6899_VM_FLAG_READONLY     (1UL << 0)
#define MT6899_VM_FLAG_NOEXEC       (1UL << 1)
#define MT6899_VM_FLAG_UNCACHED     (1UL << 2)

// BO creation flags & cache sync op types
#define MT6899_BO_FLAG_CACHED           (1UL << 0)
#define MT6899_BO_SYNC_FLUSH            0UL  // CPU -> GPU (dc cvac + dsb sy)
#define MT6899_BO_SYNC_FLUSH_INVALIDATE 1UL  // GPU -> CPU (dc civac + dsb sy)
#define MT6899_MAX_SYNC_OPS             64UL

// Stage 1a/1b diagnostic IOCTLs (backward compatible)
#define IOCTL_MT6899GPU_GET_INFO      CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_POWER_CTRL    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_READ_REG      CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_WRITE_REG     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x803, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_RUN_STAGE1B   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x804, METHOD_BUFFERED, FILE_ANY_ACCESS)

// Stage 2a persistent Panthor-compatible UABI IOCTLs
#define IOCTL_MT6899GPU_DEV_QUERY     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x810, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_SET_OPP       CTL_CODE(FILE_DEVICE_UNKNOWN, 0x811, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_BO_CREATE     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x812, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_BO_DESTROY    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x813, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_BO_MAP_CPU    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x814, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_BO_UNMAP_CPU  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x815, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_VM_CREATE     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x816, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_VM_DESTROY    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x817, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_VM_BIND       CTL_CODE(FILE_DEVICE_UNKNOWN, 0x818, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_CREATE    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x819, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_DESTROY   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81A, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_SUBMIT    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81B, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_GET_STATE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81C, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GET_TIMESTAMP      CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81D, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_SUBMIT_BATCH CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81E, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_BO_SYNC            CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81F, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_SUBMIT_ASYNC  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x820, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_WAIT          CTL_CODE(FILE_DEVICE_UNKNOWN, 0x821, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_SUBMIT_ASYNC2 CTL_CODE(FILE_DEVICE_UNKNOWN, 0x822, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define MT6899_SUBMIT_FLAG_SKIP_VT_FLUSH    (1UL << 0)
#define MT6899_SUBMIT_FLAG_CLEAN_ONLY       (1UL << 1)

#define MT6899_MAX_BATCH_ENTRIES    64UL

typedef struct _MT6899_GPU_INFO {
    ULONG     StructSize;
    ULONG     DriverVersion;
    ULONG     GpuebMagic;
    ULONG     Mfg0PwrConBefore;
    ULONG     Mfg0PwrConAfter;
    ULONG     ShmInitStatus;
    ULONG     PowerOnStatus;
    ULONG     ShmPwrCtrlSupport;
    ULONG     GpuId;
    ULONG     L2Features;
    ULONG     TilerFeatures;
    ULONG     MemFeatures;
    ULONG     MmuFeatures;
    ULONG     AsPresent;
    ULONG     ThreadMaxThreads;
    ULONGLONG ShaderPresent;
    ULONGLONG TilerPresent;
    ULONGLONG L2Present;
    ULONGLONG L2Ready;
    ULONG     McuControl;
    ULONG     McuStatus;
    ULONG     GpuIrqRawstat;
    ULONG     Flags;
} MT6899_GPU_INFO, *PMT6899_GPU_INFO;

typedef struct _MT6899_GPU_REG_WRITE {
    ULONG Offset;
    ULONG Value;
} MT6899_GPU_REG_WRITE, *PMT6899_GPU_REG_WRITE;

typedef struct _MT6899_GPU_STAGE1B_RESULT {
    ULONG     StructSize;
    ULONG     StageFlags;
    LONG      PowerOnReply;
    LONG      PowerOffReply;
    ULONG     GpuId;
    ULONG     ResetIrqRaw;
    ULONGLONG L2Ready;
    ULONG     McuStatusAfterBoot;
    ULONG     JobIrqRawAfterBoot;
    ULONG     GlbVersion;
    ULONG     GlbFeatures;
    ULONG     GlbGroupNum;
    ULONG     GlbGroupStride;
    ULONG     GlbInputVa;
    ULONG     GlbOutputVa;
    ULONG     GlbReqAfterInit;
    ULONG     GlbAckAfterInit;
    ULONG     GlbReqAfterPing;
    ULONG     GlbAckAfterPing;
    ULONG     Csg0SuspendSize;
    ULONG     Csg0AckAfterStart;
    ULONG     Csi0AckAfterStart;
    ULONGLONG CsInsertWritten;
    ULONGLONG CsExtractRead;
    ULONGLONG OutQword0;
    ULONGLONG OutQword2;
    ULONG     As0FaultStatus;
    ULONGLONG As0FaultAddr;
    ULONG     As1FaultStatus;
    ULONGLONG As1FaultAddr;
    ULONG     MmuIrqRaw;
    ULONG     JobIrqRawEnd;
    ULONG     GpuIrqRawEnd;
    ULONG     FwBytesLoaded;
    ULONG     FwSectionsMapped;
    ULONG     FailStep;
    LONG      FailStatus;
} MT6899_GPU_STAGE1B_RESULT, *PMT6899_GPU_STAGE1B_RESULT;

// Stage 2a structs
typedef struct _MT6899_GPU_DEV_PROPS {
    ULONG     StructSize;
    ULONG     GpuId;
    ULONG     GpuRev;
    ULONG     CsfId;
    ULONG     L2Features;
    ULONG     CoreFeatures;
    ULONG     TilerFeatures;
    ULONG     MemFeatures;
    ULONG     MmuFeatures;
    ULONG     ThreadFeatures;
    ULONG     MaxThreads;
    ULONG     ThreadMaxWorkgroupSize;
    ULONG     ThreadMaxBarrierSize;
    ULONG     CoherencyFeatures;
    ULONG     SelectedCoherency;
    ULONG     TextureFeatures[4];
    ULONG     AsPresent;
    ULONGLONG ShaderPresent;
    ULONGLONG L2Present;
    ULONGLONG TilerPresent;
    ULONGLONG GpuFeatures;
    ULONG     CsgSlotCount;
    ULONG     CsSlotCount;
    ULONG     CsRegCount;
    ULONG     ScoreboardSlotCount;
    ULONG     UnpreservedCsRegCount;
    ULONG     CurrentOppIdx;
    ULONGLONG MmuPageSizeBitmap;
    ULONGLONG TimestampFreqHz;
} MT6899_GPU_DEV_PROPS, *PMT6899_GPU_DEV_PROPS;

typedef struct _MT6899_GPU_SET_OPP_IN {
    ULONG GpuOppIdx;    // 0 (1300 MHz) .. 40 (260 MHz)
    ULONG StackOppIdx;  // 0 (1300 MHz) .. 40 (260 MHz)
} MT6899_GPU_SET_OPP_IN, *PMT6899_GPU_SET_OPP_IN;

typedef struct _MT6899_GPU_SET_OPP_OUT {
    LONG  Reply;
    ULONG AppliedGpuOpp;
    ULONG AppliedStackOpp;
} MT6899_GPU_SET_OPP_OUT, *PMT6899_GPU_SET_OPP_OUT;

typedef struct _MT6899_GPU_BO_CREATE_IN {
    ULONGLONG Size;
    ULONG     Flags;
    ULONG     Reserved;
} MT6899_GPU_BO_CREATE_IN, *PMT6899_GPU_BO_CREATE_IN;

typedef struct _MT6899_GPU_BO_CREATE_OUT {
    ULONG     Handle;
    ULONG     Reserved;
    ULONGLONG Size;
} MT6899_GPU_BO_CREATE_OUT, *PMT6899_GPU_BO_CREATE_OUT;

typedef struct _MT6899_GPU_HANDLE_IN {
    ULONG Handle;
} MT6899_GPU_HANDLE_IN, *PMT6899_GPU_HANDLE_IN;

typedef struct _MT6899_GPU_BO_MAP_OUT {
    ULONGLONG UserVa;
    ULONGLONG Size;
} MT6899_GPU_BO_MAP_OUT, *PMT6899_GPU_BO_MAP_OUT;

typedef struct _MT6899_GPU_VM_CREATE_IN {
    ULONG Flags;
} MT6899_GPU_VM_CREATE_IN, *PMT6899_GPU_VM_CREATE_IN;

typedef struct _MT6899_GPU_VM_CREATE_OUT {
    ULONG VmId;
    ULONG AsNum;
} MT6899_GPU_VM_CREATE_OUT, *PMT6899_GPU_VM_CREATE_OUT;

typedef struct _MT6899_GPU_VM_BIND_IN {
    ULONG     VmId;
    ULONG     Op;         // MT6899_VM_OP_MAP / MT6899_VM_OP_UNMAP
    ULONG     BoHandle;
    ULONG     Flags;      // MT6899_VM_FLAG_*
    ULONGLONG BoOffset;
    ULONGLONG GpuVa;
    ULONGLONG Size;
} MT6899_GPU_VM_BIND_IN, *PMT6899_GPU_VM_BIND_IN;

typedef struct _MT6899_GPU_GROUP_CREATE_IN {
    ULONG     VmId;
    ULONG     QueueCount;
    ULONG     Priority;
    ULONG     Reserved;
    ULONGLONG ComputeCoreMask;
    ULONGLONG FragmentCoreMask;
    ULONGLONG TilerCoreMask;
} MT6899_GPU_GROUP_CREATE_IN, *PMT6899_GPU_GROUP_CREATE_IN;

typedef struct _MT6899_GPU_GROUP_CREATE_OUT {
    ULONG GroupHandle;
    ULONG CsgSlot;
    ULONG AsNum;
    ULONG QueueCount;
} MT6899_GPU_GROUP_CREATE_OUT, *PMT6899_GPU_GROUP_CREATE_OUT;

typedef struct _MT6899_GPU_GROUP_SUBMIT_IN {
    ULONG     GroupHandle;
    ULONG     QueueIdx;
    ULONG     Flags;
    ULONG     TimeoutMs;
    ULONGLONG StreamGpuVa;
    ULONG     StreamSize;
    ULONG     Reserved;
} MT6899_GPU_GROUP_SUBMIT_IN, *PMT6899_GPU_GROUP_SUBMIT_IN;

typedef struct _MT6899_GPU_GROUP_SUBMIT_OUT {
    ULONGLONG FenceValue;
    ULONGLONG ElapsedUs;
    ULONGLONG CsExtract;
    ULONG     AsFaultStatus;
    ULONG     Reserved;
    ULONGLONG AsFaultAddr;
} MT6899_GPU_GROUP_SUBMIT_OUT, *PMT6899_GPU_GROUP_SUBMIT_OUT;

typedef struct _MT6899_GPU_GROUP_STATE_OUT {
    ULONG     StateFlags;      // 0=healthy, bit0=TIMEDOUT, bit1=FATAL_COUNT
    ULONG     FatalQueues;
    ULONG     AsFaultStatus;
    ULONG     Reserved;
    ULONGLONG AsFaultAddr;
} MT6899_GPU_GROUP_STATE_OUT, *PMT6899_GPU_GROUP_STATE_OUT;

typedef struct _MT6899_GPU_TIMESTAMP_OUT {
    ULONGLONG GpuTimestamp;
    ULONGLONG CycleCount;
    ULONGLONG TimestampFreqHz;
} MT6899_GPU_TIMESTAMP_OUT, *PMT6899_GPU_TIMESTAMP_OUT;

typedef struct _MT6899_GPU_BATCH_ENTRY {
    ULONG     QueueIdx;
    ULONG     StreamSize;
    ULONGLONG StreamGpuVa;
} MT6899_GPU_BATCH_ENTRY, *PMT6899_GPU_BATCH_ENTRY;

typedef struct _MT6899_GPU_GROUP_SUBMIT_BATCH_IN {
    ULONG                  GroupHandle;
    ULONG                  EntryCount;
    ULONG                  Flags;
    ULONG                  TimeoutMs;
    MT6899_GPU_BATCH_ENTRY Entries[MT6899_MAX_BATCH_ENTRIES];
} MT6899_GPU_GROUP_SUBMIT_BATCH_IN, *PMT6899_GPU_GROUP_SUBMIT_BATCH_IN;

typedef struct _MT6899_GPU_GROUP_SUBMIT_BATCH_OUT {
    ULONGLONG ElapsedUs;
    ULONG     CompletedCount;
    ULONG     AsFaultStatus;
    ULONGLONG AsFaultAddr;
} MT6899_GPU_GROUP_SUBMIT_BATCH_OUT, *PMT6899_GPU_GROUP_SUBMIT_BATCH_OUT;

typedef struct _MT6899_GPU_BO_SYNC_OP {
    ULONG     BoHandle;
    ULONG     Type;      // MT6899_BO_SYNC_FLUSH / MT6899_BO_SYNC_FLUSH_INVALIDATE
    ULONGLONG Offset;
    ULONGLONG Size;
} MT6899_GPU_BO_SYNC_OP, *PMT6899_GPU_BO_SYNC_OP;

typedef struct _MT6899_GPU_BO_SYNC_IN {
    ULONG                 OpCount;
    ULONG                 Reserved;
    MT6899_GPU_BO_SYNC_OP Ops[MT6899_MAX_SYNC_OPS];
} MT6899_GPU_BO_SYNC_IN, *PMT6899_GPU_BO_SYNC_IN;

typedef struct _MT6899_GPU_GROUP_SUBMIT_ASYNC_OUT {
    ULONG     SubmittedCount;
    ULONG     TouchedMask;
    ULONGLONG TargetFence[4];
} MT6899_GPU_GROUP_SUBMIT_ASYNC_OUT, *PMT6899_GPU_GROUP_SUBMIT_ASYNC_OUT;

typedef struct _MT6899_GPU_GROUP_WAIT_IN {
    ULONG     GroupHandle;
    ULONG     TouchedMask;
    ULONG     TimeoutMs;   // 0 = non-blocking poll
    ULONG     Reserved;
    ULONGLONG TargetFence[4];
} MT6899_GPU_GROUP_WAIT_IN, *PMT6899_GPU_GROUP_WAIT_IN;

typedef struct _MT6899_GPU_GROUP_WAIT_OUT {
    ULONG     Completed;
    ULONG     AsFaultStatus;
    ULONGLONG AsFaultAddr;
    ULONGLONG ElapsedUs;
} MT6899_GPU_GROUP_WAIT_OUT, *PMT6899_GPU_GROUP_WAIT_OUT;

typedef struct _MT6899_GPU_GROUP_SUBMIT_ASYNC2_IN {
    ULONG                  GroupHandle;
    ULONG                  EntryCount;
    ULONG                  Flags;
    ULONG                  TimeoutMs;
    ULONG                  WaitMask;
    ULONG                  Reserved;
    ULONGLONG              WaitFence[4];
    MT6899_GPU_BATCH_ENTRY Entries[MT6899_MAX_BATCH_ENTRIES];
} MT6899_GPU_GROUP_SUBMIT_ASYNC2_IN, *PMT6899_GPU_GROUP_SUBMIT_ASYNC2_IN;
