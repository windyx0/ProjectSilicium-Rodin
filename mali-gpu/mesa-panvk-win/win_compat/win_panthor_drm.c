/*
 * Windows Panthor DRM compatibility shim for Mesa PanVK on MT6899 (Mali-G720 MC7).
 * Maps libdrm + Panthor Linux ioctls onto \\.\MT6899GPU (mt6899gpu.sys v2.2.0.0).
 *
 * SPDX-License-Identifier: MIT
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "unistd.h"
#include "sys/mman.h"
#include "sys/sysmacros.h"
#include "xf86drm.h"
#include "drm-uapi/panthor_drm.h"

/* ---- MT6899GPU Kernel UABI (matches Drivers/mt6899gpu/mt6899gpu.h v2.2.0.0) ---- */
#define MT6899GPU_USER_PATH         "\\\\.\\MT6899GPU"
#define MT6899_VM_OP_MAP            1UL
#define MT6899_VM_OP_UNMAP          2UL
#define MT6899_VM_FLAG_READONLY     (1UL << 0)
#define MT6899_VM_FLAG_NOEXEC       (1UL << 1)
#define MT6899_VM_FLAG_UNCACHED     (1UL << 2)
#define MT6899_MAX_BATCH_ENTRIES    64UL
#define MT6899_BO_FLAG_CACHED           (1UL << 0)
#define MT6899_BO_SYNC_FLUSH            0UL
#define MT6899_BO_SYNC_FLUSH_INVALIDATE 1UL
#define MT6899_MAX_SYNC_OPS             64UL

#define IOCTL_MT6899GPU_DEV_QUERY          CTL_CODE(FILE_DEVICE_UNKNOWN, 0x810, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_SET_OPP            CTL_CODE(FILE_DEVICE_UNKNOWN, 0x811, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_BO_CREATE          CTL_CODE(FILE_DEVICE_UNKNOWN, 0x812, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_BO_DESTROY         CTL_CODE(FILE_DEVICE_UNKNOWN, 0x813, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_BO_MAP_CPU         CTL_CODE(FILE_DEVICE_UNKNOWN, 0x814, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_BO_UNMAP_CPU       CTL_CODE(FILE_DEVICE_UNKNOWN, 0x815, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_VM_CREATE          CTL_CODE(FILE_DEVICE_UNKNOWN, 0x816, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_VM_DESTROY         CTL_CODE(FILE_DEVICE_UNKNOWN, 0x817, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_VM_BIND            CTL_CODE(FILE_DEVICE_UNKNOWN, 0x818, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_CREATE       CTL_CODE(FILE_DEVICE_UNKNOWN, 0x819, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_DESTROY      CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81A, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_SUBMIT       CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81B, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_GET_STATE    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81C, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GET_TIMESTAMP      CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81D, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_SUBMIT_BATCH CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81E, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_BO_SYNC            CTL_CODE(FILE_DEVICE_UNKNOWN, 0x81F, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_SUBMIT_ASYNC  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x820, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_WAIT          CTL_CODE(FILE_DEVICE_UNKNOWN, 0x821, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MT6899GPU_GROUP_SUBMIT_ASYNC2 CTL_CODE(FILE_DEVICE_UNKNOWN, 0x822, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define MT6899_SUBMIT_FLAG_SKIP_VT_FLUSH    (1UL << 0)
#define MT6899_SUBMIT_FLAG_CLEAN_ONLY       (1UL << 1)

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
} MT6899_GPU_DEV_PROPS;

typedef struct _MT6899_GPU_SET_OPP_IN  { ULONG GpuOppIdx; ULONG StackOppIdx; } MT6899_GPU_SET_OPP_IN;
typedef struct _MT6899_GPU_SET_OPP_OUT { LONG Reply; ULONG AppliedGpuOpp; ULONG AppliedStackOpp; } MT6899_GPU_SET_OPP_OUT;
typedef struct _MT6899_GPU_BO_CREATE_IN  { ULONGLONG Size; ULONG Flags; ULONG Reserved; } MT6899_GPU_BO_CREATE_IN;
typedef struct _MT6899_GPU_BO_CREATE_OUT { ULONG Handle; ULONG Reserved; ULONGLONG Size; } MT6899_GPU_BO_CREATE_OUT;
typedef struct _MT6899_GPU_HANDLE_IN     { ULONG Handle; } MT6899_GPU_HANDLE_IN;
typedef struct _MT6899_GPU_BO_MAP_OUT    { ULONGLONG UserVa; ULONGLONG Size; } MT6899_GPU_BO_MAP_OUT;
typedef struct _MT6899_GPU_VM_CREATE_IN  { ULONG Flags; } MT6899_GPU_VM_CREATE_IN;
typedef struct _MT6899_GPU_VM_CREATE_OUT { ULONG VmId; ULONG AsNum; } MT6899_GPU_VM_CREATE_OUT;

typedef struct _MT6899_GPU_VM_BIND_IN {
   ULONG     VmId;
   ULONG     Op;
   ULONG     BoHandle;
   ULONG     Flags;
   ULONGLONG BoOffset;
   ULONGLONG GpuVa;
   ULONGLONG Size;
} MT6899_GPU_VM_BIND_IN;

typedef struct _MT6899_GPU_GROUP_CREATE_IN {
   ULONG     VmId;
   ULONG     QueueCount;
   ULONG     Priority;
   ULONG     Reserved;
   ULONGLONG ComputeCoreMask;
   ULONGLONG FragmentCoreMask;
   ULONGLONG TilerCoreMask;
} MT6899_GPU_GROUP_CREATE_IN;

typedef struct _MT6899_GPU_GROUP_CREATE_OUT {
   ULONG GroupHandle;
   ULONG CsgSlot;
   ULONG AsNum;
   ULONG QueueCount;
} MT6899_GPU_GROUP_CREATE_OUT;

typedef struct _MT6899_GPU_GROUP_STATE_OUT {
   ULONG     StateFlags;
   ULONG     FatalQueues;
   ULONG     AsFaultStatus;
   ULONG     Reserved;
   ULONGLONG AsFaultAddr;
} MT6899_GPU_GROUP_STATE_OUT;

typedef struct _MT6899_GPU_TIMESTAMP_OUT {
   ULONGLONG GpuTimestamp;
   ULONGLONG CycleCount;
   ULONGLONG TimestampFreqHz;
} MT6899_GPU_TIMESTAMP_OUT;

typedef struct _MT6899_GPU_BATCH_ENTRY {
   ULONG     QueueIdx;
   ULONG     StreamSize;
   ULONGLONG StreamGpuVa;
} MT6899_GPU_BATCH_ENTRY;

typedef struct _MT6899_GPU_GROUP_SUBMIT_BATCH_IN {
   ULONG                  GroupHandle;
   ULONG                  EntryCount;
   ULONG                  Flags;
   ULONG                  TimeoutMs;
   MT6899_GPU_BATCH_ENTRY Entries[MT6899_MAX_BATCH_ENTRIES];
} MT6899_GPU_GROUP_SUBMIT_BATCH_IN;

typedef struct _MT6899_GPU_GROUP_SUBMIT_BATCH_OUT {
   ULONGLONG ElapsedUs;
   ULONG     CompletedCount;
   ULONG     AsFaultStatus;
   ULONGLONG AsFaultAddr;
} MT6899_GPU_GROUP_SUBMIT_BATCH_OUT;

typedef struct _MT6899_GPU_BO_SYNC_OP {
   ULONG     BoHandle;
   ULONG     Type;
   ULONGLONG Offset;
   ULONGLONG Size;
} MT6899_GPU_BO_SYNC_OP;

typedef struct _MT6899_GPU_BO_SYNC_IN {
   ULONG                 OpCount;
   ULONG                 Reserved;
   MT6899_GPU_BO_SYNC_OP Ops[MT6899_MAX_SYNC_OPS];
} MT6899_GPU_BO_SYNC_IN;

typedef struct _MT6899_GPU_GROUP_SUBMIT_ASYNC_OUT {
   ULONG     SubmittedCount;
   ULONG     TouchedMask;
   ULONGLONG TargetFence[4];
} MT6899_GPU_GROUP_SUBMIT_ASYNC_OUT;

typedef struct _MT6899_GPU_GROUP_WAIT_IN {
   ULONG     GroupHandle;
   ULONG     TouchedMask;
   ULONG     TimeoutMs;
   ULONG     Reserved;
   ULONGLONG TargetFence[4];
} MT6899_GPU_GROUP_WAIT_IN;

typedef struct _MT6899_GPU_GROUP_WAIT_OUT {
   ULONG     Completed;
   ULONG     AsFaultStatus;
   ULONGLONG AsFaultAddr;
   ULONGLONG ElapsedUs;
} MT6899_GPU_GROUP_WAIT_OUT;

typedef struct _MT6899_GPU_GROUP_SUBMIT_ASYNC2_IN {
   ULONG                  GroupHandle;
   ULONG                  EntryCount;
   ULONG                  Flags;
   ULONG                  TimeoutMs;
   ULONG                  WaitMask;
   ULONG                  Reserved;
   ULONGLONG              WaitFence[4];
   MT6899_GPU_BATCH_ENTRY Entries[MT6899_MAX_BATCH_ENTRIES];
} MT6899_GPU_GROUP_SUBMIT_ASYNC2_IN;

/* ---- Constants & State ---- */
#define MAX_PANTHOR_FDS     64
#define MAX_TILER_HEAPS     128
#define MAX_TRACKED_MAPS    4096
#define MAX_SYNCOBJS        4096
#define TILER_VA_BASE       0x0000700000000000ULL
#define TILER_VA_END        0x00007FF000000000ULL
#define WIN_BO_MMAP_TAG     0x0000400000000000ULL
#define WIN_BO_MMAP_MASK    0xFFFFF00000000000ULL

