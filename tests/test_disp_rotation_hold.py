#!/usr/bin/env python3
"""Run the panel hold, ID completion and destruction code with controlled DPU flushes."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    disp = (ROOT / "src/disp.c").read_text()

    def section(start, end):
        i = disp.index(start)
        return disp[i:disp.index(end, i)]

    src = STUBS
    src += section("/* The rotation hold borrows", "static ULONG                    g_LastDirectPitch")
    src += section("static BOOLEAN DispAllocHasUbwcHint(const A740_ALLOCATION *Al)\n{",
                   "static BOOLEAN DispIsTarget0CloneMode(")
    src += section("static BOOLEAN DispIsSampledBlack(", "static volatile LONG            g_MpoActive")
    src += section("static VOID DispLockPanelFlipPassive(", "static VOID DispLockDpFlipPassive(")
    src += section("static ULONGLONG DispPanelScanId(", "static BOOLEAN DispMpoNeedsSinglePlaneReconfig(")
    src += section("static VOID DispRotationWake(", "typedef struct _CLONE_SLICE_JOB")
    src += section("static LONG DispChangeRotation(", "NTSTATUS DispUpdateActiveVidPnPresentPath(")
    src += section("static VOID DispAckHeldSnapshot(", "static VOID DispAcknowledgePanelFlip(")
    src += section("static VOID DispReleaseRetired(", "VOID DispStop(")
    src += section("static BOOLEAN DispDetachPanelLocked(", "    if (g_DpFlipAlloc == Al)")
    # Skip only the unrelated DP register sequence.
    tail = disp.index("    KeReleaseMutex", disp.index("    if (g_DpFlipAlloc == Al)"))
    src += disp[tail:disp.index("/* V2 takes a nonblocking snapshot")]
    src += section("static BOOLEAN DispScanoutBusyLocked(", "/* Best-effort snapshot")
    src += section("static VOID DispPanelReplaced(", "static ULONG DispPanelScanoutLocked(")
    # Exercise the production release path after the mock hardware switch.
    src += "static void commit(LONG snapSeq, ULONG inCnt) {\n"
    src += section("    if (inCnt) DispPanelReplaced", "    if (InterlockedCompareExchange(&g_MpoLayerSeq")
    src += "}\n"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "rotation"
        subprocess.run([os.environ.get("CC", "clang"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                        "-I", ROOT / "src", ROOT / "src/disp_mpo.c", "-x", "c", "-", "-o", exe],
                       input=src + TESTS, text=True, check=True)
        subprocess.run([exe], check=True)


STUBS = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "disp_mpo.h"
#include "disp_flip_sync.h"

typedef void VOID, *PVOID, *PEX_TIMER;
typedef int BOOLEAN, LONG, *PBOOLEAN;
typedef struct { int64_t QuadPart; } LARGE_INTEGER;
typedef unsigned ULONG;
typedef unsigned char *PUCHAR;
typedef size_t SIZE_T;
typedef uintptr_t ULONG_PTR;
typedef int64_t LONG64, LONGLONG;
typedef uint64_t ULONGLONG;
enum { FALSE, TRUE, TOPAZGPU_ALLOC_F_UBWC=16 };
typedef struct { ULONGLONG ScanId; SIZE_T Size; int DisplaySeen, IsCompositorBo, VidMmBacked, Contiguous;
                 ULONG MdssIova; PUCHAR Mdl; } A740_BO;
typedef struct alloc {
    struct alloc *PanelRetireNext;
    LONG Refs;
    A740_BO *Bo;
    SIZE_T Size, ApBytes;
    PUCHAR ApVa;
    struct { ULONG flags, reserved[1], width, height, pitch, bo_offset; } Desc;
} A740_ALLOCATION;
typedef struct { BOOLEAN Touched, Enabled; A740_ALLOCATION *Alloc; ULONGLONG PresentId; } A740_MPO_LAYER_STATE;
typedef struct { LONG Active, FlushPendingSeq; LONG64 CommittedPresentId, LatchedPresentId; } A740_MPO_LAYER_LATCH;
static A740_MPO_LAYER_STATE g_MpoLayers[4];
static A740_MPO_LAYER_LATCH g_MpoLayerLatch[4];
static A740_MPO_FRAME_PLAN g_ActiveMpoPlan;
static A740_SCAN_SLOT g_PanelScan[4];
static A740_BO *g_MpoActiveScanBo[4], *g_MpoPendingScanBo[4], *g_DpActiveScanBo, *g_DpPendingScanBo;
static LONG g_MpoActiveScanOwnerAsid[4], g_MpoPendingScanOwnerAsid[4];
static LONG g_ActiveRotation=4, g_Tgt0SrcId, g_CursorPoweredOff, g_MpoActive=1;
static LONG g_MpoLayerSeq=6, g_MpoLastCommittedSeq=4, g_DirectFlipBusy;
static A740_ALLOCATION *g_FlipAlloc;
static ULONG g_ScanCount, g_LastDirectPitch, hwFlush, reads, restores, kicks, notices;
static ULONGLONG g_LastDirectPa, now;
static LONGLONG due;
static int g_ScanLockInit=1, g_DispStarted=1, g_ShadowDirty, locked, gate=1;
static struct { ULONG Width, Height, Pitch; } g_PostInfo = {20,20,80};

#define InterlockedExchange(p,v) __sync_lock_test_and_set(p,v)
#define InterlockedExchange64 InterlockedExchange
#define InterlockedCompareExchange(p,v,c) __sync_val_compare_and_swap(p,c,v)
#define InterlockedCompareExchange64 InterlockedCompareExchange
#define InterlockedCompareExchangePointer InterlockedCompareExchange
#define InterlockedIncrement(p) (++*(p))
#define KeStallExecutionProcessor(n) assert(0)
#define KeWaitForSingleObject(o,r,m,a,d) enter_lock(d)
enum { STATUS_SUCCESS=0, PAGE_SHIFT=12 };
static int enter_lock(LARGE_INTEGER *timeout) {
    assert(!timeout || !timeout->QuadPart);
    if (locked) return 1;
    locked=1;
    return 0;
}
static int g_DisplayBlank, g_DpDirectFlipBusy, g_ScanPending, g_DpActive, g_DpVisible, g_DpScanPending;
static int g_VsyncEnabled=1, g_DpVsyncEnabled=1, lowPower;
static A740_ALLOCATION *g_DpFlipAlloc;
static A740_SCAN_SLOT g_DpScan;
static ULONG logs, g_MpoHwCommitCount;
#define DispIsLowPower() lowPower
#define InterlockedOr(p,v) __sync_fetch_and_or(p,v)
#define LogPrint(fmt,reason,rot,input,seq,ack,hw,id,blank) \
    ((void)(reason), (void)(hw), (void)(id), ++logs)
#define BoIsWc(b) 1
#define MmGetMdlByteCount(m) sizeof stage
#define MmGetMdlPfnArray(m) (m)
#define MsmBoMapKernelVa(b) (assert(!g_DirectFlipBusy), (b)->Mdl)
#define DispCpuStageEnsure(n) (assert(!g_DirectFlipBusy), (n)<=sizeof stage)
#define KeMemoryBarrier() ((void)0)
#define RtlCopyMemory memcpy
#define DispMpoApplyResetLocked() ((void)0)
#define g_OrigLm0Op 0
#define g_OrigLm1Op 0
#define g_CursorReserved 0
static struct { ULONG Mask; } g_CursorTarget[1];
static unsigned char stage[2048];
#define g_FbBytes sizeof(stage)
#define g_CpuStageVa stage
#define g_CpuStageIova 0x50000000u
static void wr(void *ctx, ULONG reg, ULONG val) {
    (void)ctx;
    assert(g_DirectFlipBusy);
    if (reg==DPU9_MPO_CTL0_OFF+DPU9_MPO_CTL_FLUSH) hwFlush=val;
}
static void DispMpoMakeHwIo(A740_MPO_HW_IO *io) { *io=(A740_MPO_HW_IO){.wr32=wr}; }
#define KeReleaseMutex(...) assert(!--locked && !g_DirectFlipBusy)
#define KeQueryInterruptTime() now
#define ExSetTimer(t,d,...) (due = -(d))
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define g_MdpVa 1
#define g_DispCcVa 1
#define IsG116GateOpenQuiet(x) gate
#define MmioR32(...) (assert(gate && g_DirectFlipBusy), hwFlush)
#define DispNoteConsumer(bo) ((void)(bo))
#define MsmNotifyCompositorFlip() assert(0)
static LONG64 g_MpoPendingPresentId, g_MpoCommittedPresentId, g_MpoLatchedPresentId;
#define DispKickScanout() (++kicks)
#define DispNotifyScanChange() (++notices)
#define DispCommitMpoSnapshotPassive(p, u) assert(0)
#define DispMpoRestoreSinglePlaneLocked(...) (++restores, hwFlush=0x200c3u)
static void AllocRelease(A740_ALLOCATION *al) { assert(!locked && al->Refs > 0); --al->Refs; }
static PUCHAR AllocPixels(A740_ALLOCATION *al) {
    assert(!(al->Desc.flags & TOPAZGPU_ALLOC_F_UBWC) && !al->Desc.reserved[0]);
    ++reads;
    return al->ApVa;
}
"""

