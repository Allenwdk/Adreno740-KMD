/* Non-blocking asynchronous ring-buffer kernel logger to C:\Users\Public\adreno740.log.
 * Caller threads (submit/alloc/DPC/process teardown) NEVER perform synchronous disk I/O:
 * LogPrint() copies into a 256 KiB non-paged circular buffer under a microsecond spinlock
 * (safe at PASSIVE_LEVEL and DISPATCH_LEVEL) and wakes a low-priority background flusher. */
#include "adreno740.h"
#include <stdarg.h>

#define A740_LOG_MAX_BYTES   (4u * 1024u * 1024u)
#define A740_LOG_RING_BYTES  (256u * 1024u)
#define A740_LOG_RING_MASK   (A740_LOG_RING_BYTES - 1u)
#define A740_LOG_CHUNK_BYTES (16u * 1024u)

static HANDLE         g_File = NULL;
static ULONGLONG      g_LogBytes = 0;
static KSPIN_LOCK     g_RingLock;
static BOOLEAN        g_LogInit = FALSE;
static PUCHAR         g_RingBuf = NULL;
static ULONG          g_RingHead = 0; /* consumer index */
static ULONG          g_RingTail = 0; /* producer index */
static volatile LONG  g_LogDropped = 0;
static KEVENT         g_LogWakeEvent;
static KEVENT         g_LogFlushEvent;
static KEVENT         g_LogStopEvent;
static volatile LONG  g_LogFlushRequested = 0;
static PETHREAD       g_LogThread = NULL;

static ULONG LogRingDrainChunk(PUCHAR Dst, ULONG Cap)
{
    KIRQL oldIrql;
    ULONG avail, take, first;

    KeAcquireSpinLock(&g_RingLock, &oldIrql);
    if (g_RingBuf == NULL) {
        KeReleaseSpinLock(&g_RingLock, oldIrql);
        return 0u;
    }
    avail = (g_RingTail - g_RingHead) & A740_LOG_RING_MASK;
    take = (avail < Cap) ? avail : Cap;
    if (take > 0u) {
        first = A740_LOG_RING_BYTES - (g_RingHead & A740_LOG_RING_MASK);
        if (first > take) {
            first = take;
        }
        RtlCopyMemory(Dst, g_RingBuf + (g_RingHead & A740_LOG_RING_MASK), first);
        if (take > first) {
            RtlCopyMemory(Dst + first, g_RingBuf, take - first);
        }
        g_RingHead = (g_RingHead + take) & A740_LOG_RING_MASK;
    }
    KeReleaseSpinLock(&g_RingLock, oldIrql);
    return take;
}

static VOID LogWriteFileBytes(const UCHAR *Buf, ULONG Len)
{
    IO_STATUS_BLOCK iosb;
    LARGE_INTEGER off;

    if (g_File == NULL || Len == 0u || g_LogBytes >= A740_LOG_MAX_BYTES) {
        return;
    }
    if (g_LogBytes + Len > A740_LOG_MAX_BYTES) {
        Len = (ULONG)(A740_LOG_MAX_BYTES - g_LogBytes);
        if (Len == 0u) {
            return;
        }
    }
    off.QuadPart = (LONGLONG)g_LogBytes;
    if (NT_SUCCESS(ZwWriteFile(g_File, NULL, NULL, NULL, &iosb, (PVOID)Buf, Len, &off, NULL))) {
        g_LogBytes += iosb.Information;
    }
}

