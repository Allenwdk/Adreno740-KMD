#!/usr/bin/env python3
"""Exercise the driver's VidMm transitions with instrumented MDLs and SMMU."""
import os
from pathlib import Path
import subprocess
import tempfile
import shutil
import time

ROOT = Path(__file__).resolve().parents[1]


def main():
    msm = (ROOT / "src/msm.c").read_text()
    pin = msm[msm.index("static VOID BoDropSubmitPinLocked("):]
    src = STUBS + pin[:pin.index("/* Wait (with g_BoLock HELD)")]
    src += msm[msm.index("static ULONG VidMmUnmapVmas("):]
    # Exercise the actual lock helpers, SET_IOVA(0) path and common epilogue.
    # Omit the unrelated IOCTL cases and the nonzero reservation path.
    src += IOVA_STUBS
    src += msm[msm.index("static VOID BoLockVidMmVmasLocked("):msm.index("static BOOLEAN BoDetachAsVmaLocked(")]
    gem = msm[msm.index("static NTSTATUS GemInfo("):msm.index("static NTSTATUS Mmap(")]
    src += gem[:gem.index("    case MSM_INFO_GET_OFFSET:")]
    src += gem[gem.index("    case MSM_INFO_SET_IOVA:"):gem.index("        if (bo->VidMmEvicting)")]
    src += "        (void)vaEnd; (void)s_SetIovaLogs; abort();\n    }\n"
    src += gem[gem.rindex("    default:"):] + TESTS
    tmp = tempfile.mkdtemp(prefix="a740-vidmm-")
    try:
        exe = Path(tmp) / "vidmm"
        command = [os.environ.get("CC", "clang"), "-std=c11", "-O1", "-g",
                   "-Wall", "-Wextra", "-Werror",
                   "-Wno-unused-variable", "-Wno-unused-parameter", "-Wno-unused-function"]
        if os.environ.get("VIDMM_SANITIZE", "1") != "0":
            command += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
        command += ["-x", "c", "-", "-o", exe]
        subprocess.run(command,
                       input=src, text=True, check=True)
        subprocess.run([exe], check=True, timeout=20)
    finally:
        for _ in range(10):
            try:
                shutil.rmtree(tmp)
                break
            except PermissionError:
                time.sleep(0.25)
        else:
            shutil.rmtree(tmp, ignore_errors=True)


