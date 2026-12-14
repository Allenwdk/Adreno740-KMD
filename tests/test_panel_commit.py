#!/usr/bin/env python3
"""Exercise the display commit lock and CPU scanout with simulated interrupts."""
from kernel_host import SRC, routine, run_host_test


MODEL = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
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

static KIRQL level;
static int g_DirectFlipLock;
static unsigned owner, attempts, releases;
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
static void DispArmPrimary(void *bo,ULONG f,ULONG mask) {
    assert(!bo && g_DirectFlipLock && f==flush && mask==0x307);
    arms++;
}
"""

CASES = r"""
int main(void) {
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
    ULONG frame=0, state=0;
    A740_ALLOCATION stale=0;
    assert(!DispFlipCpuBuffer(&stale,0,42,&frame,&state));
    assert(!DispFlipCpuBuffer(&current,1,42,&frame,&state));
    ready=0;
    assert(!DispFlipCpuBuffer(&current,0,42,&frame,&state));
    ready=1;canArm=0;
    assert(!DispFlipCpuBuffer(&current,0,42,&frame,&state));
    assert(!writes && !tracks && !arms && !level && !g_DirectFlipLock);
    canArm=1;
    assert(DispFlipCpuBuffer(&current,0,42,&frame,&state));
    assert(lastPa==42 && g_LastDirectPa==42 && frame==77 && state==0);
    assert(DispFlipCpuBuffer(&current,0,0,&frame,&state));
    assert(lastPa==0x80000000 && g_LastDirectPa==0 && g_LastDirectPitch==12800);
    assert(writes==2 && tracks==2 && arms==2 && !level && !g_DirectFlipLock);
    puts("PASS: panel DIRQL contention, bounded latch, supersession and CPU double buffering");
}
"""

if __name__ == "__main__":
    source = (SRC / "disp.c").read_text()
    code = MODEL
    for signature in ("static BOOLEAN DispTryLockPanel(", "static VOID DispUnlockPanel(",
                      "static BOOLEAN DispWaitPendingVigFlushPassive(", "static BOOLEAN DispFlipCpuBuffer("):
        code += routine(source, signature)
    run_host_test("panel", code + CASES)
