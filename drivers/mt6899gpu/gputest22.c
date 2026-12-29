#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include "mt6899gpu.h"

static ULONGLONG CsfMove48(UCHAR dst, ULONGLONG imm) {
    return (1ULL << 56) | ((ULONGLONG)dst << 48) | (imm & 0xFFFFFFFFFFFFULL);
}
static ULONGLONG CsfMove32(UCHAR dst, ULONG imm) {
    return (2ULL << 56) | ((ULONGLONG)dst << 48) | (ULONGLONG)imm;
}
static ULONGLONG CsfStoreMultiple(UCHAR base, UCHAR addr, USHORT mask, SHORT off) {
    return (21ULL << 56) | ((ULONGLONG)base << 48) | ((ULONGLONG)addr << 40) |
           ((ULONGLONG)mask << 16) | (ULONGLONG)(USHORT)off;
}
static ULONGLONG CsfFlushCache2(UCHAR l2, UCHAR lsc, UCHAR other, USHORT waitMask, UCHAR sig) {
    return (36ULL << 56) | ((ULONGLONG)(sig & 0xF) << 48) | ((ULONGLONG)waitMask << 16) |
           ((ULONGLONG)(other & 0xF) << 8) | ((ULONGLONG)(lsc & 0xF) << 4) | (ULONGLONG)(l2 & 0xF);
}
static ULONGLONG CsfSyncSet64(UCHAR addr, UCHAR data, USHORT waitMask) {
    return (52ULL << 56) | ((ULONGLONG)addr << 40) | ((ULONGLONG)data << 32) |
           ((ULONGLONG)waitMask << 16);
}
static ULONGLONG CsfSyncWait64(UCHAR addr, UCHAR data, UCHAR cond) {
    return (53ULL << 56) | ((ULONGLONG)addr << 40) | ((ULONGLONG)data << 32) |
           ((ULONGLONG)(cond & 0xF) << 28);
}