STUBS = r"""
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned ULONG, UINT, BOOLEAN;
typedef unsigned long long ULONGLONG, PFN_NUMBER;
typedef size_t SIZE_T;
typedef void VOID, *PVOID;
#define TRUE 1
#define FALSE 0
#define PAGE_SHIFT 12
#define PAGE_SIZE 4096
#define A740_SMMU_PA_LIMIT 0xfffffffffULL
#define MDL_PAGES_LOCKED 1
#define MSM_BO_GPU_READONLY 1
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define NT_SUCCESS(s) ((s) == 0)
#define CONTAINING_RECORD(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
#define LogPrint(...) ((void)snprintf(logbuf, sizeof(logbuf), __VA_ARGS__))
static char logbuf[512];

typedef struct { int MdlFlags; PFN_NUMBER pages[]; } *PMDL;
#define IoAllocateMdl(a,size,b,c,d) calloc(1, sizeof(*((PMDL)0)) + (size)/PAGE_SIZE*sizeof(PFN_NUMBER))
#define MmGetMdlPfnArray(m) ((m)->pages)
static int zeros;
#define RtlZeroMemory(p,n) (zeros++, memset(p,0,n))
typedef struct { int Valid, Zero; PFN_NUMBER PageAddress; } DXGK_PTE;
typedef struct {
    void *hAllocation;
    UINT NumPageTableEntries;
    ULONGLONG AllocationOffsetInBytes, FirstPteVirtualAddress;
    DXGK_PTE *pPageTableEntries;
    struct { int Repeat; } Flags;
} DXGK_BUILDPAGINGBUFFER_UPDATEPAGETABLE;
typedef struct list { struct list *Flink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int mapped; PFN_NUMBER first; } AS;
typedef struct { LIST_ENTRY Link; AS *As; ULONGLONG Iova; int PtesMapped; } A740_BO_VMA;
typedef struct { int signaled; } KEVENT;
typedef struct {
    LIST_ENTRY Vmas;
    ULONG Flags, Handle, OwnerAsid, VidMmCommits, SubmitPins;
    int VidMmLock, VidMmBacked, VidMmResident, VidMmEvicting;
    int Refs, Evicted, Softpinned;
    AS *PrimaryAs;
    ULONGLONG Iova;
    KEVENT *VidMmDrain;
    PMDL Mdl;
    void *KernelVa, *VidMmBackingAlloc;
    SIZE_T Size;
    ULONGLONG LastUsed100ns;
} A740_BO;
typedef struct {
    A740_BO *Bo;
    SIZE_T Size, PtMappedPages;
    PMDL PtMdl;
    ULONGLONG VidMmGpuVa;
} A740_ALLOCATION;

static A740_BO bo;
static int g_BoLock;
static ULONGLONG g_VidMmResidentBytes;
static ULONG g_VidMmCommitCount, g_VidMmEvictCount;
static int maps, unmaps, fail_at, cpu_unmaps, waits, pending, publish;
static void BoDropSubmitPinLocked(A740_BO *b);
#define KeInitializeEvent(e,t,s) ((e)->signaled = (s))
#define KeSetEvent(e,p,w) ((e)->signaled = 1)
#define KeWaitForSingleObject(p,a,b,c,d) wait_object(p)
#define KeReleaseMutex(p,w) do { assert(*(p)); *(p) = 0; } while (0)
static void wait_object(void *p) {
    if (p == &bo.VidMmLock) assert(!g_BoLock);
    if (p == &g_BoLock || p == &bo.VidMmLock) {
        assert(!*(int *)p);
        *(int *)p = 1;
    } else {
        KEVENT *event = p;
        assert(!g_BoLock && bo.VidMmLock && bo.VidMmEvicting && !bo.VidMmResident);
        assert(event == bo.VidMmDrain && bo.SubmitPins == 2);
        g_BoLock = 1;
        BoDropSubmitPinLocked(&bo);
        assert(!event->signaled);
        pending = publish;
        BoDropSubmitPinLocked(&bo);
        assert(event->signaled);
        g_BoLock = 0;
    }
}
#define BoIsWc(b) 0
#define A740Time100ns() 17
typedef struct { ULONG fence; } BO_FENCES;
static void CollectBoFencesLocked(BO_FENCES *set, A740_BO *b) {
    assert(g_BoLock && !b->SubmitPins && !b->VidMmDrain);
    set->fence = pending;
}
static ULONG PendingFence(const BO_FENCES *set) { return set->fence; }
static BOOLEAN DrainFences(const BO_FENCES *set) {
    assert(set->fence == 77 && pending == 77 && !g_BoLock && bo.VidMmLock && bo.Mdl);
    pending = 0;
    waits++;
    return TRUE;
}
static int HwAsMapMdl(AS *as, ULONGLONG va, PMDL m, SIZE_T sz, int ro, int coherent) {
    assert(bo.VidMmLock && !g_BoLock && !bo.VidMmResident && !as->mapped);
    assert(va && sz == bo.Size && !ro && coherent);
    for (size_t i = 0; i < sz/PAGE_SIZE; i++) assert(m->pages[i]);
    if (++maps == fail_at) return -1;
    as->mapped = 1;
    as->first = m->pages[0];
    return 0;
}
static void HwAsUnmap(AS *as, ULONGLONG va, SIZE_T sz) {
    assert(bo.VidMmLock && !g_BoLock && !bo.VidMmResident && as->mapped);
    assert(va && sz == bo.Size && !bo.SubmitPins && !pending);
    as->mapped = 0;
    unmaps++;
}
static void MmUnmapLockedPages(void *va, PMDL m) {
    assert(va == &bo && m->pages[0] == 1 && !g_BoLock);
    cpu_unmaps++;
}
"""

