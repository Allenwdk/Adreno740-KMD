#!/usr/bin/env python3
"""Verify BuildPagingBuffer WDDM status boundary, error-IRQ early recovery, and PM4 parity helper."""
from kernel_host import SRC, routine, run_host_test


def main() -> None:
    ddi = (SRC / "ddi.c").read_text()
    hw = (SRC / "hw.c").read_text()
    sched = (SRC / "a740_sched.h").read_text()

    ddi_code = (
        routine(ddi, "static NTSTATUS VidMmInvalidateRange(")
        + routine(ddi, "static NTSTATUS VidMmUpdatePages(")
        + routine(ddi, "static NTSTATUS APIENTRY TgBuildPagingBuffer(")
    )
    run_host_test("paging-status", PAGING_MODEL.replace("/* production */", ddi_code))

    err_bits_idx = hw.index("#define A740_RBBM_INT_ERROR_BITS")
    err_bits_end = hw.index("#define A740_RBBM_INT_BASE_MASK")
    err_macro = hw[err_bits_idx:err_bits_end]
    cp_sw = next(
        line for line in sched.splitlines() if line.startswith("#define A740_RBBM_INT_CP_SW ")
    )
    hw_code = (
        cp_sw + "\n"
        + err_macro + "\n"
        + routine(hw, "VOID HwDpc(")
        + routine(hw, "static BOOLEAN A740Pm4Type7ParityOk(")
        + routine(hw, "BOOLEAN HwWaitFenceEx(")
    )
    run_host_test("fault-diag", FAULT_MODEL.replace("/* production */", hw_code))


