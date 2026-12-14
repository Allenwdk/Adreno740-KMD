#!/usr/bin/env python3
"""Exercise the display commit lock and CPU scanout with simulated interrupts."""
from kernel_host import SRC, routine, run_host_test


MODEL = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define TRUE 1
#define FALSE 0
#define VOID void
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define MAXULONG UINT32_MAX
#define Executive 0
#define KernelMode 0
#define min(a,b) ((a)<(b)?(a):(b))
typedef unsigned int KIRQL, ULONG, BOOLEAN, A740_ALLOCATION;
typedef uint64_t ULONGLONG;
typedef int64_t LONGLONG;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;

typedef void *PVOID;
typedef uintptr_t *PMDL;
typedef size_t SIZE_T;
#define PAGE_SHIFT 12
#define ROUND_TO_PAGES(b) (((b)+4095u)&~(SIZE_T)4095u)
#define MmGetMdlPfnArray(mdl) (mdl)
#define RtlZeroMemory(p,n) memset(p,0,n)
#define NT_ASSERT assert
#define KeMemoryBarrier() ((void)0)
#define LogPrint(...) ((void)0)
#define MmWriteCombined 1
#define NormalPagePriority 2
#define MdlMappingNoExecute 4
static KIRQL level;
static unsigned g_MdssSmmuActive=1, stage1, failStep, allocations, contiguousFrees, scatterFrees;
static uintptr_t pfn=0x90000;
static unsigned char pixels[8192];
static BOOLEAN DispMdssSmmuStage1Active(void) {return stage1;}
static PMDL TgAllocContiguousMdl(SIZE_T n,PVOID *va) {
    assert(!level && !stage1 && n==sizeof(pixels));
    ++allocations;
    if(failStep==1) return NULL;
    *va=memset(pixels,0,n);
    return &pfn;
}
static PMDL TgAllocScatteredWcMdl(SIZE_T n) {
    assert(!level && stage1 && n==sizeof(pixels));
    ++allocations;
    return failStep==1 ? NULL : &pfn;
}
static PVOID MmMapLockedPagesSpecifyCache(PMDL m,int mode,int wc,PVOID p,int bug,int flags) {
    assert(m==&pfn && !mode && wc==1 && !p && !bug && flags==6);
    return failStep==2 ? NULL : pixels;
}
static ULONG DispMdssMapMdl(PMDL m,SIZE_T n,int coherent) {
    assert(stage1 && m==&pfn && n==sizeof(pixels) && !coherent);
    return failStep==3 ? 0 : 0x41000000;
}
static void TgFreeContiguousMdl(PMDL m,PVOID va,SIZE_T n) {
    assert(m==&pfn && va==pixels && n==sizeof(pixels));
    ++contiguousFrees;
}
static void TgFreePhysicalMdl(PMDL m,PVOID va) {
    assert(m==&pfn && va==(failStep==2 ? NULL : pixels));
    ++scatterFrees;
}
static int g_DirectFlipLock;
static unsigned owner, attempts, releases, rearmAt, replaceAt, commits;
static KIRQL KeGetCurrentIrql(void) { return level; }
static void KeRaiseIrql(KIRQL next, KIRQL *prev) {
    assert(next>level);
    *prev=level;
    level=next;
}
static void KeLowerIrql(KIRQL before) {
    assert(level==DISPATCH_LEVEL && before<level);
    level=before;
}
static BOOLEAN KeTryToAcquireSpinLockAtDpcLevel(int *l) {
    assert(l==&g_DirectFlipLock && level>=DISPATCH_LEVEL);
    attempts++;
    if (*l) return FALSE;
    *l=1;
    owner=level;
    return TRUE;
}
static void KeReleaseSpinLockFromDpcLevel(int *l) {
    assert(*l && level==owner);
    *l=0;
    releases++;
}
static void KeAcquireSpinLock(int *l,KIRQL *prev) {
    assert(level==PASSIVE_LEVEL);
    KeRaiseIrql(DISPATCH_LEVEL,prev);
    assert(KeTryToAcquireSpinLockAtDpcLevel(l));
}
static const unsigned g_MdpVa=1,g_DispCcVa=1,g_ActiveCtlOff=2,g_ActiveFlushMask=3;
enum { DPU_CTL_FLUSH=4,DPU_INTF1_OFFSET=8,DPU_INTF_FRAME_COUNT_REG=9,D3DDDIFMT_X8R8G8B8=11 };
static struct { int Initialized, Event; } g_MpoFlush={1,0};
static struct { ULONG Pitch; LARGE_INTEGER PhysicAddress; } g_PostInfo={12800,{0x80000000}};
static uint64_t ticks,g_LastDirectPa,g_MpoPendingPresentId;
static ULONG flush, waits, clearAt, g_LastDirectPitch, writes, tracks, arms, lastPa;
static A740_ALLOCATION current;
static A740_ALLOCATION *g_FlipAlloc=&current;
static int ready=1, canArm=1, gate=1;
static ULONGLONG KeQueryInterruptTime(void) { return ticks; }
static int IsG116GateOpenQuiet(unsigned base) {assert(base==1);return gate;}
static ULONG MmioR32(unsigned base,unsigned addr) {
    assert(base==g_MdpVa);
    if(addr==g_ActiveCtlOff+DPU_CTL_FLUSH) return flush;
    assert(addr==DPU_INTF1_OFFSET+DPU_INTF_FRAME_COUNT_REG);
    return 77;
}
static void KeClearEvent(int *e) { *e=0; }
static int KeWaitForSingleObject(int *e,int reason,int mode,int alert,LARGE_INTEGER *to) {
    assert(e==&g_MpoFlush.Event && !reason && !mode && !alert);
    assert(!level && !g_DirectFlipLock && to->QuadPart<0);
    ticks-=to->QuadPart;
    if(waits+1==rearmAt) canArm=1;
    if(waits+1==replaceAt) ++g_MpoPendingPresentId;
    if(++waits==clearAt) flush=0;
    return 0;
}
static ULONG DispDirectFlushMaskLocked(void) { assert(g_DirectFlipLock);return 0x307; }
static int DispMpoPanelReady(void) {return ready;}
static int DispPanelCanArmFlush(ULONG mask) {assert(mask==0x307);return canArm;}
static uint64_t InterlockedCompareExchange64(uint64_t *p,int x,int y) {
    assert(x==0 && y==0);
    return *p;
}
static void DispMpoRestoreSinglePlaneLocked(ULONG pa,ULONG pitch,ULONG fmt) {
    assert(g_DirectFlipLock && fmt==11 && pitch==12800);
    writes++;
    lastPa=pa;
}
static void DispTrackPanelFlipLocked(void *bo,ULONG frame,ULONG f,ULONG mask) {
    assert(!bo && g_DirectFlipLock && frame==77 && f==flush && mask==0x307);
    tracks++;
}
static const unsigned g_FlipAddr=123;
static void DispRecordCommittedFlip(unsigned addr,ULONGLONG id,BOOLEAN changed,ULONG frame,ULONG f,BOOLEAN hw) {
    assert(g_DirectFlipLock && changed && hw && frame==77 && f==flush);
    assert(addr==g_FlipAddr && id==g_MpoPendingPresentId && tracks==commits+1 && arms==tracks);
    ++commits;
}
static void DispArmPrimary(void *bo,ULONG f,ULONG mask) {
    assert(!bo && g_DirectFlipLock && f==flush && mask==0x307);
    arms++;
}
"""

CASES = r"""
static void allocationCases(void) {
    assert(!DispCpuStageEnsure(0));
    level=2;
    assert(!DispCpuStageEnsure(4097));
    level=0;
    g_MdssSmmuActive=0;
    assert(!DispCpuStageEnsure(4097) && !allocations);
    g_MdssSmmuActive=1;
    for(unsigned scatter=0;scatter<=1;scatter++) {
        stage1=scatter;
        for(failStep=1;failStep<=(scatter?3u:1u);failStep++) {
            unsigned before=allocations;
            assert(!DispCpuStageEnsure(4097));
            assert(!DispCpuStageEnsure(4097) && allocations==before+1);
            DispCpuStageFree();
            assert(!g_CpuStage.Mdl && !g_CpuStage.Bytes && !g_CpuStage.Va);
        }
        failStep=0;
        memset(pixels,123,sizeof(pixels));
        assert(DispCpuStageEnsure(4097) && g_CpuStage.Scattered==scatter);
        assert(g_CpuStage.Address==(scatter ? 0x41000000u : 0x90000000u));
        assert(g_CpuStage.Va==pixels && pixels[0]==0 && pixels[8191]==0);
        unsigned before=allocations;
        assert(DispCpuStageEnsure(4097) && before==allocations);
        stage1=0;
        DispCpuStageFree();
        DispCpuStageFree();
        assert(!g_CpuStage.Mdl && !g_CpuStage.Bytes && !g_CpuStage.Address);
    }
    assert(contiguousFrees==1 && scatterFrees==3);
}
int main(void) {
    allocationCases();
    for (KIRQL caller=0;caller<=4;caller++) {
        KIRQL prev=10, failed=10;
        level=caller;
        assert(DispTryLockPanel(&prev));
        assert(prev==caller && level>=DISPATCH_LEVEL);
        KIRQL holder=level;
        unsigned before=attempts;
        level=6;
        assert(!DispTryLockPanel(&failed));
        assert(level==6 && failed==10 && attempts==before+1);
        level=holder;
        DispUnlockPanel(prev);
        assert(!g_DirectFlipLock && level==caller);
    }
    assert(releases==5);
    assert(!DispWaitPendingVigFlushPassive() && waits==0);
    level=0;
    g_DirectFlipLock=1;
    KIRQL old=11;
    assert(!DispTryLockPanel(&old) && level==0 && old==11);
    g_DirectFlipLock=0;
    flush=MAXULONG;
    assert(!DispWaitPendingVigFlushPassive() && waits==0);
    flush=2;
    assert(!DispWaitPendingVigFlushPassive() && ticks==240000 && waits==12);
    clearAt=waits+1;
    assert(DispWaitPendingVigFlushPassive() && waits==clearAt);
    gate=0;
    assert(!DispWaitPendingVigFlushPassive());
    gate=1;
    A740_ALLOCATION stale=0;
    assert(!DispFlipCpuBuffer(&stale,0,42));
    assert(!DispFlipCpuBuffer(&current,1,42));
    ready=0;
    assert(!DispFlipCpuBuffer(&current,0,42));
    ready=1;canArm=0;
    assert(!DispFlipCpuBuffer(&current,0,42));
    assert(!writes && !tracks && !arms && !level && !g_DirectFlipLock);
    assert(ticks==500000 && waits==25);
    replaceAt=waits+1;
    assert(!DispFlipCpuBuffer(&current,0,42));
    assert(!writes && !tracks && !arms && !level && !g_DirectFlipLock);
    assert(waits==replaceAt && g_MpoPendingPresentId==1);
    g_MpoPendingPresentId=0;
    rearmAt=waits+1;
    assert(DispFlipCpuBuffer(&current,0,42) && waits==rearmAt);
    assert(lastPa==42 && g_LastDirectPa==42 && commits==1);
    assert(DispFlipCpuBuffer(&current,0,0));
    assert(lastPa==0x80000000 && g_LastDirectPa==0 && g_LastDirectPitch==12800);
    assert(writes==2 && tracks==2 && arms==2 && commits==2 && !level && !g_DirectFlipLock);
    puts("PASS: panel DIRQL contention, bounded latch, supersession, identity and stage-1 double buffering");
}
"""

if __name__ == "__main__":
    source = (SRC / "disp.c").read_text()
    end = source.index("} g_CpuStage;") + len("} g_CpuStage;")
    code = MODEL + source[source.rindex("static struct {", 0, end):end] + "\n"
    for signature in ("static VOID DispCpuStageFree(", "static BOOLEAN DispCpuStageEnsure(",
                      "static BOOLEAN DispTryLockPanel(", "static VOID DispUnlockPanel(",
                      "static BOOLEAN DispWaitPanelEventUntil(",
                      "static BOOLEAN DispWaitPendingVigFlushPassive(", "static BOOLEAN DispFlipCpuBuffer("):
        code += routine(source, signature)
    run_host_test("panel", code + CASES)