struct win_tiler_heap {
   bool in_use;
   uint32_t vm_id;
   uint32_t ctx_bo;
   uint64_t ctx_va;
   uint64_t ctx_size;
   uint32_t chunks_bo;
   uint64_t chunks_va;
   uint64_t chunks_size;
};

struct win_panthor_fd {
   bool in_use;
   HANDLE hdev;
   SRWLOCK lock;
   MT6899_GPU_DEV_PROPS props;
   uint64_t tiler_va_cursor;
   struct win_tiler_heap heaps[MAX_TILER_HEAPS];
};

struct win_mmap_entry {
   bool in_use;
   void *addr;
   size_t len;
   int fd;
   uint32_t bo_handle;
   bool is_anon;
};

struct win_gpu_fence {
   bool active;
   int fd;
   uint32_t group_handle;
   uint32_t touched_mask;
   uint64_t target_fence[4];
};

struct win_syncobj {
   bool in_use;
   bool signaled;     /* binary state when point == 0 */
   uint64_t point;    /* monotonic timeline value */
   bool has_timeline; /* true if signaled via timeline or created timeline */
   struct win_gpu_fence gpu;
   uint64_t gpu_point; /* timeline value signaled once gpu fence completes */
};

static volatile LONG g_async_supported = 1;
static volatile LONG g_async2_supported = 1;
static int g_async_enabled_env = -1;
static int g_gpu_sync_wait_env = -1;
static int g_skip_vt_flush_env = -1;
static int g_l2_clean_only_env = -1;

static bool
win_async_submit_enabled(void)
{
   if (g_async_enabled_env < 0) {
      const char *env = getenv("MT6899_ASYNC_SUBMIT");
      g_async_enabled_env = (env && env[0] == '0') ? 0 : 1;
   }
   return g_async_enabled_env != 0 && InterlockedCompareExchange(&g_async_supported, 0, 0) != 0;
}

static bool
win_gpu_sync_wait_enabled(void)
{
   if (g_gpu_sync_wait_env < 0) {
      const char *env = getenv("MT6899_GPU_SYNC_WAIT");
      g_gpu_sync_wait_env = (env && env[0] == '0') ? 0 : 1;
   }
   return g_gpu_sync_wait_env != 0;
}

static bool
win_skip_vt_flush_enabled(void)
{
   if (g_skip_vt_flush_env < 0) {
      const char *env = getenv("MT6899_SKIP_VT_FLUSH");
      g_skip_vt_flush_env = (env && env[0] == '0') ? 0 : 1;
   }
   return g_skip_vt_flush_env != 0;
}

static bool
win_l2_clean_only_enabled(void)
{
   if (g_l2_clean_only_env < 0) {
      const char *env = getenv("MT6899_L2_CLEAN_ONLY");
      g_l2_clean_only_env = (env && env[0] == '1') ? 1 : 0;
   }
   return g_l2_clean_only_env != 0;
}

static bool
gpu_fence_equal(const struct win_gpu_fence *a, const struct win_gpu_fence *b)
{
   if (a->active != b->active || a->fd != b->fd ||
       a->group_handle != b->group_handle || a->touched_mask != b->touched_mask)
      return false;
   for (int i = 0; i < 4; i++) {
      if (a->target_fence[i] != b->target_fence[i])
         return false;
   }
   return true;
}

static void
gpu_fence_merge(struct win_gpu_fence *dst, const struct win_gpu_fence *src)
{
   if (!src->active)
      return;
   if (!dst->active || dst->fd != src->fd || dst->group_handle != src->group_handle) {
      *dst = *src;
      return;
   }
   dst->touched_mask |= src->touched_mask;
   for (int i = 0; i < 4; i++) {
      if ((src->touched_mask & (1u << i)) != 0u && src->target_fence[i] > dst->target_fence[i])
         dst->target_fence[i] = src->target_fence[i];
   }
}

static void
syncobj_promote_gpu_done_locked(struct win_syncobj *s, const struct win_gpu_fence *snap)
{
   if (!s->in_use || !s->gpu.active)
      return;
   if (!gpu_fence_equal(&s->gpu, snap))
      return;
   s->gpu.active = false;
   s->signaled = true;
   if (s->gpu_point > s->point)
      s->point = s->gpu_point;
   else if (s->point == 0)
      s->point = 1;
   s->gpu_point = 0;
}

static SRWLOCK g_fd_lock = SRWLOCK_INIT;
static struct win_panthor_fd g_fds[MAX_PANTHOR_FDS];

static SRWLOCK g_mmap_lock = SRWLOCK_INIT;
static struct win_mmap_entry g_mmaps[MAX_TRACKED_MAPS];

static SRWLOCK g_sync_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE g_sync_cv = CONDITION_VARIABLE_INIT;
static struct win_syncobj g_syncobjs[MAX_SYNCOBJS];

static uint32_t g_flush_id_page[1024] = { 1 };

static int64_t
win_now_ns(void)
{
   static LARGE_INTEGER freq = {0};
   LARGE_INTEGER now;
   if (!freq.QuadPart)
      QueryPerformanceFrequency(&freq);
   QueryPerformanceCounter(&now);
   int64_t sec = now.QuadPart / freq.QuadPart;
   int64_t rem = now.QuadPart % freq.QuadPart;
   return sec * 1000000000LL + (rem * 1000000000LL) / freq.QuadPart;
}

static struct win_panthor_fd *
get_fd(int fd)
{
   int idx = fd - WIN_PANTHOR_FD_BASE;
   if (idx < 0 || idx >= MAX_PANTHOR_FDS)
      return NULL;
   if (!g_fds[idx].in_use)
      return NULL;
   return &g_fds[idx];
}

int
win_panthor_is_fd(int fd)
{
   return get_fd(fd) != NULL;
}

static void
destroy_tiler_heap_locked(struct win_panthor_fd *pfd, struct win_tiler_heap *h)
{
   DWORD ret = 0;
   if (!h->in_use)
      return;

   if (h->chunks_bo) {
      MT6899_GPU_VM_BIND_IN u = {0};
      u.VmId = h->vm_id;
      u.Op = MT6899_VM_OP_UNMAP;
      u.GpuVa = h->chunks_va;
      u.Size = h->chunks_size;
      DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_VM_BIND, &u, sizeof(u), NULL, 0, &ret, NULL);
      MT6899_GPU_HANDLE_IN d = { h->chunks_bo };
      DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_DESTROY, &d, sizeof(d), NULL, 0, &ret, NULL);
   }
   if (h->ctx_bo) {
      MT6899_GPU_VM_BIND_IN u = {0};
      u.VmId = h->vm_id;
      u.Op = MT6899_VM_OP_UNMAP;
      u.GpuVa = h->ctx_va;
      u.Size = h->ctx_size;
      DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_VM_BIND, &u, sizeof(u), NULL, 0, &ret, NULL);
      MT6899_GPU_HANDLE_IN d = { h->ctx_bo };
      DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_DESTROY, &d, sizeof(d), NULL, 0, &ret, NULL);
   }
   memset(h, 0, sizeof(*h));
}

static int
open_mt6899_slot(void)
{
   HANDLE h = CreateFileA(MT6899GPU_USER_PATH, GENERIC_READ | GENERIC_WRITE,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                          OPEN_EXISTING, 0, NULL);
   if (h == INVALID_HANDLE_VALUE) {
      errno = ENOENT;
      return -1;
   }

   DWORD ret = 0;
   MT6899_GPU_DEV_PROPS props = {0};
   if (!DeviceIoControl(h, IOCTL_MT6899GPU_DEV_QUERY, NULL, 0,
                        &props, sizeof(props), &ret, NULL)) {
      CloseHandle(h);
      errno = EIO;
      return -1;
   }

   /* Boost GPU to max OPP (0 = 1300 MHz) or MT6899_GPU_OPP env override */
   ULONG opp = 0;
   const char *opp_env = getenv("MT6899_GPU_OPP");
   if (opp_env && opp_env[0] != '\0') {
      int v = atoi(opp_env);
      if (v >= 0 && v <= 40)
         opp = (ULONG)v;
   }
   MT6899_GPU_SET_OPP_IN opp_in = { opp, opp };
   MT6899_GPU_SET_OPP_OUT opp_out = {0};
   DeviceIoControl(h, IOCTL_MT6899GPU_SET_OPP, &opp_in, sizeof(opp_in),
                   &opp_out, sizeof(opp_out), &ret, NULL);

   AcquireSRWLockExclusive(&g_fd_lock);
   int slot = -1;
   for (int i = 0; i < MAX_PANTHOR_FDS; i++) {
      if (!g_fds[i].in_use) {
         slot = i;
         break;
      }
   }
   if (slot < 0) {
      ReleaseSRWLockExclusive(&g_fd_lock);
      CloseHandle(h);
      errno = EMFILE;
      return -1;
   }

   memset(&g_fds[slot], 0, sizeof(g_fds[slot]));
   g_fds[slot].in_use = true;
   g_fds[slot].hdev = h;
   InitializeSRWLock(&g_fds[slot].lock);
   g_fds[slot].props = props;
   g_fds[slot].tiler_va_cursor = TILER_VA_BASE;
   ReleaseSRWLockExclusive(&g_fd_lock);

   return WIN_PANTHOR_FD_BASE + slot;
}

int
win_panthor_open(const char *path, int flags, ...)
{
   (void)flags;
   if (path && _stricmp(path, WIN_PANTHOR_DEV_PATH) == 0)
      return open_mt6899_slot();
   return _open(path, flags);
}

int
win_panthor_dup(int fd)
{
   if (win_panthor_is_fd(fd))
      return open_mt6899_slot();
   return _dup(fd);
}