PAGING_MODEL = r"""
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "msm_vidmm.h"
#include "adreno740_escape.h"
#define TRUE 1
#define FALSE 0
#define APIENTRY
#define PASSIVE_LEVEL 0
#define PAGE_SHIFT 12u
#define PAGE_SIZE 4096u
#define Executive 0
#define KernelMode 0
#define NormalPagePriority 0
#define MdlMappingNoExecute 0
#define MmCached 0
#define MDL_PAGES_LOCKED 1
#define STATUS_SUCCESS 0
#define STATUS_INVALID_HANDLE (-1)
#define STATUS_INVALID_PARAMETER (-2)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5u)
#define STATUS_DEVICE_HARDWARE_ERROR ((NTSTATUS)0xC0000185u)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009Au)
#define STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER ((NTSTATUS)0xC01E0300u)
#define NT_SUCCESS(s) ((s) >= 0)
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define CONTAINING_RECORD(p, type, field) ((type *)((char *)(p) - offsetof(type, field)))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
static void LogPrint(const char *fmt, ...) { (void)fmt; }
#define InterlockedIncrement(p) (++*(p))
#define ReadPointerAcquire(p) (*(p))
#define ReadULong64Acquire(p) (*(p))
#define WriteULong64Release(p, v) (*(p) = (v))
#define KeAcquireSpinLock(p, q) do { *(q) = 0; } while (0)
#define KeReleaseSpinLock(p, q) ((void)(q))
#define KeWaitForSingleObject(p, a, b, c, d) ((void)(p))
#define KeReleaseMutex(p, w) ((void)(p))
#define D3DKMDT_STANDARDALLOCATION_SHAREDPRIMARYSURFACE 1u
#define D3DKMDT_STANDARDALLOCATION_SHADOWSURFACE 2u
#define D3DKMDT_STANDARDALLOCATION_STAGINGSURFACE 3u
#define D3DKMDT_STANDARDALLOCATION_GDISURFACE 4u
#define DXGK_OPERATION_MAP_APERTURE_SEGMENT 1u
#define DXGK_OPERATION_UNMAP_APERTURE_SEGMENT 2u
#define DXGK_OPERATION_FILL 3u
#define DXGK_OPERATION_VIRTUAL_FILL 4u
#define DXGK_OPERATION_VIRTUAL_TRANSFER 5u
#define DXGK_OPERATION_UPDATE_PAGE_TABLE 6u
#define DXGK_OPERATION_FLUSH_TLB 7u
#define DXGK_OPERATION_NOTIFY_RESIDENCY 8u
#define DXGK_OPERATION_COPY_PAGE_TABLE_ENTRIES 9u
#define DXGK_OPERATION_UPDATE_CONTEXT_ALLOCATION 10u
#define DXGK_OPERATION_SIGNAL_MONITORED_FENCE 11u
#define DXGK_PAGETABLEUPDATE_CPU_VIRTUAL 1u
#define A740_CMD_PG_FILL 9u

typedef void VOID, *PVOID, *HANDLE;
typedef unsigned char *PUCHAR;
typedef int32_t NTSTATUS, LONG;
typedef int BOOLEAN, KIRQL;
typedef uint32_t UINT, ULONG, *PULONG;
typedef unsigned long long ULONGLONG, ULONG64, PFN_NUMBER, *PPFN_NUMBER;
typedef size_t SIZE_T;

typedef struct list { struct list *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void init_list(PLIST_ENTRY l) { l->Flink = l->Blink = l; }
static void InsertTailList(PLIST_ENTRY l, PLIST_ENTRY n)
{
    n->Flink = l; n->Blink = l->Blink; l->Blink->Flink = n; l->Blink = n;
}

typedef struct {
    ULONG MdlFlags;
    PFN_NUMBER Pfns[8];
} MOCK_MDL, *PMDL;

static PFN_NUMBER *MmGetMdlPfnArray(PMDL m) { return m->Pfns; }
static int fail_mdl_alloc;
static PMDL IoAllocateMdl(PVOID va, ULONG len, BOOLEAN s, BOOLEAN c, PVOID irp)
{
    (void)va; (void)len; (void)s; (void)c; (void)irp;
    return fail_mdl_alloc ? NULL : calloc(1, sizeof(MOCK_MDL));
}
static PVOID MmMapLockedPagesSpecifyCache(PMDL m, int a, int b, PVOID c, int d, int e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    return m;
}

typedef struct {
    ULONG Op;
    PVOID Dst;
    SIZE_T Bytes;
    ULONG Color;
} A740_CMD;

typedef struct {
    ULONG Handle;
    BOOLEAN VidMmBacked;
    NTSTATUS FailEvictStatus;
    NTSTATUS FailCommitStatus;
    ULONG EvictCalls;
    ULONG CommitCalls;
} A740_BO;

typedef struct {
    int Asid;
    int VmLock;
    A740_VM_SPACE Vm;
    LIST_ENTRY VidMmAllocs;
} A740_PROCESS;

typedef struct {
    ULONG kind;
    ULONG flags;
} MOCK_DESC;

typedef struct {
    LONG Refs;
    MOCK_DESC Desc;
    A740_BO *Bo;
    A740_PROCESS *VidMmOwnerProcess;
    LIST_ENTRY VidMmProcLink;
    int VidMmLock;
    BOOLEAN VidMmDestroyed;
    SIZE_T Size;
    ULONGLONG VidMmGpuVa;
    PMDL PtMdl;
    SIZE_T PtMappedPages;
    PVOID PtVa;
} A740_ALLOCATION;

typedef struct {
    ULONGLONG Valid : 1;
    ULONGLONG Zero : 1;
    ULONGLONG ReadOnly : 1;
    ULONGLONG NoExecute : 1;
    ULONGLONG CacheCoherent : 1;
    ULONGLONG PageAddress : 36;
} DXGK_PTE;

typedef struct {
    HANDLE hProcess;
    HANDLE hAllocation;
    ULONG UpdateMode;
    ULONG PageTableLevel;
    UINT StartIndex;
    UINT NumPageTableEntries;
    struct { PVOID CpuVirtual; } PageTableAddress;
    const DXGK_PTE *pPageTableEntries;
    ULONGLONG FirstPteVirtualAddress;
    ULONGLONG AllocationOffsetInBytes;
    struct { ULONG Repeat : 1; } Flags;
} DXGK_BUILDPAGINGBUFFER_UPDATEPAGETABLE;

typedef struct {
    HANDLE hAllocation;
    ULONG TransferDirection;
    ULONGLONG TransferSizeInBytes;
    ULONGLONG SourceVirtualAddress;
    ULONGLONG DestinationVirtualAddress;
} DXGK_BUILDPAGINGBUFFER_TRANSFERVIRTUAL;

typedef struct {
    ULONG Operation;
    ULONG DmaSize;
    ULONG DmaBufferPrivateDataSize;
    PVOID pDmaBuffer;
    PVOID pDmaBufferPrivateData;
    struct { PVOID pMdl; ULONG OffsetInPages, MdlOffset, NumberOfPages; HANDLE hAllocation; } MapApertureSegment;
    struct { ULONG OffsetInPages, NumberOfPages; HANDLE hAllocation; } UnmapApertureSegment;
    struct { HANDLE hAllocation; ULONG FillSize, FillPattern; } Fill;
    struct { HANDLE hAllocation; ULONGLONG FillSizeInBytes; ULONG FillPattern; } FillVirtual;
    DXGK_BUILDPAGINGBUFFER_TRANSFERVIRTUAL TransferVirtual;
    DXGK_BUILDPAGINGBUFFER_UPDATEPAGETABLE UpdatePageTable;
    struct { HANDLE hProcess; } FlushTlb;
    struct { HANDLE hAllocation; BOOLEAN Resident; } NotifyResidency;
} DXGKARG_BUILDPAGINGBUFFER;

static BOOLEAN g_Wedged;
static BOOLEAN HwWedged(void) { return g_Wedged; }
static void GartMap(ULONG a, PVOID b, ULONG c, ULONG d) { (void)a; (void)b; (void)c; (void)d; }
static void GartUnmap(ULONG a, ULONG b) { (void)a; (void)b; }
static void AllocMapAperture(A740_ALLOCATION *a, PVOID b, ULONG c, ULONG d) { (void)a; (void)b; (void)c; (void)d; }
static void AllocUnmapAperture(A740_ALLOCATION *a) { (void)a; }
static void AllocUnmapPt(A740_ALLOCATION *a) { a->PtVa = NULL; }
static BOOLEAN AllocTryReferenceLocked(A740_ALLOCATION *a) { if (a->Refs <= 0) return FALSE; a->Refs++; return TRUE; }
static void AllocRelease(A740_ALLOCATION *a) { if (a) a->Refs--; }
uint64_t A740BuildArm64Pte(uint64_t pa, uint32_t lvl, int v, int z, int ro, int nx, int cc)
{
    (void)lvl; (void)ro; (void)nx; (void)cc;
    return (v && !z) ? (pa | 0x3ULL) : 0ULL;
}
int A740VmMapRange(A740_VM_SPACE *vm, uint64_t va, uint64_t pa, uint64_t sz, uint32_t f)
{
    (void)vm; (void)va; (void)pa; (void)sz; (void)f; return 0;
}
int A740VmUnmapRange(A740_VM_SPACE *vm, uint64_t va, uint64_t sz)
{
    (void)vm; (void)va; (void)sz; return 0;
}
void A740VmFlushTlb(A740_VM_SPACE *vm) { (void)vm; }

static NTSTATUS MsmBoVidMmCommitPages(A740_BO *Bo, A740_ALLOCATION *Backing, PMDL Mdl)
{
    (void)Backing; (void)Mdl;
    Bo->CommitCalls++;
    return Bo->FailCommitStatus;
}
static NTSTATUS MsmBoVidMmEvictPages(A740_BO *Bo, A740_ALLOCATION *Backing)
{
    (void)Backing;
    Bo->EvictCalls++;
    return Bo->FailEvictStatus;
}

/* production */

int main(void)
{
    A740_PROCESS proc = {0};
    proc.Asid = 56;
    init_list(&proc.VidMmAllocs);

    /* 1. Out-of-bounds StartIndex / NumPageTableEntries must return STATUS_SUCCESS without touching pt[]. */
    ULONGLONG pt[A740_PT_ENTRIES];
    memset(pt, 0xAA, sizeof(pt));
    DXGK_PTE pte = {0};
    pte.Valid = 1;
    pte.PageAddress = 0x123;
    DXGKARG_BUILDPAGINGBUFFER arg = {0};
    arg.Operation = DXGK_OPERATION_UPDATE_PAGE_TABLE;
    arg.UpdatePageTable.hProcess = &proc;
    arg.UpdatePageTable.UpdateMode = DXGK_PAGETABLEUPDATE_CPU_VIRTUAL;
    arg.UpdatePageTable.PageTableAddress.CpuVirtual = pt;
    arg.UpdatePageTable.pPageTableEntries = &pte;
    arg.UpdatePageTable.StartIndex = A740_PT_ENTRIES;
    arg.UpdatePageTable.NumPageTableEntries = 1;
    assert(TgBuildPagingBuffer(NULL, &arg) == STATUS_SUCCESS);
    assert(pt[0] == 0xAAAAAAAAAAAAAAAAULL);

    /* 2. VidMmUpdatePages failure (STATUS_IO_TIMEOUT, HW error, OOM, invalid handle) never leaks to dxgmms2 or writes pt[]. */
    A740_BO bo = {0};
    bo.Handle = 77;
    bo.VidMmBacked = TRUE;
    A740_ALLOCATION al = {0};
    al.Refs = 1;
    al.Desc.kind = TOPAZGPU_ALLOC_VIDMM_BO;
    al.Bo = &bo;
    al.VidMmOwnerProcess = &proc;
    al.Size = 4096;
    al.VidMmGpuVa = 0x20000ULL;
    MOCK_MDL mdl = {0};
    mdl.Pfns[0] = 0x111;
    al.PtMdl = &mdl;
    al.PtMappedPages = 1;

    arg.UpdatePageTable.hAllocation = &al;
    arg.UpdatePageTable.StartIndex = 0;
    arg.UpdatePageTable.NumPageTableEntries = 1;
    arg.UpdatePageTable.FirstPteVirtualAddress = 0x20000ULL;
    arg.UpdatePageTable.AllocationOffsetInBytes = 0;

    const NTSTATUS fail_codes[] = {
        STATUS_IO_TIMEOUT, STATUS_DEVICE_HARDWARE_ERROR,
        STATUS_INSUFFICIENT_RESOURCES, STATUS_INVALID_HANDLE
    };
    for (size_t i = 0; i < sizeof(fail_codes) / sizeof(fail_codes[0]); ++i) {
        memset(pt, 0x55, sizeof(pt));
        bo.FailEvictStatus = fail_codes[i];
        bo.FailCommitStatus = STATUS_SUCCESS;
        assert(TgBuildPagingBuffer(NULL, &arg) == STATUS_SUCCESS);
        assert(pt[0] == 0x5555555555555555ULL);
        assert(mdl.Pfns[0] == 0x111 && al.PtMappedPages == 1);
    }

    /* 3. VidMmInvalidateRange continues past a failing allocation to evict later overlapping allocations,
     * and BuildPagingBuffer still returns STATUS_SUCCESS without zeroing CPU pt[]. */
    A740_BO bo2 = {0};
    bo2.Handle = 78;
    bo2.VidMmBacked = TRUE;
    A740_ALLOCATION al2 = {0};
    al2.Refs = 1;
    al2.Desc.kind = TOPAZGPU_ALLOC_VIDMM_BO;
    al2.Bo = &bo2;
    al2.VidMmOwnerProcess = &proc;
    al2.Size = 4096;
    al2.VidMmGpuVa = 0x21000ULL;
    MOCK_MDL mdl2 = {0};
    mdl2.Pfns[0] = 0x222;
    al2.PtMdl = &mdl2;
    al2.PtMappedPages = 1;
    InsertTailList(&proc.VidMmAllocs, &al.VidMmProcLink);
    InsertTailList(&proc.VidMmAllocs, &al2.VidMmProcLink);
    bo.FailEvictStatus = STATUS_IO_TIMEOUT;
    bo2.FailEvictStatus = STATUS_SUCCESS;

    DXGK_PTE inv_ptes[2] = {0};
    memset(pt, 0x33, sizeof(pt));
    arg.UpdatePageTable.hAllocation = NULL;
    arg.UpdatePageTable.NumPageTableEntries = 2;
    arg.UpdatePageTable.pPageTableEntries = inv_ptes;
    arg.UpdatePageTable.FirstPteVirtualAddress = 0x20000ULL;
    assert(TgBuildPagingBuffer(NULL, &arg) == STATUS_SUCCESS);
    assert(al.Refs == 1 && al2.Refs == 1);
    assert(mdl.Pfns[0] == 0x111 && al.PtMappedPages == 1);
    assert(mdl2.Pfns[0] == 0 && al2.PtMappedPages == 0);
    assert(pt[0] == 0x3333333333333333ULL && pt[1] == 0x3333333333333333ULL);

    /* 4. NOTIFY_RESIDENCY(!Resident) failure returns STATUS_SUCCESS and preserves PtMdl/PtMappedPages. */
    memset(&arg, 0, sizeof(arg));
    arg.Operation = DXGK_OPERATION_NOTIFY_RESIDENCY;
    arg.NotifyResidency.hAllocation = &al;
    arg.NotifyResidency.Resident = FALSE;
    bo.FailEvictStatus = STATUS_IO_TIMEOUT;
    assert(TgBuildPagingBuffer(NULL, &arg) == STATUS_SUCCESS);
    assert(mdl.Pfns[0] == 0x111 && al.PtMappedPages == 1);

    /* 5. DXGK_OPERATION_FILL still returns STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER when buffer is too small. */
    memset(&arg, 0, sizeof(arg));
    arg.Operation = DXGK_OPERATION_FILL;
    arg.Fill.hAllocation = &al;
    arg.DmaSize = 0;
    assert(TgBuildPagingBuffer(NULL, &arg) == STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER);

    puts("PASS: BuildPagingBuffer WDDM status boundary and partial invalidate continuation");
    return 0;
}
"""

