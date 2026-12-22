#!/usr/bin/env python3
"""Exercise the production wait loops with deterministic kernel and device events."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def section(src, start, end):
    i = src.index(start)
    return src[i:src.index(end, i)]


def main():
    msm = (ROOT / "src/msm.c").read_text()
    disp = (ROOT / "src/disp.c").read_text()
    src = STUBS + section(disp, "static BOOLEAN DispScanoutBusyLocked(", "/* Best-effort snapshot")
    src += WRITER + section(disp, "static BOOLEAN DispWaitScanoutRelease(", "BOOLEAN DispIsOwnerAsidScanning(")
    src += section(msm, "static ULONG MsmWaitDwmComposeIdle(", "VOID MsmResetLastOwner(")
    src += section(msm, "/* Private notification events:", "static KSPIN_LOCK g_ScanoutWaitLock;")
    src += "static LIST_ENTRY g_ScanoutWaitList;\n"
    src += section(msm, "typedef enum { ScanAll,", "static KDPC g_ScanoutWakeDpc;")
    src += LEGACY
    src += section(msm, "static BOOLEAN MsmConsumerBusyLocked(", "static EXT_CALLBACK MsmScanoutWake;")
    src += section(msm, "static __u32 MsmSampleScanout(", "NTSTATUS MsmEscape(")
    src += section(msm, "typedef struct _SUBMIT_DEPS", "static NTSTATUS SubmitWaitInputs")
    src += section(msm, "typedef struct {\n    LIST_ENTRY Link;\n    KEVENT Wake;\n} COMPOSE_YIELDER;",
                   "static NTSTATUS Submit(struct")
    src += DEVICE
    src += section(msm, "    BOOLEAN compositor = (BOOLEAN)(targetRing", "    /* Publish all fences")
    src += section(msm[msm.index("    /* Publish all fences"):], "    if (turn) {", "    /* The consumer")
    src += section(msm, "unpin:\n    /* No early exit", "    /* Phase 3")
    src += TESTS
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "waits"
        subprocess.run([os.environ.get("CC", "clang"), "-std=c11", "-O1", "-g",
                        "-Wall", "-Wextra", "-Werror", "-DADRN_HOST_TEST=1",
                        "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                        "-I", ROOT / "src", "-x", "c", "-", "-o", exe],
                       input=src, text=True, check=True)
        subprocess.run([exe], check=True)


STUBS = r"""
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "msm_present.h"
#include "disp_flip_sync.h"
#include "disp_mpo.h"