int
win_panthor_close(int fd)
{
   struct win_panthor_fd *pfd = get_fd(fd);
   if (!pfd)
      return _close(fd);

   AcquireSRWLockExclusive(&pfd->lock);
   for (int i = 0; i < MAX_TILER_HEAPS; i++)
      destroy_tiler_heap_locked(pfd, &pfd->heaps[i]);
   HANDLE h = pfd->hdev;
   pfd->hdev = INVALID_HANDLE_VALUE;
   ReleaseSRWLockExclusive(&pfd->lock);

   AcquireSRWLockExclusive(&g_fd_lock);
   pfd->in_use = false;
   ReleaseSRWLockExclusive(&g_fd_lock);

   if (h && h != INVALID_HANDLE_VALUE)
      CloseHandle(h);
   return 0;
}

int
win_panthor_stat(const char *path, struct stat *st)
{
   if (path && _stricmp(path, WIN_PANTHOR_DEV_PATH) == 0) {
      memset(st, 0, sizeof(*st));
      st->st_rdev = (_dev_t)makedev(226, 128);
      st->st_mode = _S_IFCHR;
      return 0;
   }
   return stat(path, st);
}

/* ---- Syncobj Engine ---- */
static uint32_t
syncobj_alloc_slot(bool signaled)
{
   AcquireSRWLockExclusive(&g_sync_lock);
   uint32_t handle = 0;
   for (uint32_t i = 1; i < MAX_SYNCOBJS; i++) {
      if (!g_syncobjs[i].in_use) {
         g_syncobjs[i].in_use = true;
         g_syncobjs[i].signaled = signaled;
         g_syncobjs[i].point = signaled ? 1 : 0;
         g_syncobjs[i].has_timeline = false;
         memset(&g_syncobjs[i].gpu, 0, sizeof(g_syncobjs[i].gpu));
         g_syncobjs[i].gpu_point = 0;
         handle = i;
         break;
      }
   }
   ReleaseSRWLockExclusive(&g_sync_lock);
   return handle;
}

int
drmSyncobjCreate(int fd, uint32_t flags, uint32_t *handle)
{
   (void)fd;
   uint32_t h = syncobj_alloc_slot((flags & DRM_SYNCOBJ_CREATE_SIGNALED) != 0);
   if (!h) {
      errno = ENOMEM;
      return -ENOMEM;
   }
   *handle = h;
   return 0;
}

int
drmSyncobjDestroy(int fd, uint32_t handle)
{
   (void)fd;
   if (handle == 0 || handle >= MAX_SYNCOBJS)
      return -EINVAL;
   AcquireSRWLockExclusive(&g_sync_lock);
   g_syncobjs[handle].in_use = false;
   g_syncobjs[handle].signaled = false;
   g_syncobjs[handle].point = 0;
   g_syncobjs[handle].gpu.active = false;
   g_syncobjs[handle].gpu_point = 0;
   WakeAllConditionVariable(&g_sync_cv);
   ReleaseSRWLockExclusive(&g_sync_lock);
   return 0;
}

int
drmSyncobjReset(int fd, const uint32_t *handles, uint32_t handle_count)
{
   (void)fd;
   AcquireSRWLockExclusive(&g_sync_lock);
   for (uint32_t i = 0; i < handle_count; i++) {
      uint32_t h = handles[i];
      if (h > 0 && h < MAX_SYNCOBJS && g_syncobjs[h].in_use) {
         g_syncobjs[h].signaled = false;
         g_syncobjs[h].point = 0;
         g_syncobjs[h].gpu.active = false;
         g_syncobjs[h].gpu_point = 0;
      }
   }
   ReleaseSRWLockExclusive(&g_sync_lock);
   return 0;
}

int
drmSyncobjSignal(int fd, const uint32_t *handles, uint32_t handle_count)
{
   (void)fd;
   AcquireSRWLockExclusive(&g_sync_lock);
   for (uint32_t i = 0; i < handle_count; i++) {
      uint32_t h = handles[i];
      if (h > 0 && h < MAX_SYNCOBJS && g_syncobjs[h].in_use) {
         g_syncobjs[h].signaled = true;
         g_syncobjs[h].gpu.active = false;
         g_syncobjs[h].gpu_point = 0;
         if (g_syncobjs[h].point == 0)
            g_syncobjs[h].point = 1;
      }
   }
   WakeAllConditionVariable(&g_sync_cv);
   ReleaseSRWLockExclusive(&g_sync_lock);
   return 0;
}

int
drmSyncobjTimelineSignal(int fd, const uint32_t *handles,
                         uint64_t *points, uint32_t handle_count)
{
   (void)fd;
   AcquireSRWLockExclusive(&g_sync_lock);
   for (uint32_t i = 0; i < handle_count; i++) {
      uint32_t h = handles[i];
      if (h > 0 && h < MAX_SYNCOBJS && g_syncobjs[h].in_use) {
         g_syncobjs[h].has_timeline = true;
         if (points[i] == 0) {
            g_syncobjs[h].signaled = true;
            g_syncobjs[h].gpu.active = false;
            g_syncobjs[h].gpu_point = 0;
            if (g_syncobjs[h].point == 0)
               g_syncobjs[h].point = 1;
         } else if (points[i] > g_syncobjs[h].point) {
            g_syncobjs[h].point = points[i];
            g_syncobjs[h].signaled = true;
            if (points[i] >= g_syncobjs[h].gpu_point) {
               g_syncobjs[h].gpu.active = false;
               g_syncobjs[h].gpu_point = 0;
            }
         }
      }
   }
   WakeAllConditionVariable(&g_sync_cv);
   ReleaseSRWLockExclusive(&g_sync_lock);
   return 0;
}

static int
wait_gpu_fence_unlocked(const struct win_gpu_fence *gf, DWORD timeout_ms, bool *out_done)
{
   *out_done = false;
   struct win_panthor_fd *pfd = get_fd(gf->fd);
   if (!pfd) {
      *out_done = true;
      return 0;
   }
   MT6899_GPU_GROUP_WAIT_IN win = {0};
   MT6899_GPU_GROUP_WAIT_OUT wout = {0};
   win.GroupHandle = gf->group_handle;
   win.TouchedMask = gf->touched_mask;
   win.TimeoutMs = timeout_ms;
   for (int i = 0; i < 4; i++)
      win.TargetFence[i] = gf->target_fence[i];

   DWORD ret = 0;
   if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_GROUP_WAIT,
                        &win, sizeof(win), &wout, sizeof(wout), &ret, NULL)) {
      DWORD err = GetLastError();
      if (err == ERROR_INVALID_HANDLE) {
         *out_done = true;
         return 0;
      }
      if (err == ERROR_SEM_TIMEOUT || err == WAIT_TIMEOUT) {
         errno = ETIME;
         return -ETIME;
      }
      errno = EIO;
      return -EIO;
   }
   *out_done = (wout.Completed != 0);
   return 0;
}

static bool
syncobj_is_ready_locked(uint32_t handle, uint64_t point)
{
   if (handle == 0 || handle >= MAX_SYNCOBJS || !g_syncobjs[handle].in_use)
      return true;
   if (point == 0)
      return g_syncobjs[handle].signaled || g_syncobjs[handle].point > 0;
   return g_syncobjs[handle].point >= point;
}

int
drmSyncobjTimelineWait(int fd, uint32_t *handles, uint64_t *points,
                       unsigned num_handles, int64_t timeout_nsec,
                       unsigned flags, uint32_t *first_signaled)
{
   (void)fd;
   if (num_handles == 0)
      return 0;

   bool wait_all = (flags & DRM_SYNCOBJ_WAIT_FLAGS_WAIT_ALL) != 0;
   AcquireSRWLockExclusive(&g_sync_lock);
   for (;;) {
      unsigned ready_count = 0;
      uint32_t first = 0;
      bool have_first = false;
      uint32_t active_idx[64];
      uint32_t active_h[64];
      struct win_gpu_fence active_gf[64];
      unsigned active_count = 0;

      for (unsigned i = 0; i < num_handles; i++) {
         uint64_t pt = points ? points[i] : 0;
         uint32_t h = handles[i];
         if (syncobj_is_ready_locked(h, pt)) {
            if (!have_first) {
               first = i;
               have_first = true;
            }
            ready_count++;
         } else if (h > 0 && h < MAX_SYNCOBJS && g_syncobjs[h].in_use &&
                    g_syncobjs[h].gpu.active && active_count < 64) {
            active_idx[active_count] = i;
            active_h[active_count] = h;
            active_gf[active_count] = g_syncobjs[h].gpu;
            active_count++;
         }
      }
      if ((wait_all && ready_count == num_handles) || (!wait_all && ready_count > 0)) {
         if (first_signaled && have_first)
            *first_signaled = first;
         ReleaseSRWLockExclusive(&g_sync_lock);
         return 0;
      }

      DWORD wait_ms = INFINITE;
      if (timeout_nsec == 0) {
         if (active_count == 0) {
            ReleaseSRWLockExclusive(&g_sync_lock);
            errno = ETIME;
            return -ETIME;
         }
         ReleaseSRWLockExclusive(&g_sync_lock);
         bool any_promoted = false;
         for (unsigned k = 0; k < active_count; k++) {
            bool done = false;
            wait_gpu_fence_unlocked(&active_gf[k], 0, &done);
            if (done) {
               AcquireSRWLockExclusive(&g_sync_lock);
               syncobj_promote_gpu_done_locked(&g_syncobjs[active_h[k]], &active_gf[k]);
               any_promoted = true;
               WakeAllConditionVariable(&g_sync_cv);
               ReleaseSRWLockExclusive(&g_sync_lock);
            }
         }
         AcquireSRWLockExclusive(&g_sync_lock);
         if (!any_promoted) {
            ReleaseSRWLockExclusive(&g_sync_lock);
            errno = ETIME;
            return -ETIME;
         }
         continue;
      } else if (timeout_nsec != INT64_MAX) {
         int64_t now = win_now_ns();
         int64_t rem_ns = timeout_nsec - now;
         if (rem_ns <= 0) {
            ReleaseSRWLockExclusive(&g_sync_lock);
            errno = ETIME;
            return -ETIME;
         }
         int64_t ms = (rem_ns + 999999LL) / 1000000LL;
         wait_ms = ms > 0xFFFFFFFELL ? 0xFFFFFFFEU : (DWORD)ms;
      }

      if (active_count > 0) {
         ReleaseSRWLockExclusive(&g_sync_lock);
         if (wait_all || num_handles == 1) {
            DWORD slice_ms = (wait_ms == INFINITE || wait_ms > 5000U) ? 5000U : wait_ms;
            bool done = false;
            int wr = wait_gpu_fence_unlocked(&active_gf[0], slice_ms, &done);
            AcquireSRWLockExclusive(&g_sync_lock);
            if (done) {
               syncobj_promote_gpu_done_locked(&g_syncobjs[active_h[0]], &active_gf[0]);
               WakeAllConditionVariable(&g_sync_cv);
            } else if (wr == -EIO) {
               ReleaseSRWLockExclusive(&g_sync_lock);
               errno = EIO;
               return -EIO;
            }
            (void)active_idx;
         } else {
            bool any_done = false;
            for (unsigned k = 0; k < active_count; k++) {
               bool done = false;
               wait_gpu_fence_unlocked(&active_gf[k], 0, &done);
               if (done) {
                  AcquireSRWLockExclusive(&g_sync_lock);
                  syncobj_promote_gpu_done_locked(&g_syncobjs[active_h[k]], &active_gf[k]);
                  WakeAllConditionVariable(&g_sync_cv);
                  ReleaseSRWLockExclusive(&g_sync_lock);
                  any_done = true;
                  break;
               }
            }
            if (!any_done) {
               bool done = false;
               wait_gpu_fence_unlocked(&active_gf[0], 1, &done);
               AcquireSRWLockExclusive(&g_sync_lock);
               if (done) {
                  syncobj_promote_gpu_done_locked(&g_syncobjs[active_h[0]], &active_gf[0]);
                  WakeAllConditionVariable(&g_sync_cv);
               }
            } else {
               AcquireSRWLockExclusive(&g_sync_lock);
            }
         }
         continue;
      }

      if (!SleepConditionVariableSRW(&g_sync_cv, &g_sync_lock, wait_ms, 0)) {
         DWORD err = GetLastError();
         if (err == ERROR_TIMEOUT) {
            ReleaseSRWLockExclusive(&g_sync_lock);
            errno = ETIME;
            return -ETIME;
         }
      }
   }
}