IOVA_STUBS = r"""
typedef int NTSTATUS;
typedef AS A740_AS;
enum { STATUS_SUCCESS, STATUS_INVALID_HANDLE, STATUS_INVALID_PARAMETER, STATUS_DEVICE_HARDWARE_ERROR,
       STATUS_NOT_SUPPORTED, MSM_INFO_GET_IOVA, MSM_INFO_SET_IOVA };
struct drm_msm_gem_info { int info, handle; ULONGLONG value; };
static A740_BO_VMA mapping;
static int mapped, busy, released, freed;
static A740_BO *BoGet(int h) { assert(h == 1 && g_BoLock); return &bo; }
#define OwnerAsEnsure(owner) ((AS *)(owner))
#define OwnerAsPeek(owner) ((AS *)(owner))
#define HwUserVaEnd() 0
#define LogFlush() abort()
#define BoFreeLocked(b,force) abort()
#define BoWaitEvictNotBusyLocked(b) 1
#define BoWaitInFlightLocked(b,as) (!busy)
#define BoFindVmaLocked(b,as) (mapped ? &mapping : NULL)
#define RemoveEntryList(link) do { assert(mapped); mapped=0; } while (0)
#define BoUpdateSharedListLocked(b) ((void)0)
#define MsmClearBoWriteFences(b) ((void)0)
#define HwAsUnmap(as,va,sz) assert(g_BoLock && bo->VidMmLock == bo->VidMmBacked && (va) && (sz))
#define HwAsVaFree(as,va,sz) ((void)0)
static void HwAsRelease(AS *as) {
    assert(!g_BoLock && !bo.VidMmLock && as==mapping.As);
    ++released;
}
#define ExFreePoolWithTag(v,tag) do { assert((v)==&mapping && released==1); ++freed; } while (0)
"""

