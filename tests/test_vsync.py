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
    src += section(disp, "static VOID DispArmVsyncLocked(", "static volatile LONG g_DispLowPower")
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
typedef int BOOLEAN, KIRQL;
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
static int g_MdpVa=1, g_DispCcVa=1, gate=1, mask=1;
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
#define MmioR32(p,reg) (assert(gate),mask)
#define DispComputeNextVsyncDelay100ns(h,s) (assert((h)==120 && !(s)),83333LL)
static int DispSetIntfVsyncIrqMask(int enable) {
    assert(locked && enable && !g_DisplayBlank && !mask);
    g_HwVsyncLastQpc=0;
    return g_HwVsyncArmed=mask=1;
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
    puts("PASS: VSYNC watchdog, lost mask, rejected notify, IRQ race, blank and stop");
}
"""

if __name__ == "__main__":
    main()