FAULT_MODEL = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define TRUE 1
#define FALSE 0
#define PASSIVE_LEVEL 0
#define Executive 0
#define KernelMode 0
#define A740_HANGCHECK_DEFAULT_PERIOD_MS 500u
#define A740_HANGCHECK_PROGRESS_RETRIES 3u
typedef void VOID;
typedef int BOOLEAN;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef struct { int64_t QuadPart; } LARGE_INTEGER;
typedef struct { int Event; ULONG TargetFence; } A740_FENCE_WAITER;
typedef struct {
    ULONG Epoch, Done, Rptr, Ib1Rem, BusyCycles, RbbmStatus, RbbmInt, CpInt;
    ULONGLONG Ib1Base;
} A740_GPU_PROGRESS;

static volatile LONG g_HwStopping;
static volatile ULONG g_PendingErrStatus;
static BOOLEAN g_FenceEventInit = TRUE;
static BOOLEAN g_FenceDone;
static BOOLEAN g_RecoverReturns;
static BOOLEAN g_RecoverCompletesFence;
static ULONG g_RecoverCalls;
static ULONG g_WakeAllArg;
static ULONG g_WakeCalls;
static ULONG g_BusyCalls;
static ULONG g_WaitSleeps;
static int64_t g_NowTicks;