int
drmSyncobjWait(int fd, uint32_t *handles, unsigned num_handles,
               int64_t timeout_nsec, unsigned flags,
               uint32_t *first_signaled)
{
   return drmSyncobjTimelineWait(fd, handles, NULL, num_handles, timeout_nsec, flags, first_signaled);
}

int
drmSyncobjQuery2(int fd, uint32_t *handles, uint64_t *points,
                 uint32_t handle_count, uint32_t flags)
{
   (void)fd; (void)flags;
   for (uint32_t i = 0; i < handle_count; i++) {
      uint32_t h = handles[i];
      if (h == 0 || h >= MAX_SYNCOBJS) {
         points[i] = 0;
         continue;
      }
      struct win_gpu_fence snap = {0};
      uint64_t pt = 0;
      AcquireSRWLockShared(&g_sync_lock);
      if (g_syncobjs[h].in_use) {
         if (g_syncobjs[h].gpu.active)
            snap = g_syncobjs[h].gpu;
         pt = g_syncobjs[h].point;
      }
      ReleaseSRWLockShared(&g_sync_lock);

      if (snap.active) {
         bool done = false;
         wait_gpu_fence_unlocked(&snap, 0, &done);
         AcquireSRWLockExclusive(&g_sync_lock);
         if (done)
            syncobj_promote_gpu_done_locked(&g_syncobjs[h], &snap);
         pt = g_syncobjs[h].in_use ? g_syncobjs[h].point : 0;
         ReleaseSRWLockExclusive(&g_sync_lock);
      }
      points[i] = pt;
   }
   return 0;
}

int
drmSyncobjQuery(int fd, uint32_t *handles, uint64_t *points, uint32_t handle_count)
{
   return drmSyncobjQuery2(fd, handles, points, handle_count, 0);
}

int
drmSyncobjTransfer(int fd, uint32_t dst_handle, uint64_t dst_point,
                   uint32_t src_handle, uint64_t src_point, uint32_t flags)
{
   (void)fd; (void)flags;
   if (dst_handle == 0 || dst_handle >= MAX_SYNCOBJS ||
       src_handle == 0 || src_handle >= MAX_SYNCOBJS)
      return -EINVAL;

   AcquireSRWLockExclusive(&g_sync_lock);
   if (g_syncobjs[dst_handle].in_use && g_syncobjs[src_handle].in_use) {
      struct win_syncobj *src = &g_syncobjs[src_handle];
      struct win_syncobj *dst = &g_syncobjs[dst_handle];
      bool src_ready = syncobj_is_ready_locked(src_handle, src_point);
      if (src->gpu.active && !src_ready) {
         gpu_fence_merge(&dst->gpu, &src->gpu);
         dst->has_timeline = (dst_point != 0);
         if (dst_point == 0) {
            dst->signaled = false;
            dst->gpu_point = 1;
         } else if (dst_point > dst->gpu_point) {
            dst->gpu_point = dst_point;
         }
         WakeAllConditionVariable(&g_sync_cv);
      } else if (src_ready) {
         dst->gpu.active = false;
         dst->gpu_point = 0;
         if (dst_point == 0) {
            dst->signaled = true;
            if (src->point > dst->point)
               dst->point = src->point;
         } else {
            if (dst_point > dst->point)
               dst->point = dst_point;
            dst->signaled = true;
         }
         WakeAllConditionVariable(&g_sync_cv);
      }
   }
   ReleaseSRWLockExclusive(&g_sync_lock);
   return 0;
}

int drmSyncobjHandleToFD(int fd, uint32_t handle, int *obj_fd) { (void)fd; (void)handle; (void)obj_fd; errno = ENOSYS; return -ENOSYS; }
int drmSyncobjFDToHandle(int fd, int obj_fd, uint32_t *handle) { (void)fd; (void)obj_fd; (void)handle; errno = ENOSYS; return -ENOSYS; }
int drmSyncobjImportSyncFile(int fd, uint32_t handle, int sync_file_fd) { (void)fd; (void)handle; (void)sync_file_fd; errno = ENOSYS; return -ENOSYS; }
int drmSyncobjExportSyncFile(int fd, uint32_t handle, int *sync_file_fd) { (void)fd; (void)handle; (void)sync_file_fd; errno = ENOSYS; return -ENOSYS; }

static int
process_sync_ops(int fd, const struct drm_panthor_obj_array *arr, bool is_signal)
{
   if (!arr || !arr->count || !arr->array)
      return 0;
   const uint8_t *base = (const uint8_t *)(uintptr_t)arr->array;
   for (uint32_t i = 0; i < arr->count; i++) {
      const struct drm_panthor_sync_op *op =
         (const struct drm_panthor_sync_op *)(base + (size_t)i * arr->stride);
      bool op_sig = (op->flags & DRM_PANTHOR_SYNC_OP_SIGNAL) != 0;
      if (op_sig != is_signal)
         continue;
      bool is_tl = (op->flags & DRM_PANTHOR_SYNC_OP_HANDLE_TYPE_MASK) ==
                   DRM_PANTHOR_SYNC_OP_HANDLE_TYPE_TIMELINE_SYNCOBJ;
      uint32_t h = op->handle;
      uint64_t pt = op->timeline_value;
      if (is_signal) {
         if (is_tl)
            drmSyncobjTimelineSignal(fd, &h, &pt, 1);
         else
            drmSyncobjSignal(fd, &h, 1);
      } else {
         int r = drmSyncobjTimelineWait(fd, &h, is_tl ? &pt : NULL, 1,
                                        INT64_MAX, DRM_SYNCOBJ_WAIT_FLAGS_WAIT_ALL, NULL);
         if (r != 0)
            return r;
      }
   }
   return 0;
}

/* ---- DRM Device Discovery & Version ---- */
static drmDevicePtr
alloc_mt6899_drm_device(void)
{
   drmDevicePtr dev = (drmDevicePtr)calloc(1, sizeof(drmDevice));
   char **nodes = (char **)calloc(DRM_NODE_MAX, sizeof(char *));
   drmPlatformBusInfoPtr pbi = (drmPlatformBusInfoPtr)calloc(1, sizeof(drmPlatformBusInfo));
   if (!dev || !nodes || !pbi) {
      free(dev); free(nodes); free(pbi);
      return NULL;
   }
   nodes[DRM_NODE_RENDER] = _strdup(WIN_PANTHOR_DEV_PATH);
   strncpy(pbi->fullname, "platform:mt6899-mali-g720", DRM_PLATFORM_DEVICE_NAME_LEN - 1);
   dev->nodes = nodes;
   dev->available_nodes = (1 << DRM_NODE_RENDER);
   dev->bustype = DRM_BUS_PLATFORM;
   dev->businfo.platform = pbi;
   return dev;
}

int
drmGetDevices2(uint32_t flags, drmDevicePtr devices[], int max_devices)
{
   (void)flags;
   /* Confirm device actually exists on this machine */
   HANDLE h = CreateFileA(MT6899GPU_USER_PATH, GENERIC_READ | GENERIC_WRITE,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                          OPEN_EXISTING, 0, NULL);
   if (h == INVALID_HANDLE_VALUE)
      return 0;
   CloseHandle(h);

   if (!devices || max_devices <= 0)
      return 1;
   devices[0] = alloc_mt6899_drm_device();
   return devices[0] ? 1 : 0;
}

void
drmFreeDevice(drmDevicePtr *device)
{
   if (!device || !*device)
      return;
   drmDevicePtr d = *device;
   if (d->nodes) {
      for (int i = 0; i < DRM_NODE_MAX; i++)
         free(d->nodes[i]);
      free(d->nodes);
   }
   free(d->businfo.platform);
   free(d);
   *device = NULL;
}