typedef unsigned ULONG;
typedef __u64 ULONGLONG;
typedef __s64 LONGLONG;
typedef int LONG, BOOLEAN, *PBOOLEAN, KIRQL, KEVENT;
typedef void VOID;
typedef void *PEX_TIMER;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct { int NoWakeTolerance; } EXT_SET_PARAMETERS;
typedef struct link { struct link *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { ULONG tail[4]; } A740_AS;
typedef struct { LIST_ENTRY Link; A740_AS *As; } A740_BO_VMA;
typedef struct { ULONG LastFence, LastRing, DisplaySeen, IsUbwcScanout, ScanId;
                 ULONG SubmitPins, ConsumerFence, LastWriteFence, LastWriteEpoch;
                 LONG PresentedDwmSubmitSeq, Refs, Mdl, Madv;
                 LIST_ENTRY SharedLink, Vmas; } A740_BO;
typedef struct {int unused;} A740_RING_WAIT;
typedef struct {ULONGLONG Scanout, Peer, ComposeDelay, Hw, Space, CrossLock, BoLock;
                ULONG PeerMask, PeerPasses, PeerAsMask;} TimingData;
enum {FALSE, TRUE, A740_NR_RINGS=4, PASSIVE_LEVEL=0, STATUS_RETRY=1,
      STATUS_DEVICE_BUSY=-16, STATUS_DEVICE_HARDWARE_ERROR=-5, STATUS_IO_TIMEOUT=-62};
#define RTL_NUMBER_OF(a) (sizeof(a)/sizeof(*(a)))
#define RtlZeroMemory(a,n) memset(a,0,n)
#define CONTAINING_RECORD(e,t,m) ((t*)((char*)(e)-offsetof(t,m)))
#define InterlockedCompareExchange(p,a,b) __sync_val_compare_and_swap(p,b,a)
#define InterlockedExchange(p,a) __sync_lock_test_and_set(p,a)
#define InterlockedCompareExchange64(p,a,b) (*(p))
#define LogPrint(...) ((void)0)
#define InterlockedIncrement(p) (++*(p))
#define InterlockedDecrement(p) (--*(p))
#define KeGetCurrentIrql() 0
#define KeClearEvent(e) (*(e)=0)
#define KeInitializeEvent(e,t,v) (*(e)=v)
#define KeSetEvent(e,a,b) (*(e)=1)
#define KeAcquireSpinLock(l,i) (*(i)=0)
#define KeReleaseSpinLock(l,i) ((void)(i))
#define ExInitializeSetTimerParameters(p) ((void)(p))
#define ExSetTimer(t,d,x,p) (watchdog=-(d))
#define KeWaitForSingleObject(e,a,b,c,d) wait_object(e,(d)->QuadPart)
#define HwAsLastRingFence(p,r) ((p)->tail[r])
static int wedged, sampling;
#define HwWedged() wedged
#define HwReady() 1
#define OwnerIsCritical(o) 1
#define SubmitLock(l,t) assert(!(*(l))++)
#define KeReleaseMutex(l,b) assert((*(l))-- == 1)
static int g_BoLock, g_CrossRingSubmitLock, g_MpoScanWaitHits, g_MpoScanWaiters;
static int g_MpoWriteTimeouts, g_DwmComposeReady=1, g_DwmComposeEvent;
static ULONG g_DwmLastFlipSubmitSeq, g_DwmSubmitSeq, g_DwmLastRing0Fence;
static LONGLONG g_DwmLastFlipQpc, g_DwmLastSubmitQpc;
static int g_MpoScanWaitTimeouts, g_MpoScanWaitSkipped, g_MpoScanReleaseEvt;
static int g_MpoScanReleaseEvtInit=1, g_DispStarted=1, *g_MpoScanWaitTimer=&g_DispStarted;
static LIST_ENTRY g_SharedBos, g_ComposeYielders;
static A740_AS *g_ComposeTurnAs, dwm, app, other;
static ULONG g_ComposeTurnMask, retired, waits, queued, probes, misses;
static ULONGLONG g_ComposeTurnUntil, now, watchdog, releaseAt;
static int fail, expire, retry;
enum {STATUS_SUCCESS=0};
typedef struct { A740_BO *Bo; } A740_ALLOCATION;
static A740_ALLOCATION *g_FlipAlloc, *g_DpFlipAlloc;
static struct { A740_ALLOCATION *Alloc; int Enabled; } g_MpoLayers[4];
static int g_MdpVa=1, g_DispCcVa=1, g_ScanLock, g_DirectFlipBusy, g_DpDirectFlipBusy;
enum {ROTATION_PRESENT, ROTATION_WAITING, ROTATION_MODE_CHANGE};
static int g_RotationUntil, g_RotationInput, recoveries;
#define DispStageRotationFront(b,w) (assert(g_ScanLock && (b)), ++recoveries)
#define DispRotationLog(...) ((void)0)
static int g_ScanPending, g_DisplayBlank, g_Tgt0SrcId, g_MpoActive, g_MpoLayerSeq;
static int g_VsyncEnabled=1, g_DpActive, g_DpVisible, g_DpScanPending, g_DpVsyncEnabled=1;
static A740_SCAN_SLOT g_PanelScan[4], g_DpScan;
#define IsG116GateOpenQuiet(p) (p)
#define MmioR32(p,o) (now<releaseAt ? 1u : 0u)
static void sleep_event(int *event, LONGLONG due);
static int wait_object(int *event, LONGLONG due) {
    if (event==&g_BoLock) {
        assert(!due && !g_BoLock);
        g_BoLock=1;
        return 0;
    }
    if (event!=&g_ScanLock) { sleep_event(event,due); return 0; }
    assert(g_BoLock==sampling && !g_CrossRingSubmitLock && !g_ScanLock);
    if (due) {
        assert(due==-1000000 && g_RotationUntil);
        misses=0;
    }
    if (++probes<=misses) return 1;
    g_ScanLock=1;
    return 0;
}
static void init(LIST_ENTRY *h) { h->Flink=h->Blink=h; }
static void InsertTailList(LIST_ENTRY *h, LIST_ENTRY *e) {
    e->Blink=h->Blink; e->Flink=h; h->Blink->Flink=e; h->Blink=e;
}
static void RemoveEntryList(LIST_ENTRY *e) { e->Blink->Flink=e->Flink; e->Flink->Blink=e->Blink; }
static PLIST_ENTRY BoFindVmaLocked(A740_BO *bo, A740_AS *as) {
    for (LIST_ENTRY *e=bo->Vmas.Flink; e!=&bo->Vmas; e=e->Flink)
        if (CONTAINING_RECORD(e,A740_BO_VMA,Link)->As==as) return e;
    return 0;
}
static int HwIsFenceDonePublic(ULONG f) { return f<=retired; }
static ULONGLONG A740Time100ns(void) { return now; }
static LARGE_INTEGER KeQueryPerformanceCounter(LARGE_INTEGER *freq) {
    if (freq) freq->QuadPart=10000000;
    return (LARGE_INTEGER){(LONGLONG)now};
}
"""

WRITER = r"""
static int DispIsBoScanningWithFlipInFlight(A740_BO *bo, int write, int skip, int *vs, int *dead) {
    assert(write && !skip && bo && !*dead && !g_BoLock && !g_CrossRingSubmitLock);
    return DispScanoutBusy(bo,vs);
}
static void DispLogScanoutTimeout(const A740_BO *bo) { assert(bo && !g_ComposeTurnAs); }
static int wait_fence(ULONG f);
#define HwWaitFenceEx(f,t,w) wait_fence(f)
"""

LEGACY = r"""
enum { BO_MAX=3 };
static A740_BO frames[BO_MAX];
static ULONGLONG g_DwmFlipSnapshot;
static int ends, drain, stall;
#define HwRecoveryEpoch() 7u
static A740_BO *BoGet(ULONG handle) { assert(g_BoLock); return &frames[handle]; }
static void MsmWaitScanoutChange(void *ctx, __u64 slice) {
    assert(!g_BoLock && !g_ScanLock && slice);
    ((MSM_SCANOUT_WAIT *)ctx)->Registered=TRUE;
    now+=slice;
    if (drain) retired++;
}
static void MsmEndScanoutWait(MSM_SCANOUT_WAIT *w) {
    assert(!g_BoLock && !g_ScanLock);
    if (w->Registered) ++ends;
}
"""

DEVICE = r"""
static void sleep_event(int *event, LONGLONG due) {
    assert(!g_BoLock && !g_CrossRingSubmitLock && due<0);
    if (event==&g_DwmComposeEvent) {
        if (stall) { now+=-due; return; }
        // More submits arrive between every primary flip and wake.
        assert(g_DwmSubmitSeq<=11050);
        g_DwmLastFlipSubmitSeq=g_DwmSubmitSeq++;
        now+=100;
    } else if (event==&g_MpoScanReleaseEvt) {
        assert(!g_ComposeTurnAs && !g_ScanLock);
        assert(watchdog==(ULONGLONG)-due);
        now+=watchdog;
    } else {
        assert(g_ComposeTurnAs==&dwm && g_ComposeYielders.Flink!=&g_ComposeYielders);
        if (expire) { now+=-due; return; }
        // Ring 0 enqueues before waking the producer. This new fence must be waited.
        dwm.tail[0]=30;
        SubmitLock(&g_CrossRingSubmitLock,0);
        SubmitEndComposeTurn();
        KeReleaseMutex(&g_CrossRingSubmitLock,0);
        assert(*event);
        now+=50;
    }
}
static int wait_fence(ULONG f) {
    assert(!g_BoLock && !g_CrossRingSubmitLock && f>retired);
    ++waits;
    if (f==20) {
        assert(g_ComposeTurnAs==&dwm && g_ComposeTurnMask==4);
        if (fail==1) return 0;
        if (fail==2) g_PanelScan[0].active=1;
        // New work on a previously idle peer ring during the first CPU wait.
        app.tail[1]=21;
    }
    retired=f;
    return 1;
}
static int enqueue(A740_AS *as, A740_RING_WAIT *space) {
    assert(space && g_CrossRingSubmitLock && !g_BoLock);
    if (as==&dwm) assert(retired>=21);
    if (as==&app && !expire) assert(retired>=30);
    if (retry) { retry=0; return STATUS_RETRY; }
    ++queued;
    return 0;
}
#define HwSubmitPrioEx(p,a,i,d,c,n,f,t,s,m) enqueue(a,s)
#define MsmSleepUs(us) assert(!g_BoLock && !g_CrossRingSubmitLock && !g_ComposeTurnAs)
static int submit(A740_AS *submitAs, ULONG targetRing, TimingData *Timing,
                  A740_BO **pinnedBos, ULONG pinnedCount, struct drm_msm_gem_submit_bo *bos) {
    ULONG i;
    int st;
    BOOLEAN turn=FALSE;
    SUBMIT_DEPS deps;
"""

TESTS = r"""
    assert(!g_CrossRingSubmitLock && !g_BoLock && !g_MpoScanWaiters);
    return st;
}
static void test_consumer_wakes(void) {
    MSM_SCANOUT_WAIT pinned={.Pinned=1}, consumer={.ConsumerFence=51}, physical={0};
    init(&g_ScanoutWaitList);
    InsertTailList(&g_ScanoutWaitList,&pinned.Link);
    InsertTailList(&g_ScanoutWaitList,&consumer.Link);
    InsertTailList(&g_ScanoutWaitList,&physical.Link);
    MsmWakeScanoutWaiters(ScanPins);
    assert(pinned.Wake && !consumer.Wake && !physical.Wake);
    pinned.Wake=0;
    MsmWakeScanoutWaiters(ScanFence);
    assert(!pinned.Wake && consumer.Wake && !physical.Wake);
    MsmWakeScanoutWaiters(ScanAll);
    assert(pinned.Wake && consumer.Wake && physical.Wake);
    init(&g_ScanoutWaitList);
}
static void test_legacy_acquire(void) {
    sampling=stall=1;
    g_DwmLastFlipQpc=now=100;
    g_DwmLastFlipSubmitSeq=42;
    g_DwmSubmitSeq=45;
    g_DwmLastRing0Fence=99;
    retired=21;
    A740_BO *a=&frames[1], *b=&frames[2];
    *a=(A740_BO){.ScanId=1,.Refs=2,.Mdl=1,.ConsumerFence=21,.LastWriteFence=20,.LastWriteEpoch=7};
    *b=*a;
    b->ScanId=2;
    b->ConsumerFence=22;
    assert(MsmHasDwmHandoff(a) && MsmHasDwmHandoff(b));
    // Same global flip for both images. Only the second needs a fence.
    assert(MsmWaitLegacyCompose(1,TRUE,FALSE,42,25)==42 && now==100 && retired==21);
    drain=1;
    assert(MsmWaitLegacyCompose(2,TRUE,FALSE,42,25)==42 && now==10100 && retired==22 && ends==1);
    drain=0;
    a->LastWriteFence=23;
    assert(!MsmHasDwmHandoff(a));
    a->LastWriteFence=20;
    a->LastWriteEpoch=6;
    assert(!MsmHasDwmHandoff(a));
    a->PresentedDwmSubmitSeq=-1;
    g_DwmFlipSnapshot=(1ULL<<32)|22;
    assert(MsmHasDwmHandoff(a));
    assert(MsmWaitLegacyCompose(1,TRUE,FALSE,42,25)==42 && !a->PresentedDwmSubmitSeq && now==10100);
    // Never skip the old guard on uncertain ownership. The two waits
    // share 80 ms even if the image never becomes available.
    for (int i=0; i<7; i++) {
        ULONGLONG start=now;
        g_DwmLastFlipQpc=now;
        g_DwmLastRing0Fence=++retired+1;
        a->SubmitPins=i==0;
        a->PresentedDwmSubmitSeq=i==1 ? 1 : 0;
        a->DisplaySeen=i==2;
        g_PanelScan[0].active=i==2;
        a->Mdl=i!=3;
        wedged=i==4;
        a->ConsumerFence=i==5 ? 1000 : 22;
        assert(MsmWaitLegacyCompose(1,i!=6,i==6,42,25)==42);
        assert(now-start==800000 && retired==g_DwmLastRing0Fence);
    }
    assert(ends==6);
    ULONGLONG t0=now;
    g_DwmLastFlipQpc=now;
    assert(MsmWaitLegacyCompose(1,FALSE,TRUE,42,25)==42 && now==t0);
    drain=1;
    g_DwmLastRing0Fence=retired+1;
    assert(MsmWaitLegacyCompose(1,FALSE,TRUE,42,25)==42 && now==t0+10000 && ends==7);
    assert(retired==g_DwmLastRing0Fence);
    a->DisplaySeen=1;
    g_DwmLastFlipQpc=now;
    assert(MsmWaitLegacyCompose(1,FALSE,TRUE,42,25)==42 && now==t0+810000 && ends==7);
    puts("PASS: unmarked window reuse, ring-0 snapshot and return to physical guard");
}
int main(void) {
    test_consumer_wakes();
    init(&g_SharedBos); init(&g_ComposeYielders);
    A740_BO bo={.DisplaySeen=1,.IsUbwcScanout=1,.ScanId=1}, *pins[]={&bo};
    struct drm_msm_gem_submit_bo entry={.flags=MSM_SUBMIT_BO_READ};
    TimingData t={0};
    g_PanelScan[0].active=1;
    assert(!submit(&other,2,&t,pins,1,&entry) && !probes);
    entry.flags=MSM_SUBMIT_BO_WRITE;
    bo.DisplaySeen=0;
    assert(!submit(&other,2,&t,pins,1,&entry) && !probes);
    bo.DisplaySeen=1;
    // A brief mutex collision does not cost a timer tick.
    g_PanelScan[0].active=0; misses=6;
    assert(!submit(&other,2,&t,pins,1,&entry) && probes>misses && !now);
    misses=10000;
    assert(submit(&other,2,&t,pins,1,&entry)==STATUS_IO_TIMEOUT && now==250000);
    assert(watchdog==2500 && probes<300);
    // Timer expiry cannot release a physical owner.
    misses=0; g_PanelScan[0].active=1;
    assert(submit(&other,2,&t,pins,1,&entry)==STATUS_IO_TIMEOUT && now==500000);
    a740_scan_arm(&g_PanelScan[0],2,0,1); releaseAt=now+160000;
    assert(!submit(&other,2,&t,pins,1,&entry) && now==releaseAt);
    assert(g_MpoScanWaitTimeouts==2 && !g_MpoScanWaitSkipped);
    // Shared BO omitted from bos[]. Failure must release the reservation.
    init(&bo.Vmas); InsertTailList(&g_SharedBos,&bo.SharedLink);
    A740_BO_VMA a={.As=&app}, b={.As=&dwm};
    InsertTailList(&bo.Vmas,&a.Link); InsertTailList(&bo.Vmas,&b.Link);
    app.tail[2]=20; fail=1; queued=0;
    assert(submit(&dwm,0,&t,NULL,0,NULL)==STATUS_IO_TIMEOUT);
    assert(!g_ComposeTurnAs && !queued);
    // If DPU ownership changes during a wait, fail closed and wake producers.
    fail=2;
    assert(submit(&dwm,0,&t,pins,1,&entry)==STATUS_IO_TIMEOUT);
    assert(!g_ComposeTurnAs && !queued);
    assert(g_MpoWriteTimeouts==3);
    g_PanelScan[0].active=0; retired=app.tail[1]=0;
    t=(TimingData){0}; fail=0; retry=1;
    assert(!submit(&dwm,0,&t,NULL,0,NULL));
    assert(queued==1 && t.PeerPasses==2 && t.PeerMask==6 && t.PeerAsMask==6);
    // Matching peer yields once, then rechecks both DPU and the new ring-0 fence.
    g_ComposeTurnAs=&dwm; g_ComposeTurnMask=4; g_ComposeTurnUntil=now+69445;
    assert(!submit(&other,2,&t,NULL,0,NULL) && !t.ComposeDelay);
    probes=0;
    assert(!submit(&app,2,&t,pins,1,&entry) && t.ComposeDelay==50 && probes==3);
    assert(retired==30 && !g_ComposeTurnAs && waits==5);
    assert(g_ComposeYielders.Flink==&g_ComposeYielders);
    expire=1; g_ComposeTurnAs=&dwm; g_ComposeTurnMask=4; g_ComposeTurnUntil=now+123;
    assert(!submit(&app,2,&t,NULL,0,NULL) && t.ComposeDelay==173);
    assert(g_ComposeYielders.Flink==&g_ComposeYielders);
    g_DwmLastFlipQpc=(LONGLONG)now;
    g_DwmLastFlipSubmitSeq=11047;
    g_DwmSubmitSeq=11050;
    g_DwmLastRing0Fence=31;
    assert(MsmWaitDwmComposeIdle(11047,25,0)==11050 && retired==31);
    // A panel disable needs a cleared mask even with healthy VSYNC.
    // Neither the pending queue nor another display head may be skipped.
    BOOLEAN vs=0;
    A740_ALLOCATION al={&bo};
    g_MpoActive=g_ScanPending=g_MpoLayers[1].Enabled=1;
    g_MpoLayers[1].Alloc=&al;
    assert(DispScanoutBusy(&bo,&vs) && !vs);
    g_MpoLayers[1].Enabled=0;
    g_PanelScan[1].active=1;
    a740_scan_arm(&g_PanelScan[1],0,0,1);
    releaseAt=now+1;
    assert(DispScanoutBusy(&bo,&vs) && vs);
    g_DispCcVa=0;
    ++now;
    assert(DispScanoutBusy(&bo,&vs) && !vs);
    g_DispCcVa=g_DpActive=g_DpScan.active=1;
    assert(DispScanoutBusy(&bo,&vs) && vs && !g_PanelScan[1].active);
    a740_scan_arm(&g_DpScan,0,0,4);
    assert(!DispScanoutBusy(&bo,&vs) && !vs);
    assert(!g_ScanLock && !g_DirectFlipBusy && !g_DpDirectFlipBusy);
    // Both images occur on the same RW list. The replacement submit
    // cannot run while the old front owns a static overlay. An unrelated
    // layer's flip does not retire it. Decline that promotion up front.
    g_ComposeTurnAs=NULL;
    init(&g_SharedBos);
    A740_BO back={.DisplaySeen=1,.IsUbwcScanout=1,.ScanId=2};
    A740_BO *images[]={&back,&bo};
    struct drm_msm_gem_submit_bo rw={.flags=MSM_SUBMIT_BO_READ|MSM_SUBMIT_BO_WRITE};
    struct drm_msm_gem_submit_bo entries[]={rw,rw};
    g_PanelScan[1].active=1;
    g_PanelScan[0].active=3;
    a740_scan_arm(&g_PanelScan[0],4,0,1);
    queued=0;
    assert(submit(&other,2,&t,images,2,entries)==STATUS_IO_TIMEOUT && !queued);
    assert(g_PanelScan[0].active==4 && g_PanelScan[1].active==1);
    assert(a740_mpo_client_needs_composition(2,1,0));
    a740_scan_arm(&g_PanelScan[1],0,0,1);
    releaseAt=now+80000;
    assert(!submit(&other,2,&t,images,2,entries) && queued==1 && now==releaseAt);
    // WIN-SHENG: a mode binding is not queued scanout. Force 25 ms
    // of try-lock failures before a bounded passive acquisition succeeds.
    g_DpActive=g_MpoActive=0;
    g_RotationUntil=1;
    g_RotationInput=ROTATION_MODE_CHANGE;
    g_FlipAlloc=&al;
    g_ScanPending=1;
    probes=0; misses=10000;
    assert(!submit(&dwm,0,&t,pins,1,&entry) && recoveries==0);
    assert(!g_ScanLock && !g_DirectFlipBusy && !g_DpDirectFlipBusy);
    // A real present, or a physical owner even during mode change, still blocks.
    g_RotationInput=ROTATION_PRESENT;
    assert(DispScanoutBusy(&bo,&vs));
    g_ScanPending=0; g_PanelScan[0].active=bo.ScanId;
    assert(submit(&dwm,0,&t,pins,1,&entry)==STATUS_IO_TIMEOUT && recoveries==1);
    g_RotationUntil=misses=0;
    g_PanelScan[0]=(A740_SCAN_SLOT){0};
    g_PanelScan[1]=(A740_SCAN_SLOT){0};
    g_DpScan=(A740_SCAN_SLOT){0};
    test_legacy_acquire();
    puts("PASS: DPU ownership, retry, timeout, peer revalidation, DWM progress and yield");
}
"""

if __name__ == "__main__":
    main()