int main(void) {
    HANDLE h = CreateFileA(MT6899GPU_USER_PATH, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        printf("OPEN_FAIL err=%lu\n", GetLastError());
        return 1;
    }

    DWORD ret = 0;
    MT6899_GPU_DEV_PROPS props = {0};
    if (!DeviceIoControl(h, IOCTL_MT6899GPU_DEV_QUERY, NULL, 0, &props, sizeof(props), &ret, NULL)) {
        printf("DEV_QUERY fail err=%lu\n", GetLastError());
        CloseHandle(h);
        return 2;
    }
    printf("PROPS GpuId=0x%08lX CsfId=0x%08lX MMUF=0x%08lX\n", props.GpuId, props.CsfId, props.MmuFeatures);

    MT6899_GPU_SET_OPP_IN oppIn = { 0, 0 };
    MT6899_GPU_SET_OPP_OUT oppOut = {0};
    DeviceIoControl(h, IOCTL_MT6899GPU_SET_OPP, &oppIn, sizeof(oppIn), &oppOut, sizeof(oppOut), &ret, NULL);
    printf("SET_OPP reply=%ld gpuOpp=%lu stackOpp=%lu\n", oppOut.Reply, oppOut.AppliedGpuOpp, oppOut.AppliedStackOpp);

    MT6899_GPU_VM_CREATE_IN vmIn = {0};
    MT6899_GPU_VM_CREATE_OUT vmOut = {0};
    if (!DeviceIoControl(h, IOCTL_MT6899GPU_VM_CREATE, &vmIn, sizeof(vmIn), &vmOut, sizeof(vmOut), &ret, NULL)) {
        printf("VM_CREATE fail err=%lu\n", GetLastError());
        CloseHandle(h);
        return 3;
    }
    printf("VM_CREATE vmId=%lu asNum=%lu\n", vmOut.VmId, vmOut.AsNum);

    // 64 KB BO mapped at high 47-bit VA!
    MT6899_GPU_BO_CREATE_IN boIn = { 65536ULL, 0, 0 };
    MT6899_GPU_BO_CREATE_OUT boOut = {0};
    if (!DeviceIoControl(h, IOCTL_MT6899GPU_BO_CREATE, &boIn, sizeof(boIn), &boOut, sizeof(boOut), &ret, NULL)) {
        printf("BO_CREATE fail err=%lu\n", GetLastError());
        CloseHandle(h);
        return 4;
    }
    MT6899_GPU_HANDLE_IN hIn = { boOut.Handle };
    MT6899_GPU_BO_MAP_OUT m1 = {0}, m2 = {0};
    if (!DeviceIoControl(h, IOCTL_MT6899GPU_BO_MAP_CPU, &hIn, sizeof(hIn), &m1, sizeof(m1), &ret, NULL) ||
        !DeviceIoControl(h, IOCTL_MT6899GPU_BO_MAP_CPU, &hIn, sizeof(hIn), &m2, sizeof(m2), &ret, NULL)) {
        printf("BO_MAP_CPU fail err=%lu\n", GetLastError());
        CloseHandle(h);
        return 5;
    }
    printf("BO_MAP refcount test: m1=0x%llX m2=0x%llX match=%d\n", m1.UserVa, m2.UserVa, m1.UserVa == m2.UserVa);
    // Unmap once -> mapping MUST stay valid!
    if (!DeviceIoControl(h, IOCTL_MT6899GPU_BO_UNMAP_CPU, &hIn, sizeof(hIn), NULL, 0, &ret, NULL)) {
        printf("BO_UNMAP_CPU #1 fail\n");
        CloseHandle(h);
        return 6;
    }

    const ULONGLONG highVa = 0x00007FFFFFF00000ULL;
    MT6899_GPU_VM_BIND_IN bindIn = {0};
    bindIn.VmId = vmOut.VmId;
    bindIn.Op = MT6899_VM_OP_MAP;
    bindIn.BoHandle = boOut.Handle;
    bindIn.Flags = MT6899_VM_FLAG_NOEXEC | MT6899_VM_FLAG_UNCACHED;
    bindIn.BoOffset = 0;
    bindIn.GpuVa = highVa;
    bindIn.Size = 65536ULL;
    if (!DeviceIoControl(h, IOCTL_MT6899GPU_VM_BIND, &bindIn, sizeof(bindIn), NULL, 0, &ret, NULL)) {
        printf("VM_BIND high47 fail err=%lu\n", GetLastError());
        CloseHandle(h);
        return 7;
    }
    printf("VM_BIND high47 VA=0x%llX OK\n", highVa);

    volatile ULONGLONG *buf = (volatile ULONGLONG *)(uintptr_t)m1.UserVa;
    memset((void *)m1.UserVa, 0, 65536);

    // Layout inside BO:
    // 0x0000: Q0 stream
    // 0x0100: Q1 stream
    // 0x0200: Q2 stream
    // 0x1000: outputs [0]=Q0, [1]=Q1, [2]=Q2
    // 0x2000: cross-queue syncs: [0]=s01, [1]=s12
    const ULONGLONG s0Va = highVa + 0x0000ULL;
    const ULONGLONG s1Va = highVa + 0x0100ULL;
    const ULONGLONG s2Va = highVa + 0x0200ULL;
    const ULONGLONG outVa = highVa + 0x1000ULL;
    const ULONGLONG sy01Va = highVa + 0x2000ULL;
    const ULONGLONG sy12Va = highVa + 0x2008ULL;

    // CS Condition: 0=LE, 1=GT (check with v12.xml - using 1=GT: wait until > 0)
    // Q2 waits on s12 > 0 BEFORE Q1 or Q0 even finish — submitted in reverse order Q2, Q1, Q0!
    // If kernel didn't launch concurrently, this would guaranteed DEADLOCK!
    volatile ULONGLONG *q2 = buf + (0x0200 / 8);
    q2[0] = CsfMove48(2, sy12Va);
    q2[1] = CsfMove32(4, 0);
    q2[2] = CsfMove32(5, 0);
    q2[3] = CsfSyncWait64(2, 4, 1); // GT 0
    q2[4] = CsfMove48(2, outVa + 16);
    q2[5] = CsfMove32(4, 0x66666666U);
    q2[6] = CsfMove32(5, 0x55555555U);
    q2[7] = CsfStoreMultiple(4, 2, 0x3, 0);
    q2[8] = CsfFlushCache2(3, 3, 2, 0xFFFF, 0);

    volatile ULONGLONG *q1 = buf + (0x0100 / 8);
    q1[0] = CsfMove48(2, sy01Va);
    q1[1] = CsfMove32(4, 0);
    q1[2] = CsfMove32(5, 0);
    q1[3] = CsfSyncWait64(2, 4, 1); // GT 0
    q1[4] = CsfMove48(2, outVa + 8);
    q1[5] = CsfMove32(4, 0x44444444U);
    q1[6] = CsfMove32(5, 0x33333333U);
    q1[7] = CsfStoreMultiple(4, 2, 0x3, 0);
    q1[8] = CsfMove48(2, sy12Va);
    q1[9] = CsfMove32(4, 1);
    q1[10] = CsfMove32(5, 0);
    q1[11] = CsfSyncSet64(2, 4, 0xFFFF);

    volatile ULONGLONG *q0 = buf + (0x0000 / 8);
    q0[0] = CsfMove48(2, outVa + 0);
    q0[1] = CsfMove32(4, 0x22222222U);
    q0[2] = CsfMove32(5, 0x11111111U);
    q0[3] = CsfStoreMultiple(4, 2, 0x3, 0);
    q0[4] = CsfMove48(2, sy01Va);
    q0[5] = CsfMove32(4, 1);
    q0[6] = CsfMove32(5, 0);
    q0[7] = CsfSyncSet64(2, 4, 0xFFFF);
    MemoryBarrier();

    MT6899_GPU_GROUP_CREATE_IN gcIn = {0};
    gcIn.VmId = vmOut.VmId;
    gcIn.QueueCount = 3;
    MT6899_GPU_GROUP_CREATE_OUT gcOut = {0};
    if (!DeviceIoControl(h, IOCTL_MT6899GPU_GROUP_CREATE, &gcIn, sizeof(gcIn), &gcOut, sizeof(gcOut), &ret, NULL)) {
        printf("GROUP_CREATE fail err=%lu\n", GetLastError());
        CloseHandle(h);
        return 8;
    }
    printf("GROUP_CREATE handle=%lu slot=%lu qCount=%lu\n", gcOut.GroupHandle, gcOut.CsgSlot, gcOut.QueueCount);

    // Reverse order: Q2 (waits on s12), Q1 (waits on s01, signals s12), Q0 (signals s01)!
    MT6899_GPU_GROUP_SUBMIT_BATCH_IN bIn = {0};
    bIn.GroupHandle = gcOut.GroupHandle;
    bIn.EntryCount = 3;
    bIn.TimeoutMs = 3000;
    bIn.Entries[0].QueueIdx = 2; bIn.Entries[0].StreamGpuVa = s2Va; bIn.Entries[0].StreamSize = 9 * 8;
    bIn.Entries[1].QueueIdx = 1; bIn.Entries[1].StreamGpuVa = s1Va; bIn.Entries[1].StreamSize = 12 * 8;
    bIn.Entries[2].QueueIdx = 0; bIn.Entries[2].StreamGpuVa = s0Va; bIn.Entries[2].StreamSize = 8 * 8;

    MT6899_GPU_GROUP_SUBMIT_BATCH_OUT bOut = {0};
    if (!DeviceIoControl(h, IOCTL_MT6899GPU_GROUP_SUBMIT_BATCH, &bIn, sizeof(bIn), &bOut, sizeof(bOut), &ret, NULL)) {
        printf("BATCH fail err=%lu fault=0x%08lX@0x%llX\n", GetLastError(), bOut.AsFaultStatus, bOut.AsFaultAddr);
        CloseHandle(h);
        return 9;
    }

    MemoryBarrier();
    ULONGLONG r0 = buf[0x1000 / 8 + 0];
    ULONGLONG r1 = buf[0x1000 / 8 + 1];
    ULONGLONG r2 = buf[0x1000 / 8 + 2];
    ULONGLONG s01 = buf[0x2000 / 8 + 0];
    ULONGLONG s12 = buf[0x2000 / 8 + 1];
    int ok = (r0 == 0x1111111122222222ULL && r1 == 0x3333333344444444ULL &&
              r2 == 0x5555555566666666ULL && s01 == 1ULL && s12 == 1ULL &&
              bOut.CompletedCount == 3 && bOut.AsFaultStatus == 0);
    printf("BATCH_OK=%d completed=%lu elapsed=%llu us fault=0x%08lX\n",
           ok, bOut.CompletedCount, bOut.ElapsedUs, bOut.AsFaultStatus);
    printf("OUT r0=0x%016llX r1=0x%016llX r2=0x%016llX s01=%llu s12=%llu\n", r0, r1, r2, s01, s12);

    DeviceIoControl(h, IOCTL_MT6899GPU_BO_UNMAP_CPU, &hIn, sizeof(hIn), NULL, 0, &ret, NULL);
    MT6899_GPU_HANDLE_IN gH = { gcOut.GroupHandle };
    DeviceIoControl(h, IOCTL_MT6899GPU_GROUP_DESTROY, &gH, sizeof(gH), NULL, 0, &ret, NULL);
    MT6899_GPU_HANDLE_IN vH = { vmOut.VmId };
    DeviceIoControl(h, IOCTL_MT6899GPU_VM_DESTROY, &vH, sizeof(vH), NULL, 0, &ret, NULL);
    DeviceIoControl(h, IOCTL_MT6899GPU_BO_DESTROY, &hIn, sizeof(hIn), NULL, 0, &ret, NULL);
    CloseHandle(h);
    return ok ? 0 : 10;
}