void
drmFreeDevices(drmDevicePtr devices[], int count)
{
   for (int i = 0; i < count; i++)
      drmFreeDevice(&devices[i]);
}

int
drmGetDevice2(int fd, uint32_t flags, drmDevicePtr *device)
{
   (void)flags;
   if (!win_panthor_is_fd(fd))
      return -ENOENT;
   *device = alloc_mt6899_drm_device();
   return *device ? 0 : -ENOMEM;
}

int
drmGetDeviceFromDevId(uint64_t dev_id, uint32_t flags, drmDevicePtr *device)
{
   (void)dev_id; (void)flags;
   *device = alloc_mt6899_drm_device();
   return *device ? 0 : -ENOMEM;
}

drmVersionPtr
drmGetVersion(int fd)
{
   if (!win_panthor_is_fd(fd))
      return NULL;
   drmVersionPtr v = (drmVersionPtr)calloc(1, sizeof(drmVersion));
   if (!v) return NULL;
   /* Report 1.7.0: enables WB_MMAP + DRM_IOCTL_PANTHOR_BO_SYNC (with is_io_coherent=false). */
   v->version_major = 1;
   v->version_minor = 7;
   v->version_patchlevel = 0;
   v->name = _strdup("panthor");
   v->name_len = (int)strlen(v->name);
   v->date = _strdup("20261224");
   v->date_len = (int)strlen(v->date);
   v->desc = _strdup("ARM Mali-G720 Panthor Windows Shim");
   v->desc_len = (int)strlen(v->desc);
   return v;
}

void
drmFreeVersion(drmVersionPtr v)
{
   if (!v) return;
   free(v->name);
   free(v->date);
   free(v->desc);
   free(v);
}

char *drmGetDeviceNameFromFd2(int fd) { return win_panthor_is_fd(fd) ? _strdup(WIN_PANTHOR_DEV_PATH) : NULL; }
char *drmGetRenderDeviceNameFromFd(int fd) { return drmGetDeviceNameFromFd2(fd); }
int drmGetNodeTypeFromFd(int fd) { return win_panthor_is_fd(fd) ? DRM_NODE_RENDER : -1; }
int drmGetMagic(int fd, drm_magic_t *magic) { (void)fd; if (magic) *magic = 0; return 0; }

int
drmGetCap(int fd, uint64_t capability, uint64_t *value)
{
   if (!win_panthor_is_fd(fd) || !value)
      return -EINVAL;
   if (capability == DRM_CAP_SYNCOBJ || capability == DRM_CAP_SYNCOBJ_TIMELINE) {
      *value = 1;
      return 0;
   }
   *value = 0;
   return 0;
}

int
drmCloseBufferHandle(int fd, uint32_t handle)
{
   struct win_panthor_fd *pfd = get_fd(fd);
   if (!pfd) return -EBADF;
   MT6899_GPU_HANDLE_IN in = { handle };
   DWORD ret = 0;
   if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_DESTROY, &in, sizeof(in), NULL, 0, &ret, NULL)) {
      errno = EIO;
      return -1;
   }
   return 0;
}

int drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *prime_fd) { (void)fd; (void)handle; (void)flags; (void)prime_fd; errno = ENOSYS; return -1; }
int drmPrimeFDToHandle(int fd, int prime_fd, uint32_t *handle) { (void)fd; (void)prime_fd; (void)handle; errno = ENOSYS; return -1; }

/* ---- mmap / munmap ---- */
void *
win_panthor_mmap(void *addr, size_t len, int prot, int flags, int fd, int64_t offset)
{
   (void)addr; (void)prot;
   if (flags & MAP_ANONYMOUS) {
      void *p = VirtualAlloc(NULL, len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
      if (!p) {
         errno = ENOMEM;
         return MAP_FAILED;
      }
      return p;
   }

   struct win_panthor_fd *pfd = get_fd(fd);
   if (!pfd) {
      errno = EBADF;
      return MAP_FAILED;
   }

   if ((uint64_t)offset == DRM_PANTHOR_USER_FLUSH_ID_MMIO_OFFSET ||
       (uint64_t)offset == DRM_PANTHOR_USER_MMIO_OFFSET_32BIT ||
       (uint64_t)offset == DRM_PANTHOR_USER_MMIO_OFFSET_64BIT)
      return g_flush_id_page;

   uint32_t bo_handle = 0;
   if (((uint64_t)offset & WIN_BO_MMAP_MASK) == WIN_BO_MMAP_TAG)
      bo_handle = (uint32_t)(((uint64_t)offset >> 20) & 0xFFFFFFU);
   if (!bo_handle) {
      errno = EINVAL;
      return MAP_FAILED;
   }

   MT6899_GPU_HANDLE_IN in = { bo_handle };
   MT6899_GPU_BO_MAP_OUT out = {0};
   DWORD ret = 0;
   if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_MAP_CPU,
                        &in, sizeof(in), &out, sizeof(out), &ret, NULL)) {
      errno = EIO;
      return MAP_FAILED;
   }

   void *ptr = (void *)(uintptr_t)out.UserVa;
   AcquireSRWLockExclusive(&g_mmap_lock);
   for (int i = 0; i < MAX_TRACKED_MAPS; i++) {
      if (!g_mmaps[i].in_use) {
         g_mmaps[i].in_use = true;
         g_mmaps[i].addr = ptr;
         g_mmaps[i].len = len;
         g_mmaps[i].fd = fd;
         g_mmaps[i].bo_handle = bo_handle;
         g_mmaps[i].is_anon = false;
         break;
      }
   }
   ReleaseSRWLockExclusive(&g_mmap_lock);
   return ptr;
}

int
win_panthor_munmap(void *addr, size_t len)
{
   (void)len;
   if (!addr || addr == g_flush_id_page)
      return 0;

   int found_fd = -1;
   uint32_t bo_handle = 0;
   AcquireSRWLockExclusive(&g_mmap_lock);
   for (int i = 0; i < MAX_TRACKED_MAPS; i++) {
      if (g_mmaps[i].in_use && g_mmaps[i].addr == addr) {
         found_fd = g_mmaps[i].fd;
         bo_handle = g_mmaps[i].bo_handle;
         g_mmaps[i].in_use = false;
         break;
      }
   }
   ReleaseSRWLockExclusive(&g_mmap_lock);

   if (found_fd >= 0) {
      struct win_panthor_fd *pfd = get_fd(found_fd);
      if (pfd && bo_handle) {
         MT6899_GPU_HANDLE_IN in = { bo_handle };
         DWORD ret = 0;
         DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_UNMAP_CPU,
                         &in, sizeof(in), NULL, 0, &ret, NULL);
      }
      return 0;
   }

   VirtualFree(addr, 0, MEM_RELEASE);
   return 0;
}

/* ---- Panthor IOCTL Dispatcher ---- */
static int
handle_dev_query(struct win_panthor_fd *pfd, struct drm_panthor_dev_query *q)
{
   void *dst = (void *)(uintptr_t)q->pointer;
   if (!dst || !q->size) {
      errno = EINVAL;
      return -1;
   }
   memset(dst, 0, q->size);
   const MT6899_GPU_DEV_PROPS *p = &pfd->props;

   switch (q->type) {
   case DRM_PANTHOR_DEV_QUERY_GPU_INFO: {
      struct drm_panthor_gpu_info info = {0};
      info.gpu_id = p->GpuId;
      info.gpu_rev = p->GpuRev;
      info.csf_id = p->CsfId;
      info.l2_features = p->L2Features;
      info.tiler_features = p->TilerFeatures;
      info.mem_features = p->MemFeatures;
      info.mmu_features = p->MmuFeatures;
      info.thread_features = p->ThreadFeatures;
      info.max_threads = p->MaxThreads;
      info.thread_max_workgroup_size = p->ThreadMaxWorkgroupSize;
      info.thread_max_barrier_size = p->ThreadMaxBarrierSize;
      info.coherency_features = p->CoherencyFeatures;
      memcpy(info.texture_features, p->TextureFeatures, sizeof(info.texture_features));
      info.as_present = p->AsPresent;
      info.selected_coherency = DRM_PANTHOR_GPU_COHERENCY_NONE;
      info.shader_present = p->ShaderPresent;
      info.l2_present = p->L2Present;
      info.tiler_present = p->TilerPresent;
      info.core_features = p->CoreFeatures;
      info.gpu_features = p->GpuFeatures;
      size_t n = q->size < sizeof(info) ? q->size : sizeof(info);
      memcpy(dst, &info, n);
      return 0;
   }
   case DRM_PANTHOR_DEV_QUERY_CSIF_INFO: {
      struct drm_panthor_csif_info info = {0};
      info.csg_slot_count = p->CsgSlotCount;
      info.cs_slot_count = p->CsSlotCount;
      info.cs_reg_count = p->CsRegCount;
      info.scoreboard_slot_count = p->ScoreboardSlotCount;
      info.unpreserved_cs_reg_count = p->UnpreservedCsRegCount;
      size_t n = q->size < sizeof(info) ? q->size : sizeof(info);
      memcpy(dst, &info, n);
      return 0;
   }
   case DRM_PANTHOR_DEV_QUERY_TIMESTAMP_INFO: {
      MT6899_GPU_TIMESTAMP_OUT ts = {0};
      DWORD ret = 0;
      DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_GET_TIMESTAMP, NULL, 0,
                      &ts, sizeof(ts), &ret, NULL);
      struct drm_panthor_timestamp_info info = {0};
      info.timestamp_frequency = p->TimestampFreqHz ? p->TimestampFreqHz : 13000000ULL;
      info.current_timestamp = ts.GpuTimestamp;
      info.timestamp_offset = 0;
      size_t n = q->size < sizeof(info) ? q->size : sizeof(info);
      memcpy(dst, &info, n);
      return 0;
   }
   case DRM_PANTHOR_DEV_QUERY_GROUP_PRIORITIES_INFO: {
      struct drm_panthor_group_priorities_info info = {0};
      info.allowed_mask = (1u << PANTHOR_GROUP_PRIORITY_LOW) |
                          (1u << PANTHOR_GROUP_PRIORITY_MEDIUM) |
                          (1u << PANTHOR_GROUP_PRIORITY_HIGH) |
                          (1u << PANTHOR_GROUP_PRIORITY_REALTIME);
      size_t n = q->size < sizeof(info) ? q->size : sizeof(info);
      memcpy(dst, &info, n);
      return 0;
   }
   case DRM_PANTHOR_DEV_QUERY_MMU_INFO: {
      struct drm_panthor_mmu_info info = {0};
      info.page_size_bitmap = p->MmuPageSizeBitmap ? p->MmuPageSizeBitmap : 0x1000ULL;
      size_t n = q->size < sizeof(info) ? q->size : sizeof(info);
      memcpy(dst, &info, n);
      return 0;
   }
   default:
      errno = EINVAL;
      return -1;
   }
}

