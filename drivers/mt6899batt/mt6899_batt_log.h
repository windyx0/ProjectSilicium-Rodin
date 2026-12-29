#ifndef _MT6899_BATT_LOG_H_
#define _MT6899_BATT_LOG_H_

#include <ntddk.h>
#include <wdf.h>
#include <stdarg.h>
#include <ntstrsafe.h>

#define BATT_LOG_PATH_W   L"\\SystemRoot\\mt6899batt.log"
#define BATT_LOG_MAX_BYTES (512UL * 1024UL)

typedef struct _BATT_LOGGER {
    WDFWAITLOCK Lock;
    ULONG       BytesWritten;
    ULONGLONG   StartTimeMs;
    BOOLEAN     Initialized;
    BOOLEAN     Disabled;
} BATT_LOGGER, *PBATT_LOGGER;

static __inline ULONGLONG BattTickMs(VOID) {
    return KeQueryInterruptTime() / 10000ULL;
}

static __inline VOID BattLogRawAppend(_In_ PBATT_LOGGER Log, _In_z_ const CHAR *Text, _In_ ULONG Len) {
    if (!Log || !Log->Initialized || Log->Disabled || Len == 0) return;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;
    if (Log->BytesWritten + Len > BATT_LOG_MAX_BYTES) {
        Log->Disabled = TRUE;
        return;
    }

    UNICODE_STRING path;
    RtlInitUnicodeString(&path, BATT_LOG_PATH_W);

    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    HANDLE hFile = NULL;
    IO_STATUS_BLOCK iosb;
    RtlZeroMemory(&iosb, sizeof(iosb));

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
        return;
    }

    LARGE_INTEGER offset;
    offset.QuadPart = -1; // FILE_WRITE_TO_END_OF_FILE
    st = ZwWriteFile(hFile, NULL, NULL, NULL, &iosb, (PVOID)Text, Len, &offset, NULL);
    if (NT_SUCCESS(st)) {
        Log->BytesWritten += (ULONG)iosb.Information;
    }
    ZwClose(hFile);
}

static __inline VOID BattLogInit(_Inout_ PBATT_LOGGER Log) {
    if (!Log) return;
    if (!Log->Lock) {
        if (!NT_SUCCESS(WdfWaitLockCreate(WDF_NO_OBJECT_ATTRIBUTES, &Log->Lock))) {
            Log->Disabled = TRUE;
            return;
        }
    }
    Log->BytesWritten = 0;
    Log->StartTimeMs = BattTickMs();
    Log->Disabled = FALSE;
    Log->Initialized = TRUE;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;

    UNICODE_STRING path;
    RtlInitUnicodeString(&path, BATT_LOG_PATH_W);
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    HANDLE hFile = NULL;
    IO_STATUS_BLOCK iosb;
    RtlZeroMemory(&iosb, sizeof(iosb));
    NTSTATUS st = ZwCreateFile(
        &hFile,
        GENERIC_WRITE | SYNCHRONIZE,
        &oa,
        &iosb,
        NULL,
        FILE_ATTRIBUTE_NORMAL,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        FILE_OVERWRITE_IF,
        FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
        NULL,
        0
    );
    if (NT_SUCCESS(st) && hFile) {
        static const CHAR banner[] = "=== MT6899 Battery + UltraCharge Log (rodin / BQ28Z610 + MT6375 + SC8581) ===\r\n";
        st = ZwWriteFile(hFile, NULL, NULL, NULL, &iosb, (PVOID)banner, (ULONG)(sizeof(banner) - 1), NULL, NULL);
        if (NT_SUCCESS(st)) {
            Log->BytesWritten = (ULONG)iosb.Information;
        }
        ZwClose(hFile);
    }
}

static __inline VOID BattLogWrite(_In_opt_ PBATT_LOGGER Log, _In_z_ const CHAR *Fmt, ...) {
    if (!Log || !Log->Initialized || Log->Disabled || !Fmt) return;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;

    CHAR msg[384];
    CHAR line[448];
    va_list args;
    va_start(args, Fmt);
    NTSTATUS st = RtlStringCbVPrintfA(msg, sizeof(msg), Fmt, args);
    va_end(args);
    if (!NT_SUCCESS(st) && st != STATUS_BUFFER_OVERFLOW) return;
    msg[sizeof(msg) - 1] = '\0';

    ULONGLONG relMs = BattTickMs() - Log->StartTimeMs;
    st = RtlStringCbPrintfA(line, sizeof(line), "[%8I64u] %s\r\n", relMs, msg);
    if (!NT_SUCCESS(st) && st != STATUS_BUFFER_OVERFLOW) return;
    line[sizeof(line) - 1] = '\0';

    size_t len = 0;
    if (!NT_SUCCESS(RtlStringCbLengthA(line, sizeof(line), &len)) || len == 0) return;

    WdfWaitLockAcquire(Log->Lock, NULL);
    BattLogRawAppend(Log, line, (ULONG)len);
    WdfWaitLockRelease(Log->Lock);
}

#endif // _MT6899_BATT_LOG_H_
