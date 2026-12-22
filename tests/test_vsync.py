#!/usr/bin/env python3
"""Run the panel VSYNC watchdog and DPC against a deterministic QPC and TOP0."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def section(src, start, end):
    i = src.index(start)
    return src[i:src.index(end, i)]


def main():
    disp = (ROOT / "src/disp.c").read_text()
    src = STUBS + section(disp, "#define DISP_HW_VSYNC_STALE_MS", "static KEVENT")
    src += section(disp, "static BOOLEAN DispHwVsyncHealthy(", "static VOID DispPromotePanelFlipsLocked(")
    src += SYNC
    src += section(disp, "static VOID DispCompleteVsync(", "static VOID DispDpRecordCommittedFlip(")
    src += section(disp, "static LONGLONG DispComputeNextVsyncDelay100ns(", "static EXT_CALLBACK MpoScanWaitTimerCb")
    src += section(disp, "static VOID DispCheckSharedCadenceLocked(", "static volatile LONG g_DispLowPower")
    assert "DispResetSharedTimingLocked();" in section(disp, "static VOID DispEnterLowPower(VOID)\n{", "BOOLEAN DispIsLowPower(")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "vsync"
        subprocess.run([os.environ.get("CC", "clang"), "-std=c11", "-O1", "-g",
                        "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                        "-fno-omit-frame-pointer", "-x", "c", "-", "-o", exe],
                       input=src + TESTS, text=True, check=True)
        subprocess.run([exe], check=True)


STUBS = r"""
#include <assert.h>
#include <stdio.h>
typedef void VOID, *PVOID, *PKDPC, *PEX_TIMER, EXT_CALLBACK(PEX_TIMER,PVOID);
typedef int BOOLEAN, KIRQL, LONG;
typedef unsigned int ULONG;
typedef long long LONGLONG;
typedef struct { int NoWakeTolerance; } EXT_SET_PARAMETERS;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
enum { FALSE, TRUE, DPU_TOP0_INTF1_VSYNC_BIT=1 };
static int g_DispStarted=1, g_VsyncEnabled=1, g_TargetHz=120, g_DisplayBlank;
static int g_MdssIrqDeclared=1, g_MdssIrqShared=1, g_MdssIrqConnected;
static int g_HwVsyncMaskRepairs, g_HwVsyncArmed=1, g_HwVsyncLogged;
static int g_HwVsyncDelivered, g_VsyncSwWatchdogFires, g_VsyncSwBlank;
static int g_MpoScanReleaseEvtInit=1, g_MpoScanReleased, g_MpoScanWaiters=1;
static int g_MpoScanReleaseEvt, g_MpoFlushEvtInit=1, g_MpoFlushEvt;
static PEX_TIMER g_VsyncTimer=&g_VsyncEnabled;
static void *g_MdpVa=&g_DispStarted, *g_DispCcVa=&g_DispStarted;
static int gate=1, mask=1, fail_disable;
static int g_IntfTimingValid;
static ULONG g_IntfVtotal=2200, line=120;
static struct { ULONG Height; } g_PostInfo;
enum { SHENG_FB_HEIGHT=2032, DPU_TOP0_INTR_EN=1, DPU_INTF1_OFFSET=2, DPU_INTF_LINE_COUNT_REG=3 };
static int locked, reject, race;
static LONGLONG g_HwVsyncLastQpc, g_HwVsyncStaleTicks, now, delay;
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define InterlockedCompareExchange64(p,v,c) (*(p))
#define InterlockedCompareExchange(p,v,c) __sync_val_compare_and_swap(p,c,v)
#define InterlockedExchange(p,v) __sync_lock_test_and_set(p,v)
#define InterlockedIncrement(p) (++*(p))
#define KeQueryPerformanceCounter(p) ((LARGE_INTEGER){now})
#define KeAcquireSpinLock(l,i) do { assert(!locked++); *(i)=0; } while(0)
#define KeReleaseSpinLock(l,i) do { assert(locked-- && !(i)); } while(0)
#define ExInitializeSetTimerParameters(p) ((void)(p))
#define ExSetTimer(t,d,x,p) (assert(locked && (t)),delay=-(d))
#define KeSetEvent(e,a,b) (assert(!locked),*(e)=1)
#define LogPrint(...) ((void)0)
#define MsmNotifyScanout() assert(!locked)
#define NT_SUCCESS(s) ((s)>=0)
#define IsG116GateOpenQuiet(p) gate
#define MmioR32(p,reg) (assert(gate), (reg)==DPU_TOP0_INTR_EN ? (ULONG)mask : line)
static int DispSetIntfVsyncIrqMask(int enable) {
    assert(locked && !g_DisplayBlank);
    g_HwVsyncLastQpc=g_HwVsyncArmed=0;
    if (!enable && fail_disable) gate=0;
    if (!gate) return 0;
    g_HwVsyncArmed=mask=enable;
    return 1;
}
"""

SYNC = r"""
static int sync_exec(int device, int callback, BOOLEAN *hardware, int index, BOOLEAN *ret) {
    assert(!locked && device && callback && !index);
    if (race) g_HwVsyncLastQpc=now;
    *ret=(*hardware==DispHwVsyncHealthy());
    return reject ? -1 : 0;
}
#define VsyncNotifyRoutine 1
static struct {
    int DeviceHandle;
    int (*DxgkCbSynchronizeExecution)(int,int,BOOLEAN*,int,BOOLEAN*);
} g_DispDxgk={1,sync_exec};
"""

TESTS = r"""
static void expired_edge(void) {
    g_HwVsyncLastQpc=++now;
    DispHwVsyncDpc(NULL,NULL,NULL,NULL);
    assert(delay==DISP_HW_VSYNC_WATCHDOG_100NS);
    now+=g_HwVsyncStaleTicks;
    VsyncTimerCb(NULL,NULL);
}