static int
handle_tiler_heap_create(struct win_panthor_fd *pfd, struct drm_panthor_tiler_heap_create *req)
{
   DWORD ret = 0;
   uint32_t nchunks = req->initial_chunk_count;
   if (nchunks < 8)
      nchunks = 8;
   if (req->max_chunks > 0 && nchunks > req->max_chunks)
      nchunks = req->max_chunks;
   uint64_t chunk_sz = (req->chunk_size + 0xFFFULL) & ~0xFFFULL;
   if (chunk_sz < 128 * 1024)
      chunk_sz = 128 * 1024;
   uint64_t total_chunks_sz = (uint64_t)nchunks * chunk_sz;

   AcquireSRWLockExclusive(&pfd->lock);
   int slot = -1;
   for (int i = 0; i < MAX_TILER_HEAPS; i++) {
      if (!pfd->heaps[i].in_use) {
         slot = i;
         break;
      }
   }
   if (slot < 0) {
      ReleaseSRWLockExclusive(&pfd->lock);
      errno = ENOMEM;
      return -1;
   }

   uint64_t ctx_va = (pfd->tiler_va_cursor + 0xFFFFFULL) & ~0xFFFFFULL;
   uint64_t chunks_va = ctx_va + 0x100000ULL;
   uint64_t next_cursor = chunks_va + ((total_chunks_sz + 0xFFFFFULL) & ~0xFFFFFULL);
   if (next_cursor >= TILER_VA_END) {
      ReleaseSRWLockExclusive(&pfd->lock);
      errno = ENOMEM;
      return -1;
   }
   pfd->tiler_va_cursor = next_cursor;

   MT6899_GPU_BO_CREATE_IN cbo_in = { 4096ULL, 0, 0 };
   MT6899_GPU_BO_CREATE_OUT cbo_out = {0};
   MT6899_GPU_BO_CREATE_IN hbo_in = { total_chunks_sz, 0, 0 };
   MT6899_GPU_BO_CREATE_OUT hbo_out = {0};
   if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_CREATE, &cbo_in, sizeof(cbo_in), &cbo_out, sizeof(cbo_out), &ret, NULL)) {
      ReleaseSRWLockExclusive(&pfd->lock);
      errno = ENOMEM;
      return -1;
   }
   if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_CREATE, &hbo_in, sizeof(hbo_in), &hbo_out, sizeof(hbo_out), &ret, NULL)) {
      MT6899_GPU_HANDLE_IN d = { cbo_out.Handle };
      DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_DESTROY, &d, sizeof(d), NULL, 0, &ret, NULL);
      ReleaseSRWLockExclusive(&pfd->lock);
      errno = ENOMEM;
      return -1;
   }

   /* Zero heap context (64B) & initialize chunk header linked list per panthor_heap.c */
   MT6899_GPU_HANDLE_IN mh_c = { cbo_out.Handle };
   MT6899_GPU_BO_MAP_OUT map_c = {0};
   if (DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_MAP_CPU, &mh_c, sizeof(mh_c), &map_c, sizeof(map_c), &ret, NULL)) {
      memset((void *)(uintptr_t)map_c.UserVa, 0, 4096);
      DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_UNMAP_CPU, &mh_c, sizeof(mh_c), NULL, 0, &ret, NULL);
   }

   MT6899_GPU_HANDLE_IN mh_h = { hbo_out.Handle };
   MT6899_GPU_BO_MAP_OUT map_h = {0};
   if (DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_MAP_CPU, &mh_h, sizeof(mh_h), &map_h, sizeof(map_h), &ret, NULL)) {
      uint8_t *base = (uint8_t *)(uintptr_t)map_h.UserVa;
      for (uint32_t i = 0; i < nchunks; i++) {
         uint8_t *hdr = base + (size_t)i * (size_t)chunk_sz;
         memset(hdr, 0, 64);
         if (i + 1 < nchunks) {
            uint64_t next_va = chunks_va + (uint64_t)(i + 1) * chunk_sz;
            *(uint64_t *)hdr = (next_va & ~0xFFFULL) | (chunk_sz >> 12);
         }
      }
      MemoryBarrier();
      DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_UNMAP_CPU, &mh_h, sizeof(mh_h), NULL, 0, &ret, NULL);
   }

   MT6899_GPU_VM_BIND_IN b1 = { req->vm_id, MT6899_VM_OP_MAP, cbo_out.Handle,
                                MT6899_VM_FLAG_NOEXEC | MT6899_VM_FLAG_UNCACHED, 0, ctx_va, 4096ULL };
   MT6899_GPU_VM_BIND_IN b2 = { req->vm_id, MT6899_VM_OP_MAP, hbo_out.Handle,
                                MT6899_VM_FLAG_NOEXEC, 0, chunks_va, total_chunks_sz };
   BOOL ok = DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_VM_BIND, &b1, sizeof(b1), NULL, 0, &ret, NULL) &&
             DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_VM_BIND, &b2, sizeof(b2), NULL, 0, &ret, NULL);
   if (!ok) {
      MT6899_GPU_HANDLE_IN d1 = { cbo_out.Handle }, d2 = { hbo_out.Handle };
      DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_DESTROY, &d2, sizeof(d2), NULL, 0, &ret, NULL);
      DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_DESTROY, &d1, sizeof(d1), NULL, 0, &ret, NULL);
      ReleaseSRWLockExclusive(&pfd->lock);
      errno = ENOMEM;
      return -1;
   }

   pfd->heaps[slot].in_use = true;
   pfd->heaps[slot].vm_id = req->vm_id;
   pfd->heaps[slot].ctx_bo = cbo_out.Handle;
   pfd->heaps[slot].ctx_va = ctx_va;
   pfd->heaps[slot].ctx_size = 4096ULL;
   pfd->heaps[slot].chunks_bo = hbo_out.Handle;
   pfd->heaps[slot].chunks_va = chunks_va;
   pfd->heaps[slot].chunks_size = total_chunks_sz;
   ReleaseSRWLockExclusive(&pfd->lock);

   req->handle = (uint32_t)(slot + 1);
   req->tiler_heap_ctx_gpu_va = ctx_va;
   req->first_heap_chunk_gpu_va = chunks_va;
   return 0;
}