static KSTART_ROUTINE LogWriterThread;
static VOID LogWriterThread(PVOID Ctx)
{
    PUCHAR chunk;
    PVOID waits[2];
    LARGE_INTEGER timeout;
    LARGE_INTEGER lastFlush, freq;
    BOOLEAN dirty = FALSE;

    UNREFERENCED_PARAMETER(Ctx);
    chunk = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, A740_LOG_CHUNK_BYTES, A740_POOL_TAG);
    if (chunk == NULL) {
        PsTerminateSystemThread(STATUS_NO_MEMORY);
        return;
    }

    waits[0] = &g_LogStopEvent;
    waits[1] = &g_LogWakeEvent;
    freq.QuadPart = 0;
    lastFlush = KeQueryPerformanceCounter(&freq);

    for (;;) {
        ULONG got;
        while ((got = LogRingDrainChunk(chunk, A740_LOG_CHUNK_BYTES)) > 0u) {
            LogWriteFileBytes(chunk, got);
            dirty = TRUE;
        }

        BOOLEAN explicitFlush = (InterlockedExchange(&g_LogFlushRequested, 0) != 0);
        LARGE_INTEGER now = KeQueryPerformanceCounter(NULL);
        /* e768j: flush on EVERY chunk.  The previous 2 s gate lost the tail on
           every platform reset, which is exactly when the log matters most. */
        BOOLEAN periodicFlush = dirty;
        UNREFERENCED_PARAMETER(lastFlush);
        UNREFERENCED_PARAMETER(now);
        UNREFERENCED_PARAMETER(freq);
        if (g_File != NULL && (explicitFlush || periodicFlush)) {
            IO_STATUS_BLOCK iosb;
            (void)ZwFlushBuffersFile(g_File, &iosb);
            lastFlush = now;
            dirty = FALSE;
        }
        if (explicitFlush) {
            KeSetEvent(&g_LogFlushEvent, 0, FALSE);
        }

        if (KeReadStateEvent(&g_LogStopEvent) != 0) {
            break;
        }

        timeout.QuadPart = -10000000LL; /* 1000 ms */
        (void)KeWaitForMultipleObjects(2u, waits, WaitAny, Executive, KernelMode, FALSE, &timeout, NULL);
    }

    /* Final drain on driver unload */
    for (;;) {
        ULONG got = LogRingDrainChunk(chunk, A740_LOG_CHUNK_BYTES);
        if (got == 0u) {
            break;
        }
        LogWriteFileBytes(chunk, got);
        dirty = TRUE;
    }
    if (g_File != NULL && dirty) {
        IO_STATUS_BLOCK iosb;
        (void)ZwFlushBuffersFile(g_File, &iosb);
    }
    ExFreePoolWithTag(chunk, A740_POOL_TAG);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

VOID LogOpen(VOID)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK iosb;
    HANDLE th = NULL;

    KeInitializeSpinLock(&g_RingLock);
    KeInitializeEvent(&g_LogWakeEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&g_LogFlushEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&g_LogStopEvent, NotificationEvent, FALSE);
    g_LogBytes = 0;
    g_RingHead = 0;
    g_RingTail = 0;
    g_LogDropped = 0;
    g_LogFlushRequested = 0;

    g_RingBuf = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, A740_LOG_RING_BYTES, A740_POOL_TAG);
#ifdef ADRENO_TARGET_UKE
    {
        HANDLE hOld = NULL;
        RtlInitUnicodeString(&name, L"\\??\\C:\\Users\\Public\\adreno732.log");
        InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        if (NT_SUCCESS(ZwCreateFile(&hOld, DELETE | SYNCHRONIZE, &oa, &iosb, NULL,
                                    FILE_ATTRIBUTE_NORMAL,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    FILE_OPEN,
                                    FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
                                    NULL, 0))) {
            static const WCHAR kPrev[] = L"\\??\\C:\\Users\\Public\\adreno732_prev.log";
            UCHAR renBuf[sizeof(FILE_RENAME_INFORMATION) + sizeof(kPrev)];
            PFILE_RENAME_INFORMATION ren = (PFILE_RENAME_INFORMATION)renBuf;
            RtlZeroMemory(renBuf, sizeof(renBuf));
            ren->ReplaceIfExists = TRUE;
            ren->RootDirectory = NULL;
            ren->FileNameLength = (ULONG)(sizeof(kPrev) - sizeof(WCHAR));
            RtlCopyMemory(ren->FileName, kPrev, ren->FileNameLength);
            (void)ZwSetInformationFile(hOld, &iosb, ren, sizeof(FILE_RENAME_INFORMATION) + ren->FileNameLength, FileRenameInformation);
            ZwClose(hOld);
        }
    }
    RtlInitUnicodeString(&name, L"\\??\\C:\\Users\\Public\\adreno732.log");
#else
    RtlInitUnicodeString(&name, L"\\??\\C:\\Users\\Public\\adreno740.log");