int main(void) {
    g_HwVsyncStaleTicks=19200000LL*DISP_HW_VSYNC_STALE_MS/1000;
    for (int i=0; i<120; ++i) {
        g_HwVsyncLastQpc=now+=160000;
        DispHwVsyncDpc(NULL,NULL,NULL,NULL);
        assert(delay>166667 && delay<250000);
    }
    assert(g_HwVsyncDelivered==120 && !g_VsyncSwWatchdogFires);
    // A rejected notification must not strand a physical waiter.
    reject=1; g_MpoScanReleaseEvt=g_MpoFlushEvt=0;
    DispHwVsyncDpc(NULL,NULL,NULL,NULL);
    assert(g_HwVsyncDelivered==120 && g_MpoScanReleaseEvt && g_MpoFlushEvt);
    reject=0;
    // An IRQ overtakes an expired timer inside Dxgk synchronization.
    now+=g_HwVsyncStaleTicks;
    race=1; VsyncTimerCb(NULL,NULL); race=0;
    assert(!g_VsyncSwWatchdogFires);
    // Mask lost across power collapse, even though software thinks it is armed.
    now+=g_HwVsyncStaleTicks;
    mask=gate=0;
    VsyncTimerCb(NULL,NULL);
    assert(delay==83333 && g_VsyncSwWatchdogFires==1 && !mask);
    gate=1; VsyncTimerCb(NULL,NULL);
    assert(mask && g_HwVsyncMaskRepairs==1);
    VsyncTimerCb(NULL,NULL);
    assert(g_HwVsyncMaskRepairs==1);
    g_HwVsyncLastQpc=++now;
    DispHwVsyncDpc(NULL,NULL,NULL,NULL);
    assert(g_HwVsyncDelivered==121 && g_VsyncSwWatchdogFires==3);
    g_DisplayBlank=1; g_HwVsyncLastQpc=mask=g_HwVsyncArmed=0;
    VsyncTimerCb(NULL,NULL);
    assert(g_VsyncSwBlank==1 && !mask);
    g_VsyncEnabled=delay=0;
    VsyncTimerCb(NULL,NULL);
    DispHwVsyncDpc(NULL,NULL,NULL,NULL);
    assert(!delay && !locked);
    assert(!g_SharedTimerOnly);
    g_DisplayBlank=0; g_VsyncEnabled=1;
    DispResetSharedTimingLocked();
    VsyncTimerCb(NULL,NULL);
    expired_edge();
    for (int i=0; i<9; ++i) {
        now+=160000;
        VsyncTimerCb(NULL,NULL);
    }
    assert(g_SharedMissCount==1 && mask);
    // Unrelated stalls outside the window cannot retire a working IRQ.
    now+=26*g_HwVsyncStaleTicks;
    expired_edge();
    assert(g_SharedMissCount==1 && mask);
    g_MdssIrqConnected=1; g_MdssIrqShared=0;
    for (int i=0; i<4; ++i) expired_edge();
    assert(mask && !g_SharedTimerOnly);
    g_MdssIrqConnected=0; g_MdssIrqShared=1;
    DispResetSharedTimingLocked();
    fail_disable=1;
    for (int i=0; i<3; ++i) expired_edge();
    assert(!gate && !g_HwVsyncArmed && !g_SharedTimerOnly);
    fail_disable=0; gate=1;
    VsyncTimerCb(NULL,NULL);
    assert(mask && g_HwVsyncArmed);
    g_IntfTimingValid=1;
    const int hz[]={60,120,144};
    const LONGLONG periods[]={166667,83333,69480};
    for (int i=0; i<3; ++i) {
        g_TargetHz=hz[i];
        expired_edge(); expired_edge();
        assert(mask && !g_SharedTimerOnly);
        expired_edge();
        assert(g_SharedTimerOnly && !mask && !g_HwVsyncArmed && delay==periods[i]);
        // An already queued DPC cannot publish a duplicate or reset the watchdog.
        int sent=g_HwVsyncDelivered;
        g_HwVsyncLastQpc=++now;
        DispHwVsyncDpc(NULL,NULL,NULL,NULL);
        assert(g_HwVsyncDelivered==sent && delay==periods[i]);
        line=150;
        VsyncTimerCb(NULL,NULL);
        assert(delay<periods[i] && delay>periods[i]*9/10 && !mask);
        line=120;
        g_HwVsyncLastQpc=0;
        DispResetSharedTimingLocked();
        VsyncTimerCb(NULL,NULL);
        assert(mask && g_HwVsyncArmed && !locked && !g_SharedMissCount);
    }
    puts("PASS: VSYNC watchdog, mask repair, IRQ race, blank, shared fallback and 60/120/144 Hz recovery");
}
"""

if __name__ == "__main__":
    main()