int
drmIoctl(int fd, unsigned long request, void *arg)
{
   struct win_panthor_fd *pfd = get_fd(fd);
   if (!pfd) {
      errno = EBADF;
      return -1;
   }
   DWORD ret = 0;

   if (request == DRM_IOCTL_PANTHOR_DEV_QUERY)
      return handle_dev_query(pfd, (struct drm_panthor_dev_query *)arg);

   if (request == DRM_IOCTL_PANTHOR_SET_USER_MMIO_OFFSET)
      return 0;

   if (request == DRM_IOCTL_PANTHOR_BO_CREATE) {
      struct drm_panthor_bo_create *req = (struct drm_panthor_bo_create *)arg;
      ULONG kflags = (req->flags & DRM_PANTHOR_BO_WB_MMAP) ? MT6899_BO_FLAG_CACHED : 0;
      MT6899_GPU_BO_CREATE_IN in = { req->size, kflags, 0 };
      MT6899_GPU_BO_CREATE_OUT out = {0};
      if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_CREATE, &in, sizeof(in), &out, sizeof(out), &ret, NULL)) {
         errno = ENOMEM;
         return -1;
      }
      req->handle = out.Handle;
      req->size = out.Size;
      return 0;
   }

   if (request == DRM_IOCTL_PANTHOR_BO_MMAP_OFFSET) {
      struct drm_panthor_bo_mmap_offset *req = (struct drm_panthor_bo_mmap_offset *)arg;
      req->offset = WIN_BO_MMAP_TAG | ((uint64_t)req->handle << 20);
      return 0;
   }

   if (request == DRM_IOCTL_PANTHOR_BO_SET_LABEL)
      return 0;

   if (request == DRM_IOCTL_PANTHOR_BO_QUERY_INFO) {
      struct drm_panthor_bo_query_info *req = (struct drm_panthor_bo_query_info *)arg;
      req->extra_flags = 0;
      return 0;
   }

   if (request == DRM_IOCTL_PANTHOR_BO_SYNC) {
      struct drm_panthor_bo_sync *req = (struct drm_panthor_bo_sync *)arg;
      const uint8_t *base = (const uint8_t *)(uintptr_t)req->ops.array;
      MT6899_GPU_BO_SYNC_IN sin = {0};
      for (uint32_t i = 0; i < req->ops.count; i++) {
         const struct drm_panthor_bo_sync_op *op =
            (const struct drm_panthor_bo_sync_op *)(base + (size_t)i * req->ops.stride);
         sin.Ops[sin.OpCount].BoHandle = op->handle;
         sin.Ops[sin.OpCount].Type =
            (op->type == DRM_PANTHOR_BO_SYNC_CPU_CACHE_FLUSH)
               ? MT6899_BO_SYNC_FLUSH
               : MT6899_BO_SYNC_FLUSH_INVALIDATE;
         sin.Ops[sin.OpCount].Offset = op->offset;
         sin.Ops[sin.OpCount].Size = op->size;
         sin.OpCount++;
         if (sin.OpCount == MT6899_MAX_SYNC_OPS) {
            if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_SYNC,
                                 &sin, sizeof(sin), NULL, 0, &ret, NULL)) {
               errno = EIO;
               return -1;
            }
            sin.OpCount = 0;
         }
      }
      if (sin.OpCount > 0) {
         if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_BO_SYNC,
                              &sin, sizeof(sin), NULL, 0, &ret, NULL)) {
            errno = EIO;
            return -1;
         }
      }
      return 0;
   }

   if (request == DRM_IOCTL_GEM_CLOSE) {
      struct drm_gem_close *req = (struct drm_gem_close *)arg;
      return drmCloseBufferHandle(fd, req->handle);
   }

   if (request == DRM_IOCTL_PANTHOR_VM_CREATE) {
      struct drm_panthor_vm_create *req = (struct drm_panthor_vm_create *)arg;
      MT6899_GPU_VM_CREATE_IN in = {0};
      MT6899_GPU_VM_CREATE_OUT out = {0};
      if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_VM_CREATE, &in, sizeof(in), &out, sizeof(out), &ret, NULL)) {
         errno = ENOMEM;
         return -1;
      }
      req->id = out.VmId;
      return 0;
   }

   if (request == DRM_IOCTL_PANTHOR_VM_DESTROY) {
      struct drm_panthor_vm_destroy *req = (struct drm_panthor_vm_destroy *)arg;
      MT6899_GPU_HANDLE_IN in = { req->id };
      if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_VM_DESTROY, &in, sizeof(in), NULL, 0, &ret, NULL)) {
         errno = EINVAL;
         return -1;
      }
      return 0;
   }

   if (request == DRM_IOCTL_PANTHOR_VM_GET_STATE) {
      struct drm_panthor_vm_get_state *req = (struct drm_panthor_vm_get_state *)arg;
      req->state = DRM_PANTHOR_VM_STATE_USABLE;
      return 0;
   }

   if (request == DRM_IOCTL_PANTHOR_VM_BIND) {
      struct drm_panthor_vm_bind *req = (struct drm_panthor_vm_bind *)arg;
      const uint8_t *base = (const uint8_t *)(uintptr_t)req->ops.array;
      for (uint32_t i = 0; i < req->ops.count; i++) {
         const struct drm_panthor_vm_bind_op *op =
            (const struct drm_panthor_vm_bind_op *)(base + (size_t)i * req->ops.stride);
         process_sync_ops(fd, &op->syncs, false);

         uint32_t op_type = op->flags & DRM_PANTHOR_VM_BIND_OP_TYPE_MASK;
         if (op_type == DRM_PANTHOR_VM_BIND_OP_TYPE_MAP ||
             op_type == DRM_PANTHOR_VM_BIND_OP_TYPE_UNMAP) {
            MT6899_GPU_VM_BIND_IN bin = {0};
            bin.VmId = req->vm_id;
            bin.Op = (op_type == DRM_PANTHOR_VM_BIND_OP_TYPE_MAP) ? MT6899_VM_OP_MAP : MT6899_VM_OP_UNMAP;
            bin.BoHandle = op->bo_handle;
            bin.BoOffset = op->bo_offset;
            bin.GpuVa = op->va;
            bin.Size = op->size;
            if (op->flags & DRM_PANTHOR_VM_BIND_OP_MAP_READONLY)
               bin.Flags |= MT6899_VM_FLAG_READONLY;
            if (op->flags & DRM_PANTHOR_VM_BIND_OP_MAP_NOEXEC)
               bin.Flags |= MT6899_VM_FLAG_NOEXEC;
            if (op->flags & DRM_PANTHOR_VM_BIND_OP_MAP_UNCACHED)
               bin.Flags |= MT6899_VM_FLAG_UNCACHED;
            if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_VM_BIND, &bin, sizeof(bin), NULL, 0, &ret, NULL)) {
               errno = EIO;
               return -1;
            }
         }

         process_sync_ops(fd, &op->syncs, true);
      }
      return 0;
   }

   if (request == DRM_IOCTL_PANTHOR_TILER_HEAP_CREATE)
      return handle_tiler_heap_create(pfd, (struct drm_panthor_tiler_heap_create *)arg);

   if (request == DRM_IOCTL_PANTHOR_TILER_HEAP_DESTROY) {
      struct drm_panthor_tiler_heap_destroy *req = (struct drm_panthor_tiler_heap_destroy *)arg;
      if (req->handle >= 1 && req->handle <= MAX_TILER_HEAPS) {
         AcquireSRWLockExclusive(&pfd->lock);
         destroy_tiler_heap_locked(pfd, &pfd->heaps[req->handle - 1]);
         ReleaseSRWLockExclusive(&pfd->lock);
      }
      return 0;
   }

   if (request == DRM_IOCTL_PANTHOR_GROUP_CREATE) {
      struct drm_panthor_group_create *req = (struct drm_panthor_group_create *)arg;
      MT6899_GPU_GROUP_CREATE_IN in = {0};
      in.VmId = req->vm_id;
      in.QueueCount = req->queues.count;
      in.Priority = req->priority;
      in.ComputeCoreMask = req->compute_core_mask;
      in.FragmentCoreMask = req->fragment_core_mask;
      in.TilerCoreMask = req->tiler_core_mask;
      MT6899_GPU_GROUP_CREATE_OUT out = {0};
      if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_GROUP_CREATE, &in, sizeof(in), &out, sizeof(out), &ret, NULL)) {
         errno = EIO;
         return -1;
      }
      req->group_handle = out.GroupHandle;
      return 0;
   }

   if (request == DRM_IOCTL_PANTHOR_GROUP_DESTROY) {
      struct drm_panthor_group_destroy *req = (struct drm_panthor_group_destroy *)arg;
      MT6899_GPU_HANDLE_IN in = { req->group_handle };
      if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_GROUP_DESTROY, &in, sizeof(in), NULL, 0, &ret, NULL)) {
         errno = EINVAL;
         return -1;
      }
      return 0;
   }

   if (request == DRM_IOCTL_PANTHOR_GROUP_GET_STATE) {
      struct drm_panthor_group_get_state *req = (struct drm_panthor_group_get_state *)arg;
      MT6899_GPU_HANDLE_IN in = { req->group_handle };
      MT6899_GPU_GROUP_STATE_OUT out = {0};
      if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_GROUP_GET_STATE, &in, sizeof(in), &out, sizeof(out), &ret, NULL)) {
         errno = EINVAL;
         return -1;
      }
      req->state = out.StateFlags;
      req->fatal_queues = out.FatalQueues;
      return 0;
   }

   if (request == DRM_IOCTL_PANTHOR_GROUP_SUBMIT) {
      struct drm_panthor_group_submit *req = (struct drm_panthor_group_submit *)arg;
      const uint8_t *base = (const uint8_t *)(uintptr_t)req->queue_submits.array;

      /* Compute touched subqueue mask for same-queue FIFO fast path */
      uint32_t submit_touched_mask = 0;
      for (uint32_t i = 0; i < req->queue_submits.count; i++) {
         const struct drm_panthor_queue_submit *qs =
            (const struct drm_panthor_queue_submit *)(base + (size_t)i * req->queue_submits.stride);
         if (qs->stream_size > 0 && qs->queue_index < 32)
            submit_touched_mask |= (1u << qs->queue_index);
      }
      bool single_subq = (submit_touched_mask != 0) &&
                         ((submit_touched_mask & (submit_touched_mask - 1u)) == 0u);
      bool use_async = win_async_submit_enabled();
      bool use_async2 = use_async &&
                        InterlockedCompareExchange(&g_async2_supported, 0, 0) != 0;
      bool use_gpu_sync_wait = use_async2 && win_gpu_sync_wait_enabled() &&
                               submit_touched_mask != 0;
      uint32_t gpu_wait_mask = 0;
      uint64_t gpu_wait_fence[4] = {0, 0, 0, 0};

      /* 1. Wait on all input WAIT syncops (GPU-side CsfSyncWait64 when async2 enabled) */
      for (uint32_t i = 0; i < req->queue_submits.count; i++) {
         const struct drm_panthor_queue_submit *qs =
            (const struct drm_panthor_queue_submit *)(base + (size_t)i * req->queue_submits.stride);
         if (!qs->syncs.count || !qs->syncs.array)
            continue;
         const uint8_t *sbase = (const uint8_t *)(uintptr_t)qs->syncs.array;
         for (uint32_t j = 0; j < qs->syncs.count; j++) {
            const struct drm_panthor_sync_op *op =
               (const struct drm_panthor_sync_op *)(sbase + (size_t)j * qs->syncs.stride);
            if ((op->flags & DRM_PANTHOR_SYNC_OP_SIGNAL) != 0)
               continue;
            bool is_tl = (op->flags & DRM_PANTHOR_SYNC_OP_HANDLE_TYPE_MASK) ==
                         DRM_PANTHOR_SYNC_OP_HANDLE_TYPE_TIMELINE_SYNCOBJ;
            uint32_t h = op->handle;
            uint64_t pt = op->timeline_value;

            if ((single_subq || use_gpu_sync_wait) && h > 0 && h < MAX_SYNCOBJS) {
               bool skip_wait = false;
               AcquireSRWLockShared(&g_sync_lock);
               const struct win_syncobj *s = &g_syncobjs[h];
               if (s->in_use && s->gpu.active &&
                   s->gpu.fd == fd &&
                   s->gpu.group_handle == req->group_handle &&
                   ((!is_tl && s->gpu_point >= 1) || (is_tl && s->gpu_point >= pt))) {
                  if (single_subq && s->gpu.touched_mask == submit_touched_mask) {
                     skip_wait = true;
                  } else if (use_gpu_sync_wait) {
                     gpu_wait_mask |= s->gpu.touched_mask;
                     for (int k = 0; k < 4; k++) {
                        if ((s->gpu.touched_mask & (1u << k)) != 0u &&
                            s->gpu.target_fence[k] > gpu_wait_fence[k]) {
                           gpu_wait_fence[k] = s->gpu.target_fence[k];
                        }
                     }
                     skip_wait = true;
                  }
               }
               ReleaseSRWLockShared(&g_sync_lock);
               if (skip_wait)
                  continue;
            }
            int r = drmSyncobjTimelineWait(fd, &h, is_tl ? &pt : NULL, 1,
                                           INT64_MAX, DRM_SYNCOBJ_WAIT_FLAGS_WAIT_ALL, NULL);
            if (r != 0)
               return r;
         }
      }

      /* 2. Pack and submit all streams in batches of up to 64 (async2 -> async -> sync fallback) */
      MT6899_GPU_GROUP_SUBMIT_ASYNC2_IN bin2 = {0};
      MT6899_GPU_GROUP_SUBMIT_BATCH_IN bin = {0};
      MT6899_GPU_GROUP_SUBMIT_BATCH_OUT bout = {0};
      MT6899_GPU_GROUP_SUBMIT_ASYNC_OUT aout = {0};
      struct win_gpu_fence submitted_fence = {0};
      submitted_fence.fd = fd;
      submitted_fence.group_handle = req->group_handle;
      bool used_async = false;
      bool any_submitted = false;
      bool first_chunk = true;
      ULONG submit_flags = 0;
      if (win_skip_vt_flush_enabled())
         submit_flags |= MT6899_SUBMIT_FLAG_SKIP_VT_FLUSH;
      if (win_l2_clean_only_enabled())
         submit_flags |= MT6899_SUBMIT_FLAG_CLEAN_ONLY;

      bin2.GroupHandle = req->group_handle;
      bin2.Flags = submit_flags;
      bin2.TimeoutMs = 5000;
      bin.GroupHandle = req->group_handle;
      bin.Flags = submit_flags;
      bin.TimeoutMs = 5000;
      for (uint32_t i = 0; i <= req->queue_submits.count; i++) {
         bool flush_now = (i == req->queue_submits.count);
         if (!flush_now) {
            const struct drm_panthor_queue_submit *qs =
               (const struct drm_panthor_queue_submit *)(base + (size_t)i * req->queue_submits.stride);
            if (qs->stream_size == 0)
               continue;
            bin.Entries[bin.EntryCount].QueueIdx = qs->queue_index;
            bin.Entries[bin.EntryCount].StreamSize = qs->stream_size;
            bin.Entries[bin.EntryCount].StreamGpuVa = qs->stream_addr;
            bin2.Entries[bin.EntryCount] = bin.Entries[bin.EntryCount];
            bin.EntryCount++;
            bin2.EntryCount = bin.EntryCount;
            if (bin.EntryCount == MT6899_MAX_BATCH_ENTRIES)
               flush_now = true;
         }
         if (!flush_now || bin.EntryCount == 0)
            continue;

         any_submitted = true;
         bool chunk_async_ok = false;
         if (win_async_submit_enabled() && InterlockedCompareExchange(&g_async2_supported, 0, 0) != 0) {
            if (first_chunk && gpu_wait_mask != 0) {
               bin2.WaitMask = gpu_wait_mask;
               for (int k = 0; k < 4; k++)
                  bin2.WaitFence[k] = gpu_wait_fence[k];
            } else {
               bin2.WaitMask = 0;
               for (int k = 0; k < 4; k++)
                  bin2.WaitFence[k] = 0;
            }
            memset(&aout, 0, sizeof(aout));
            if (DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_GROUP_SUBMIT_ASYNC2,
                                &bin2, sizeof(bin2), &aout, sizeof(aout), &ret, NULL)) {
               chunk_async_ok = true;
               used_async = true;
               first_chunk = false;
               struct win_gpu_fence cf = {0};
               cf.active = true;
               cf.fd = fd;
               cf.group_handle = req->group_handle;
               cf.touched_mask = aout.TouchedMask;
               for (int k = 0; k < 4; k++)
                  cf.target_fence[k] = aout.TargetFence[k];
               gpu_fence_merge(&submitted_fence, &cf);
            } else {
               DWORD err = GetLastError();
               if (err == ERROR_INVALID_FUNCTION || err == ERROR_NOT_SUPPORTED) {
                  InterlockedExchange(&g_async2_supported, 0);
                  if (first_chunk && gpu_wait_mask != 0) {
                     MT6899_GPU_GROUP_WAIT_IN win = {0};
                     MT6899_GPU_GROUP_WAIT_OUT wout = {0};
                     win.GroupHandle = req->group_handle;
                     win.TouchedMask = gpu_wait_mask;
                     win.TimeoutMs = 5000;
                     for (int k = 0; k < 4; k++)
                        win.TargetFence[k] = gpu_wait_fence[k];
                     DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_GROUP_WAIT,
                                     &win, sizeof(win), &wout, sizeof(wout), &ret, NULL);
                     gpu_wait_mask = 0;
                  }
               } else {
                  errno = EIO;
                  return -1;
               }
            }
         }
         if (!chunk_async_ok && win_async_submit_enabled()) {
            if (first_chunk && gpu_wait_mask != 0) {
               MT6899_GPU_GROUP_WAIT_IN win = {0};
               MT6899_GPU_GROUP_WAIT_OUT wout = {0};
               win.GroupHandle = req->group_handle;
               win.TouchedMask = gpu_wait_mask;
               win.TimeoutMs = 5000;
               for (int k = 0; k < 4; k++)
                  win.TargetFence[k] = gpu_wait_fence[k];
               DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_GROUP_WAIT,
                               &win, sizeof(win), &wout, sizeof(wout), &ret, NULL);
               gpu_wait_mask = 0;
            }
            memset(&aout, 0, sizeof(aout));
            if (DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_GROUP_SUBMIT_ASYNC,
                                &bin, sizeof(bin), &aout, sizeof(aout), &ret, NULL)) {
               chunk_async_ok = true;
               used_async = true;
               first_chunk = false;
               struct win_gpu_fence cf = {0};
               cf.active = true;
               cf.fd = fd;
               cf.group_handle = req->group_handle;
               cf.touched_mask = aout.TouchedMask;
               for (int k = 0; k < 4; k++)
                  cf.target_fence[k] = aout.TargetFence[k];
               gpu_fence_merge(&submitted_fence, &cf);
            } else {
               DWORD err = GetLastError();
               if (err == ERROR_INVALID_FUNCTION || err == ERROR_INVALID_PARAMETER || err == ERROR_NOT_SUPPORTED) {
                  InterlockedExchange(&g_async_supported, 0);
               } else {
                  errno = EIO;
                  return -1;
               }
            }
         }
         if (!chunk_async_ok) {
            if (!DeviceIoControl(pfd->hdev, IOCTL_MT6899GPU_GROUP_SUBMIT_BATCH,
                                 &bin, sizeof(bin), &bout, sizeof(bout), &ret, NULL)) {
               errno = EIO;
               return -1;
            }
            first_chunk = false;
         }
         bin.EntryCount = 0;
         bin2.EntryCount = 0;
      }

      /* 3. Signal all output SIGNAL syncops (attach GPU fence if submitted async) */
      if (any_submitted && used_async && submitted_fence.active) {
         AcquireSRWLockExclusive(&g_sync_lock);
         for (uint32_t i = 0; i < req->queue_submits.count; i++) {
            const struct drm_panthor_queue_submit *qs =
               (const struct drm_panthor_queue_submit *)(base + (size_t)i * req->queue_submits.stride);
            if (!qs->syncs.count || !qs->syncs.array)
               continue;
            const uint8_t *sbase = (const uint8_t *)(uintptr_t)qs->syncs.array;
            for (uint32_t j = 0; j < qs->syncs.count; j++) {
               const struct drm_panthor_sync_op *op =
                  (const struct drm_panthor_sync_op *)(sbase + (size_t)j * qs->syncs.stride);
               if ((op->flags & DRM_PANTHOR_SYNC_OP_SIGNAL) == 0)
                  continue;
               uint32_t h = op->handle;
               if (h == 0 || h >= MAX_SYNCOBJS || !g_syncobjs[h].in_use)
                  continue;
               bool is_tl = (op->flags & DRM_PANTHOR_SYNC_OP_HANDLE_TYPE_MASK) ==
                            DRM_PANTHOR_SYNC_OP_HANDLE_TYPE_TIMELINE_SYNCOBJ;
               struct win_syncobj *s = &g_syncobjs[h];
               gpu_fence_merge(&s->gpu, &submitted_fence);
               if (is_tl) {
                  s->has_timeline = true;
                  uint64_t pt = op->timeline_value;
                  if (pt == 0) {
                     s->signaled = false;
                     if (s->gpu_point < 1) s->gpu_point = 1;
                  } else if (pt > s->gpu_point) {
                     s->gpu_point = pt;
                  }
               } else {
                  s->signaled = false;
                  s->gpu_point = 1;
               }
            }
         }
         WakeAllConditionVariable(&g_sync_cv);
         ReleaseSRWLockExclusive(&g_sync_lock);
      } else {
         for (uint32_t i = 0; i < req->queue_submits.count; i++) {
            const struct drm_panthor_queue_submit *qs =
               (const struct drm_panthor_queue_submit *)(base + (size_t)i * req->queue_submits.stride);
            process_sync_ops(fd, &qs->syncs, true);
         }
      }
      return 0;
   }

   errno = ENOTTY;
   return -1;
}