#define InterlockedCompareExchange(p, n, o) __sync_val_compare_and_swap((p), (o), (n))
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define YieldProcessor() ((void)0)
#define SleepMs(ms) ((void)(ms))
static LARGE_INTEGER KeQueryPerformanceCounter(LARGE_INTEGER *freq)
{
    if (freq) {
        freq->QuadPart = 1000000;
        return (LARGE_INTEGER){ g_NowTicks };
    }
    g_NowTicks += 10;
    return (LARGE_INTEGER){ g_NowTicks };
}
static BOOLEAN HwEnterRuntime(void) { return TRUE; }
static VOID HwLeaveRuntime(void) {}
static VOID MsmNotifyConsumerProgress(void) {}
static void LogPrint(const char *fmt, ...) { (void)fmt; }
static VOID HwAccountBusyCycles(void) { g_BusyCalls++; }
static VOID HwWakeFenceWaiters(BOOLEAN wakeAll) { g_WakeCalls++; g_WakeAllArg = (ULONG)wakeAll; }
static BOOLEAN HwIsFenceDone(ULONG f) { (void)f; return g_FenceDone; }
static BOOLEAN HwSampleGpuProgress(A740_GPU_PROGRESS *p) { (void)p; return FALSE; }
static BOOLEAN A740HangcheckShouldExtend(ULONG a, ULONG b, ULONG c, ULONG d, ULONGLONG e, ULONGLONG f,
    ULONG g, ULONG h, ULONG i, ULONG j, ULONG k, ULONG l, ULONG m, ULONG n)
{
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g;
    (void)h; (void)i; (void)j; (void)k; (void)l; (void)m; (void)n;
    return FALSE;
}
static BOOLEAN HwRegisterFenceWaiter(A740_FENCE_WAITER *w, ULONG f)
{
    w->TargetFence = f;
    return !g_FenceDone;
}
static VOID HwUnregisterFenceWaiter(A740_FENCE_WAITER *w) { (void)w; }
static VOID KeResetEvent(int *e) { *e = 0; }
static int HwArmFenceIrq(BOOLEAN forWaiter) { (void)forWaiter; return 0; }
static int KeWaitForSingleObject(int *e, int a, int b, int c, LARGE_INTEGER *to)
{
    (void)e; (void)a; (void)b; (void)c; (void)to;
    g_WaitSleeps++;
    g_NowTicks += 2000000; /* jump past 2000 ms timeout if loop didn't break early */
    return 0;
}
static BOOLEAN HwRecoverInternal(BOOLEAN preemptOnly, ULONG fence, ULONG ms)
{
    (void)preemptOnly; (void)fence; (void)ms;
    g_RecoverCalls++;
    if (g_RecoverCompletesFence) g_FenceDone = TRUE;
    return g_RecoverReturns;
}