#endif
    InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    /* Background LogWriterThread performs all ZwWriteFile calls off the GPU hot path,
     * so FILE_WRITE_THROUGH adds zero submit/DPC latency while ensuring logs survive hard resets. */
    if (!NT_SUCCESS(ZwCreateFile(&g_File,
                                 FILE_GENERIC_WRITE | SYNCHRONIZE,
                                 &oa, &iosb, NULL,
                                 FILE_ATTRIBUTE_NORMAL,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 FILE_OVERWRITE_IF,
                                 FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_WRITE_THROUGH,
                                 NULL, 0))) {
        g_File = NULL;
    }

    g_LogInit = TRUE;
    if (g_RingBuf != NULL && g_File != NULL) {
        if (NT_SUCCESS(PsCreateSystemThread(&th, THREAD_ALL_ACCESS, NULL, NULL, NULL, LogWriterThread, NULL))) {
            (void)ObReferenceObjectByHandle(th, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, (PVOID *)&g_LogThread, NULL);
            ZwClose(th);
        }
    }
}


/* e768k / e768n: breadcrumb trail v2.
   v1 wrote to "\??\C:////Windows////Temp////uke_bc.log"; the repeated path
   separators make ZwCreateFile fail, so not one breadcrumb ever reached disk -
   which is why the 12/08 11:41 hard reset left no evidence at all.
   v2: plain path, fixed 64-byte slots at increasing offsets inside a file that
   is pre-created with "fsutil file createnew ... 65536" (so no directory or
   size metadata has to be journaled), FILE_WRITE_THROUGH.  Slot layout:
     [0..3]  "BC01"
     [4..7]  u32 little-endian sequence
     [8]     '|'
     [9..63] tag, zero padded
   Read it back from Android: dump C:\Windows\Temp\uke_bc.log, 64 bytes/slot. */
#define A740_BC_SLOTS 512u
static volatile LONG g_BcSeq;
static ULONG g_BcStopAt;

VOID BcSetStopAt(ULONG v) { g_BcStopAt = v; }

VOID BcMark(PCSTR Tag)
{
    HANDLE h;
    OBJECT_ATTRIBUTES oa;
    UNICODE_STRING name;
    IO_STATUS_BLOCK iosb;
    LARGE_INTEGER off;
    char buf[64];
    ULONG i;
    LONG seq;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;
    seq = InterlockedIncrement(&g_BcSeq) - 1;
    if ((ULONG)seq >= A740_BC_SLOTS) return;
    RtlZeroMemory(buf, sizeof(buf));
    buf[0] = 'B'; buf[1] = 'C'; buf[2] = '0'; buf[3] = '1';
    buf[4] = (char)(seq & 0xFF);
    buf[5] = (char)((seq >> 8) & 0xFF);
    buf[6] = (char)((seq >> 16) & 0xFF);
    buf[7] = (char)((seq >> 24) & 0xFF);
    buf[8] = '|';
    if (Tag != NULL) {
        for (i = 0u; Tag[i] != 0 && i < 54u; i++) buf[9 + i] = Tag[i];
    }
    RtlInitUnicodeString(&name, L"\\??\\C:\\Windows\\Temp\\uke_bc.log");
    InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwCreateFile(&h, FILE_WRITE_DATA | SYNCHRONIZE, &oa, &iosb, NULL,
                                 FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 FILE_OPEN_IF,
                                 FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_WRITE_THROUGH,
                                 NULL, 0))) {
        return;
    }
    off.QuadPart = (LONGLONG)seq * 64;
    (void)ZwWriteFile(h, NULL, NULL, NULL, &iosb, buf, 64, &off, NULL);
    ZwClose(h);
}

/* BcMarkHex: breadcrumb that carries a 32-bit register value, e.g.
   "23b.hfi.ctrl=00000001".  Used in the GMU/HFI segment where the interesting
   information is the register state, not the program counter. */
VOID BcMarkHex(PCSTR Tag, ULONG v)
{
    static const char kHex[] = "0123456789ABCDEF";
    char s[56];
    ULONG i = 0u, k;
    if (Tag == NULL) return;
    while (Tag[i] != 0 && i < 40u) { s[i] = Tag[i]; i++; }
    s[i++] = '=';
    for (k = 0u; k < 8u; k++) s[i + k] = kHex[(v >> ((7u - k) * 4u)) & 0xFu];
    i += 8u;
    s[i] = 0;
    BcMark(s);
}