TESTS = r"""
static void clear_iova(void) {
    AS as = {0};
    struct drm_msm_gem_info cmd = {MSM_INFO_SET_IOVA, 1, 0};
    mapping.As = &as;
    mapping.Iova = PAGE_SIZE;
    for (int vid = 0; vid <= 1; ++vid) {
        for (int existing = 0; existing <= 1; ++existing) {
            for (busy = 0; busy <= 1; ++busy) {
                mapped = existing;
                released = freed = 0;
                bo = (A740_BO){.Refs=1, .Size=PAGE_SIZE, .VidMmBacked=vid, .Evicted=!vid,
                               .PrimaryAs=&as, .Iova=PAGE_SIZE, .Softpinned=1};
                assert(GemInfo(&cmd, &as) == (busy ? STATUS_DEVICE_HARDWARE_ERROR : STATUS_SUCCESS));
                assert(!g_BoLock && !bo.VidMmLock && bo.Refs == 1);
                assert(mapped == (existing && busy));
                assert(released == (existing && !busy) && freed == released);
                if (released) assert(!bo.PrimaryAs && !bo.Iova && !bo.Softpinned);
            }
        }
    }
    bo = (A740_BO){0};
    puts("PASS: SET_IOVA(0) balances paging mutex and BO reference on success and fence failure");
}

int main(void) {
    clear_iova();
    enum { pages = 512, count = 35 };
    AS spaces[count] = {0};
    A740_BO_VMA v[count] = {0};
    bo.Size = pages * PAGE_SIZE;
    bo.VidMmBacked = 1;
    bo.Vmas.Flink = &bo.Vmas;
    for (int i = 0; i < count; i++) {
        v[i].As = &spaces[i];
        v[i].Iova = 0x1000000;
        v[i].Link.Flink = bo.Vmas.Flink;
        bo.Vmas.Flink = &v[i].Link;
    }
    A740_ALLOCATION al = {.Bo=&bo, .Size=bo.Size}, other = al;
    bo.VidMmBackingAlloc = &al;
    DXGK_PTE p[pages];
    for (int i = 0; i < pages; i++) p[i] = (DXGK_PTE){1,0,i+1};
    DXGK_BUILDPAGINGBUFFER_UPDATEPAGETABLE u = {
        .hAllocation=&al, .pPageTableEntries=p, .NumPageTableEntries=256,
        .FirstPteVirtualAddress=0x800000
    };
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    assert(!maps && al.PtMappedPages == 256 && !bo.VidMmResident);
    u.AllocationOffsetInBytes = 256 * PAGE_SIZE;
    u.pPageTableEntries = p + 256;
    fail_at = 34;
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    assert(!bo.Mdl && !bo.VidMmResident && unmaps == 33 && !g_VidMmResidentBytes);
    for (int i = 0; i < count; i++) assert(!spaces[i].mapped && !v[i].PtesMapped);
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    assert(bo.VidMmResident && g_VidMmResidentBytes == bo.Size && bo.Mdl == al.PtMdl);
    u.AllocationOffsetInBytes = 0;
    u.pPageTableEntries = p;
    u.NumPageTableEntries = pages;
    for (int i = 0; i < 512; i++) MsmBoVidMmUpdatePages(&al, &u, FALSE);
    MsmBoVidMmUpdatePages(&other, NULL, TRUE);
    assert(maps == 34 + count && unmaps == 33 && g_VidMmCommitCount == 1);
    assert(bo.VidMmBackingAlloc == &al && bo.VidMmCommits == 1);
    /* Same MDL, changed backing. Publish a fence just as the pins drain. */
    bo.SubmitPins = 2;
    publish = 77;
    bo.KernelVa = &bo;
    p[0].PageAddress = 999;
    u.NumPageTableEntries = 1;
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    assert(waits == 1 && cpu_unmaps == 1 && g_VidMmEvictCount == 1);
    assert(bo.VidMmResident && g_VidMmResidentBytes == bo.Size && bo.VidMmCommits == 2);
    for (int i = 0; i < count; i++) assert(spaces[i].first == 999 && spaces[i].mapped);
    /* Mixed invalidation, failed submit (no fence), then duplicate notifications. */
    bo.SubmitPins = 2;
    publish = 0;
    u.NumPageTableEntries = 2;
    p[1].Valid = 0;
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    assert(!bo.VidMmResident && !bo.Mdl && !al.PtMappedPages && !g_VidMmResidentBytes);
    assert(waits == 1 && !bo.VidMmDrain && strstr(logbuf, "reason=pte"));
    int before = zeros;
    for (int i = 0; i < 512; i++) MsmBoVidMmUpdatePages(&al, NULL, FALSE);
    assert(zeros == before && g_VidMmEvictCount == 2 && unmaps == 33 + count * 2);
    u.Flags.Repeat = 1;
    u.NumPageTableEntries = pages;
    for (int i = 0; i < 512; i++) {
        MsmBoVidMmUpdatePages(&al, &u, FALSE);
        assert(bo.VidMmResident && bo.Mdl->pages[pages-1] == 999);
        MsmBoVidMmUpdatePages(&al, NULL, FALSE);
        assert(!bo.Mdl && !g_VidMmResidentBytes);
    }
    assert(g_VidMmCommitCount == 514 && g_VidMmEvictCount == 514);
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    u.hAllocation = NULL;
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    assert(!bo.Mdl && !al.PtMappedPages);
    u.hAllocation = &al;
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    p[0].PageAddress = 1ULL << 24;
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    assert(!bo.Mdl && !al.PtMappedPages);
    /* Discard a partial rebuild. A later tail alone cannot resurrect it. */
    p[0].PageAddress = 42;
    u.NumPageTableEntries = 256;
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    MsmBoVidMmUpdatePages(&al, NULL, FALSE);
    u.AllocationOffsetInBytes = 256 * PAGE_SIZE;
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    assert(!bo.Mdl && al.PtMappedPages == 256);
    u.AllocationOffsetInBytes = 0;
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    assert(bo.VidMmResident);
    MsmBoVidMmUpdatePages(&al, NULL, TRUE);
    MsmBoVidMmUpdatePages(&al, &u, FALSE);
    assert(!bo.VidMmBackingAlloc && !g_BoLock && !bo.VidMmLock);
    assert(!bo.Mdl && !g_VidMmResidentBytes && g_VidMmCommitCount == g_VidMmEvictCount);
    for (int i = 0; i < count; i++) assert(!spaces[i].mapped && !v[i].PtesMapped);
    free(al.PtMdl);
    puts("PASS: VidMm replay, remap, rollback, pin/fence ordering, invalidation and detach");
}
"""

if __name__ == "__main__":
    main()