/* production */

int main(void)
{
    /* 1. HwDpc wakes all waiters only on fatal RBBM error bits, not CP_SW alone. */
    g_PendingErrStatus = 0u;
    HwDpc();
    assert(g_WakeCalls == 1 && g_WakeAllArg == 0);
    g_PendingErrStatus = A740_RBBM_INT_CP_SW;
    HwDpc();
    assert(g_WakeCalls == 2 && g_WakeAllArg == 0);
    g_PendingErrStatus = 0x200u; /* CP_HW_ERROR */
    HwDpc();
    assert(g_WakeCalls == 3 && g_WakeAllArg == 1);
    g_PendingErrStatus = 0x800000u; /* RBBM_WATCHDOG */
    HwDpc();
    assert(g_WakeCalls == 4 && g_WakeAllArg == 1);

    /* 2. HwWaitFenceEx breaks out immediately on fatal error IRQ (zero sleeps!) and returns TRUE
     * after successful recovery advances MEMPTRS past Fence. */
    g_PendingErrStatus = 0x200u;
    g_FenceDone = FALSE;
    g_RecoverReturns = TRUE;
    g_RecoverCompletesFence = TRUE;
    g_RecoverCalls = g_WaitSleeps = g_BusyCalls = 0;
    g_NowTicks = 0;
    assert(HwWaitFenceEx(42u, 2000u, TRUE) == TRUE);
    assert(g_WaitSleeps == 0 && g_RecoverCalls == 1 && g_BusyCalls == 1);

    /* 3. CP_SW alone does not short-circuit recovery; after timeout + failed recovery returns FALSE. */
    g_PendingErrStatus = A740_RBBM_INT_CP_SW;
    g_FenceDone = FALSE;
    g_RecoverReturns = FALSE;
    g_RecoverCompletesFence = FALSE;
    g_RecoverCalls = g_WaitSleeps = 0;
    g_NowTicks = 0;
    assert(HwWaitFenceEx(43u, 1000u, TRUE) == FALSE);
    assert(g_WaitSleeps == 1 && g_RecoverCalls == 1);

    /* 4. If another thread completed Fence during recovery (HwRecoverInternal returned FALSE), still return TRUE. */
    g_PendingErrStatus = 0x200u;
    g_FenceDone = FALSE;
    g_RecoverReturns = FALSE;
    g_RecoverCompletesFence = TRUE;
    g_RecoverCalls = g_WaitSleeps = 0;
    g_NowTicks = 0;
    assert(HwWaitFenceEx(44u, 2000u, TRUE) == TRUE);
    assert(g_WaitSleeps == 0 && g_RecoverCalls == 1 && g_BusyCalls == 2);

    /* 5. Real PM4 Type-7 headers from adreno740_crash.log. */
    assert(A740Pm4Type7ParityOk(0x70438033u) == TRUE);
    assert(A740Pm4Type7ParityOk(0x70bf8003u) == TRUE);
    assert(A740Pm4Type7ParityOk(0x70970001u) == TRUE);
    assert(A740Pm4Type7ParityOk(0x70dc000eu) == TRUE);
    assert(A740Pm4Type7ParityOk(0x48880001u) == TRUE); /* Type-4 ignored */
    assert(A740Pm4Type7ParityOk(0x70438433u) == FALSE); /* bit 10 set, even parity */

    puts("PASS: HwDpc error wakeup, HwWaitFenceEx post-recovery completion, and PM4 parity check");
    return 0;
}
"""

if __name__ == "__main__":
    main()