/* BcStep: breadcrumb + optional stop.  With Parameters\HwStopAt=N the N-th
   checkpoint fails the caller instead of executing it, so an unsafe block can
   be isolated without resetting the machine.  HwStopAt absent/0 = never stop. */
BOOLEAN BcStep(ULONG Step, PCSTR Tag)
{
    BcMark(Tag);
    if (g_BcStopAt != 0u && Step >= g_BcStopAt) {
        LogPrint("hw: BcStep STOP step=%u tag=%s (HwStopAt=%u)\n", Step, Tag, g_BcStopAt);
        return FALSE;
    }
    return TRUE;
}

VOID LogFlush(VOID)
{
    LARGE_INTEGER timeout;
    if (!g_LogInit || g_LogThread == NULL || KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return;
    }
    KeClearEvent(&g_LogFlushEvent);
    InterlockedExchange(&g_LogFlushRequested, 1);
    KeSetEvent(&g_LogWakeEvent, 0, FALSE);
    timeout.QuadPart = -5000000LL; /* 500 ms max */
    (void)KeWaitForSingleObject(&g_LogFlushEvent, Executive, KernelMode, FALSE, &timeout);
}

VOID LogClose(VOID)
{
    if (!g_LogInit) {
        return;
    }
    if (g_LogThread != NULL) {
        KeSetEvent(&g_LogStopEvent, 0, FALSE);
        KeSetEvent(&g_LogWakeEvent, 0, FALSE);
        (void)KeWaitForSingleObject(g_LogThread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(g_LogThread);
        g_LogThread = NULL;
    }
    {
        KIRQL oldIrql;
        PUCHAR ring;
        KeAcquireSpinLock(&g_RingLock, &oldIrql);
        ring = g_RingBuf;
        g_RingBuf = NULL;
        g_LogInit = FALSE;
        KeReleaseSpinLock(&g_RingLock, oldIrql);
        if (ring != NULL) {
            ExFreePoolWithTag(ring, A740_POOL_TAG);
        }
    }
    if (g_File != NULL) {
        ZwClose(g_File);
        g_File = NULL;
    }
}

VOID LogPrint(_In_z_ _Printf_format_string_ PCSTR Fmt, ...)
{
    va_list args;
    CHAR text[512];
    SIZE_T length = 0;
    NTSTATUS st;
    KIRQL oldIrql;

    if (!g_LogInit || KeGetCurrentIrql() > DISPATCH_LEVEL) {
        return;
    }
    va_start(args, Fmt);
    st = RtlStringCbVPrintfA(text, sizeof(text), Fmt, args);
    va_end(args);
    if (!NT_SUCCESS(st) && st != STATUS_BUFFER_OVERFLOW) {
        return;
    }
    if (!NT_SUCCESS(RtlStringCbLengthA(text, sizeof(text), &length)) || length == 0) {
        return;
    }

    KeAcquireSpinLock(&g_RingLock, &oldIrql);
    if (g_RingBuf != NULL) {
        ULONG used = (g_RingTail - g_RingHead) & A740_LOG_RING_MASK;
        ULONG freeSpace = (A740_LOG_RING_BYTES - 1u) - used;
        if (length <= freeSpace) {
            ULONG first = A740_LOG_RING_BYTES - (g_RingTail & A740_LOG_RING_MASK);
            if (first > (ULONG)length) {
                first = (ULONG)length;
            }
            RtlCopyMemory(g_RingBuf + (g_RingTail & A740_LOG_RING_MASK), text, first);
            if ((ULONG)length > first) {
                RtlCopyMemory(g_RingBuf, text + first, (ULONG)length - first);
            }
            g_RingTail = (g_RingTail + (ULONG)length) & A740_LOG_RING_MASK;
        } else {
            InterlockedIncrement(&g_LogDropped);
        }
    }
    KeReleaseSpinLock(&g_RingLock, oldIrql);

    if (g_LogThread != NULL) {
        KeSetEvent(&g_LogWakeEvent, 0, FALSE);
    }
}