TESTS = r"""
int main(void) {
    ULONG pixels[400];
    for (unsigned i=0; i<400; ++i) pixels[i]=0xff000000;
    A740_BO old={.ScanId=12,.DisplaySeen=1}, fresh={.ScanId=23,.DisplaySeen=1,.Size=sizeof pixels};
    A740_ALLOCATION live={.Bo=&old,.Refs=1,.Desc.flags=TOPAZGPU_ALLOC_F_UBWC};
    A740_ALLOCATION black={.Bo=&fresh,.Refs=1,.Size=sizeof pixels,.ApVa=(PUCHAR)pixels};
    g_RotationTimer=&due;

    /* A real disable leaves a stale last address. Neither that nor boot
       without any presented image should arm protection. */
    assert(!DispPanelLiveLocked());
    g_LastDirectPa=0x40000000;
    assert(DispPanelLiveLocked());
    a740_mpo_build_disable_plan(3048,2032,&g_ActiveMpoPlan);
    assert(!DispPanelLiveLocked());
    a740_mpo_build_single_plane_plan(3048,2032,A740_MPO_FMT_X8R8G8B8,
                                    12192,0x40000000,1,&g_ActiveMpoPlan);
    g_ActiveMpoPlan.ubwc_pipe_mask=3;
    g_PanelScan[0].active=old.ScanId;
    g_PanelScan[3].pending=77;
    g_PanelScan[3].mask=hwFlush=0x200c0;
    g_MpoLayerLatch[3].FlushPendingSeq=9;
    A740_MPO_FRAME_PLAN plan=g_ActiveMpoPlan;
    A740_SCAN_SLOT saved[4];
    memcpy(saved,g_PanelScan,sizeof saved);

    /* WIN-SHENG transient identity, CommitVidPn, rebind, cleared frames,
       empty MPO, then a valid replacement. Duplicate DDIs cannot extend. */
    assert(DispChangeRotation(1)==4 && due==5000000);
    now=12000;
    assert(DispChangeRotation(2)==1 && g_RotationInput==ROTATION_WAITING);
    ++now;
    assert(DispChangeRotation(2)==2 && g_RotationUntil==5012000);
    g_RotationInput=ROTATION_MODE_CHANGE;
    assert(DispHoldPrimary(&live) && !reads);
    assert(DispHoldPrimary(&black) && !reads);
    BOOLEAN vs=0;
    g_ScanPending=1;
    g_FlipAlloc=&black;
    assert(!DispScanoutBusy(&fresh,&vs));
    assert(DispScanoutBusy(&old,&vs) && vs);
    locked=1;
    assert(DispScanoutBusy(&fresh,&vs) && !vs);
    locked=0;
    g_RotationInput=ROTATION_PRESENT;
    assert(DispScanoutBusy(&fresh,&vs));
    g_ScanPending=0;
    assert(DispHoldPrimary(&black) && reads==1);
    g_RotationInput=ROTATION_PRESENT;
    for (ULONG l=0;l<4;l++) {
        g_MpoLayers[l].Touched=(l!=2);
        g_MpoLayers[l].PresentId=(1ULL<<40)+l;
    }
    assert(DispHoldMpoSnapshot(g_MpoLayers,6,0));
    assert(g_RotationAckSeq==6 && g_MpoLastCommittedSeq==4 && !g_DirectFlipBusy);
    for (ULONG l=0;l<4;l++) {
        assert(g_MpoLayerLatch[l].Active==(l!=2));
        LONG64 expected=l==2?0:(LONG64)g_MpoLayers[l].PresentId;
        assert(g_MpoLayerLatch[l].CommittedPresentId==expected);
        assert(g_MpoLayerLatch[l].LatchedPresentId==expected);
    }
    assert(g_MpoLayerLatch[3].FlushPendingSeq==9);
    assert(!memcmp(saved,g_PanelScan,sizeof saved) && !memcmp(&plan,&g_ActiveMpoPlan,sizeof plan));
    assert(!restores && !kicks);
    g_MpoLayers[0].PresentId++;
    assert(DispHoldMpoSnapshot(g_MpoLayers,4,0) && kicks==1);
    assert(g_MpoLayerLatch[0].LatchedPresentId==(1LL<<40));
    g_MpoLayers[0].Alloc=&black;
    g_MpoLayers[1].Alloc=&live;
    g_MpoPendingPresentId=1LL<<35;
    assert(DispHoldMpoSnapshot(g_MpoLayers,6,1));
    assert(g_MpoCommittedPresentId==g_MpoPendingPresentId && g_MpoLatchedPresentId==g_MpoPendingPresentId);
    assert(!DispHoldMpoSnapshot(g_MpoLayers,6,3));
    assert(!DispHoldPrimary(&live));
    live.Desc.flags=0;
    live.Desc.reserved[0]=0xA740D111u;
    assert(!DispHoldPrimary(&live) && !DispIsSampledBlack(&live));
    pixels[16*20+16]|=1;
    assert(!DispHoldPrimary(&black) && !DispHoldMpoSnapshot(g_MpoLayers,6,1));
    pixels[16*20+16]=0;
    now=g_RotationUntil-1;
    assert(DispHoldPrimary(&black));
    ++now;
    DispRotationWake(NULL,NULL);
    assert(kicks==2 && !DispHoldMpoSnapshot(g_MpoLayers,6,0));
    assert(!g_RotationUntil && !g_RotationAckSeq && !DispHoldPrimary(&black));

    g_Tgt0SrcId=-1;
    DispChangeRotation(3);
    assert(!g_RotationUntil);
    g_Tgt0SrcId=0;
    g_CursorPoweredOff=1;
    DispChangeRotation(4);
    assert(!g_RotationUntil);
    g_CursorPoweredOff=0;
    g_Tgt0PathOff=1;
    DispChangeRotation(1);
    assert(!g_RotationUntil);
    g_Tgt0PathOff=0;
    DispChangeRotation(4);
    assert(DispRotationHolding());
    DispEndRotationHold("release-power");
    DispRotationWake(NULL,NULL);
    assert(!g_RotationUntil && kicks==2);

    /* The old scanout is no longer referenced by either software queue.
       Dropping the new black primary must leave it alone. */
    DispChangeRotation(2);
    memset(g_MpoLayers,0,sizeof g_MpoLayers);
    g_FlipAlloc=&black;
    DispAllocDestroyed(&black);
    assert(!g_FlipAlloc && !restores && g_RotationUntil && notices==1);
    // #519: the software primary has changed but the old UBWC
    // buffer is still scanned. Retrying retirement must not unstage it.
    g_FlipAlloc=&black;
    g_RotationInput=ROTATION_MODE_CHANGE;
    gate=0;
    DispAllocDestroyed(&live);
    AllocRelease(&live);
    assert(g_RotationUntil && live.Refs==1 && due==200000 && !restores);
    assert(g_FlipAlloc==&black && g_PanelRetired==&live);
    assert(!DispCollectRetiredLocked());
    gate=1;
    hwFlush=0;
    assert(!DispCollectRetiredLocked() && !restores);
    g_MpoLayers[0].Touched=1;
    g_MpoLayers[0].PresentId=519;
    g_MpoLayerSeq=8;
    g_FlipAlloc=NULL;
    g_RotationInput=ROTATION_PRESENT;
    assert(DispHoldEmptyMpo(g_MpoLayers,8));
    ULONG priorLogs=logs;
    assert(DispHoldEmptyMpo(g_MpoLayers,8) && logs==priorLogs);
    assert(g_MpoLayerLatch[0].LatchedPresentId==519 && g_RotationAckSeq==8);
    assert(!memcmp(&plan,&g_ActiveMpoPlan,sizeof plan) && !restores);
    // #520: a real replacement must latch ALL outstanding bits.
    pixels[16*20+16]=1;
    g_MpoLayerSeq=10;
    g_MpoLayers[0].Alloc=&black;
    assert(!DispHoldMpoSnapshot(g_MpoLayers,10,1));
    DispLockPanelFlipPassive();
    DispArmPrimary(&black,0,0x200c3);
    hwFlush=0x20000;
    commit(10,1);
    assert(!g_RotationUntil && !g_RotationAckSeq && g_MpoLastCommittedSeq==10);
    assert(!DispCollectRetiredLocked() && live.Refs==1 && !restores);
    hwFlush=0;
    DispReleaseRetired(DispCollectRetiredLocked());
    assert(!live.Refs && !g_PanelRetired && g_PanelScan[0].active==fresh.ScanId);
    // #530: empty precedes CommitVidPn. Upgrade grace at 14 refreshes.
    g_MpoLayers[0].Alloc=NULL;
    g_MpoLayerSeq=12;
    assert(DispHoldEmptyMpo(g_MpoLayers,12) && due==1250000);
    now+=980000;
    assert(DispHoldEmptyMpo(g_MpoLayers,12));
    DispChangeRotation(3);
    assert(g_RotationUntil==(LONG64)now+5000000);
    g_RotationInput=ROTATION_PRESENT;
    assert(DispHoldEmptyMpo(g_MpoLayers,12));
    now=g_RotationUntil;
    assert(!DispHoldEmptyMpo(g_MpoLayers,12));
    assert(!DispHoldEmptyMpo(g_MpoLayers,12) && !g_RotationUntil);
    g_PanelScan[0].active=0;

    /* Destroy an overwritten pending overlay. The new armed replacement
       must survive and the superseded owner must wait for its latch. */
    A740_ALLOCATION aperture={.Refs=1};
    ULONG_PTR id=DispPanelScanId(&aperture);
    a740_scan_arm(&g_PanelScan[2],id,0,4);
    a740_scan_arm(&g_PanelScan[2],99,4,8);
    hwFlush=4;
    DispChangeRotation(2);
    DispAllocDestroyed(&aperture);
    AllocRelease(&aperture);
    assert(!g_RotationUntil && aperture.Refs==1 && !restores);
    assert(!DispCollectRetiredLocked());
    hwFlush=0;
    DispReleaseRetired(DispCollectRetiredLocked());
    assert(!aperture.Refs && !g_PanelRetired && g_PanelScan[2].active==99);
    /* Destruction of an armed plane with a different wrapper of the
       same BO. First let it latch, then detach and wait for all bits. */
    A740_ALLOCATION alias={.Refs=1,.Bo=&fresh};
    a740_scan_arm(&g_PanelScan[1],fresh.ScanId,0,2);
    hwFlush=2;
    DispChangeRotation(4);
    DispAllocDestroyed(&alias);
    AllocRelease(&alias);
    assert(g_RotationUntil && alias.Refs==1 && !restores);
    hwFlush=0;
    assert(!DispCollectRetiredLocked() && !restores);
    g_CursorPoweredOff=1;
    DispEndRotationHold("release-power");
    gate=0;
    assert(!DispCollectRetiredLocked() && !restores);
    gate=1;
    assert(!DispCollectRetiredLocked() && restores==1 && alias.Refs==1);
    hwFlush=0;
    DispReleaseRetired(DispCollectRetiredLocked());
    assert(!alias.Refs && !g_PanelRetired && !locked && !g_DirectFlipBusy);
    // Same-front UBWC writer: move both flag and pixel addresses
    // atomically, then withhold write permission through the hardware latch.
    g_CursorPoweredOff=0;
    DispChangeRotation(1);
    unsigned char storage[sizeof stage];
    for (ULONG i=0;i<sizeof storage;i++) storage[i]=(unsigned char)(i+1);
    A740_BO writer={.ScanId=42,.DisplaySeen=1,.Size=sizeof storage,
                    .Mdl=storage,.MdssIova=0x40000000};
    g_PanelScan[0].active=42;
    g_ActiveMpoPlan=plan;
    for (ULONG i=0;i<2;i++) {
        g_ActiveMpoPlan.pipes[i].is_ubwc=1;
        g_ActiveMpoPlan.pipes[i].src2_addr=writer.MdssIova;
        g_ActiveMpoPlan.pipes[i].src0_addr=writer.MdssIova+256;
    }
    writer.VidMmBacked=1;
    DispStageRotationFront(&writer,TRUE);
    assert(!hwFlush);
    writer.VidMmBacked=0;
    DispStageRotationFront(&writer,TRUE);
    assert(hwFlush==3 && !memcmp(stage,storage,sizeof stage));
    for (ULONG i=0;i<2;i++) {
        assert(g_ActiveMpoPlan.pipes[i].src0_addr==g_CpuStageIova+256);
        assert(g_ActiveMpoPlan.pipes[i].src2_addr==g_CpuStageIova);
    }
    assert(DispScanoutBusy(&writer,&vs) && vs);
    hwFlush=0;
    assert(!DispScanoutBusy(&writer,&vs) && g_RotationUntil);
    // A destroyed linear desktop is staged without waiting for expiry.
    // The retry must never overwrite an armed replacement.
    a740_mpo_build_single_plane_plan(20,20,A740_MPO_FMT_X8R8G8B8,80,
                                    writer.MdssIova,1,&g_ActiveMpoPlan);
    g_PanelScan[0].active=42;
    memset(stage,0,sizeof stage);
    A740_ALLOCATION linear={.Bo=&writer,.Refs=1};
    DispAllocDestroyed(&linear);
    AllocRelease(&linear);
    assert(linear.Refs==1 && !memcmp(stage,storage,sizeof stage));
    assert(hwFlush==3 && g_RotationUntil && g_ActiveMpoPlan.pipes[0].src0_addr==g_CpuStageIova);
    assert(!DispCollectRetiredLocked() && restores==1);
    hwFlush=0;
    DispReleaseRetired(DispCollectRetiredLocked());
    assert(!linear.Refs && !g_PanelRetired && g_RotationUntil);
    puts("PASS: rotation hold, disabled IDs, UBWC, expiry, power and scanout retirement");
    return 0;
}
"""

if __name__ == "__main__":
    main()
