"""Exercise the Uke ARC transaction and actual D3 entry/exit against a fake KMD."""
from kernel_host import SRC, routine, run_host_test

MODEL = r"""
#include <stdint.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
#define ADRENO_TARGET_UKE 1
#include "a740_sched.c"
#include "a740_power_ioctl.h"
#define VOID void
typedef void *PVOID;
typedef unsigned int ULONG, BOOLEAN, KIRQL;
typedef unsigned int DEVICE_POWER_STATE, POWER_ACTION;
typedef int32_t LONG, NTSTATUS;
typedef uint64_t ULONGLONG;
typedef const char *PCSTR;
#define STATUS_SUCCESS 0
#define STATUS_IO_TIMEOUT -1
#define STATUS_OBJECT_NAME_NOT_FOUND -2
#define STATUS_DEVICE_NOT_READY -3
#define STATUS_INVALID_DEVICE_STATE -5
#define STATUS_INVALID_PARAMETER -6
#define DISPLAY_ADAPTER_HW_ID UINT32_MAX
#define PowerDeviceD0 1
#define PowerDeviceD3 4
#define PowerActionNone 0
#define A740_ZAP_OFF 0
#define NT_SUCCESS(s) ((s)>=0)
#define TRUE 1
#define FALSE 0
#define RTL_NUMBER_OF(x) (sizeof(x)/sizeof(*(x)))
static void LogPrint(const char *message, ...){(void)message;}
#define NT_ASSERT assert
#define KeGetCurrentIrql() 0
#define PASSIVE_LEVEL 0
#define InterlockedExchange(p,v) __atomic_exchange_n(p,v,__ATOMIC_SEQ_CST)
#define InterlockedExchange64 InterlockedExchange
#define InterlockedIncrement(p) (++*(p))
#define KeAcquireSpinLock(l,i) do {assert(!*(l));*(l)=1;*(i)=0;}while(0)
#define KeReleaseSpinLock(l,i) do {assert(*(l)&&!(i));*(l)=0;}while(0)
#define KeWaitForSingleObject(l,a,b,c,d) do {assert(!*(l));*(l)=1;}while(0)
#define KeReleaseMutex(l,f) do {assert(*(l));*(l)=0;}while(0)
static struct {unsigned Gmxc, Votes, Connected;} g_UkeArb;
static unsigned levels[4], failUp, failDown, alias, drops;
static int UkeArbVoteArcLocked(PCSTR name,ULONG level) {
    const char *names[]={"mx.lvl","cx.lvl","mxc.lvl","gfx.lvl"};
    if(alias && !strcmp(name,"mxc.lvl"))return STATUS_OBJECT_NAME_NOT_FOUND;
    if(alias)names[2]="gmxc.lvl";
    unsigned i=0;
    while(i!=4 && strcmp(name,names[i]))++i;
    assert(i<4);
    if(!level)++drops;
    if(i+1==(level?failUp:failDown))return -20;
    levels[i]=level;
    return 0;
}
static int g_HwLock,g_DcvsLock,g_BusyAcctLock,g_AdapterD3,g_HwStopping,g_HwReady=1;
static int g_Cb0Active,g_Cb2Active,g_Gmu,g_Kgsl,g_HfiVa=1,g_RestartAfterD3,g_ResumeNoDisk;
static int g_D3Collapses,g_D3Resumes,g_SuspendCount,g_CurrentFState,g_CurrentFreqHz;
static int g_PreemptDeadlineQpc,g_PreemptRecoveryPending,g_HwEpoch,g_GpuD3PowerCollapse=1;
static int g_BootFailure=-4, bootFail, drainFail, stops, boots;
static int g_ZapState, stopFail, wakeFail, panelOff;
static int HwReady(void){return g_HwReady;}
#define UNREFERENCED_PARAMETER(p) ((void)(p))
static int DispSetPowerState(ULONG id,DEVICE_POWER_STATE state,POWER_ACTION action){
    assert(id==DISPLAY_ADAPTER_HW_ID);
    (void)action;
    if(state==PowerDeviceD0){
        assert(g_HwReady&&!g_AdapterD3);
        if(wakeFail)return -7;
    }
    panelOff=state!=PowerDeviceD0;
    return 0;
}
static struct {unsigned active_fstate;} g_Sched;
static struct {int PolicyLock;uint8_t EngineIdle[3];} adapter,*g_RuntimeAdapter=&adapter;
static int HwIsAdapterInD3(void){return g_AdapterD3;}
static void HwD3Stats(int st){(void)st;assert(!g_HwLock&&!g_DcvsLock);}
static void EngInterruptTelemetry(void){}
static void EngCancelPendingFState(void){}
static void HwDcvsWake(void){}
static void HwWakeFenceWaiters(int b){assert(b);}
static void MsmNotifyScanout(void){}
static void EngNotifyFState(unsigned f){assert(!f);}
static int HwDrainD3Locked(void){assert(g_AdapterD3&&g_HwLock&&!g_DcvsLock);return drainFail?-1:0;}
static int HwStopLockedEx(int retain){
    assert(g_HwLock&&retain);++stops;g_HwReady=0;
    g_UkeArb.Connected=stopFail;
    return stopFail?-8:0;
}
static int HwStartLocked(void){assert(g_ResumeNoDisk&&g_HwLock&&g_AdapterD3);++boots;return g_HwReady=!bootFail;}
static int HwDcvsSendVoteLocked(unsigned gpu,unsigned bw,uint64_t hz,PCSTR reason){
    assert(g_DcvsLock&&gpu==1&&bw==1&&hz==255000000&&reason);return 1;
}
static void HwResetBusyLocked(unsigned e){assert(!e&&g_BusyAcctLock);}
"""
CASES = r"""
int main(void) {
    for (alias=0;alias<=1;++alias) {
        g_UkeArb.Gmxc=0;
        for(failUp=1;failUp<=4;++failUp) {
            assert(UkeArbRailsLocked(1)==-20);
            assert(!UkeArbRailsLocked(0) && !g_UkeArb.Votes);
        }
        failUp=0;
        assert(!UkeArbRailsLocked(1) && g_UkeArb.Votes==15);
        assert(levels[0]==256&&levels[1]==256&&levels[2]==256&&levels[3]==192);
        drops=0;failDown=4;
        assert(UkeArbRailsLocked(0)==-20 && drops==4 && g_UkeArb.Votes==8);
        failDown=0;
        assert(!UkeArbRailsLocked(0) && drops==5 && !g_UkeArb.Votes);
    }
    for(int i=1;i<=100;++i) {
        assert(!HwAdapterSuspend(0)&&!HwAdapterSuspend(0)&&stops==i);
        assert(!g_HwReady&&g_AdapterD3&&g_RestartAfterD3);
        assert(!HwAdapterResume()&&!HwAdapterResume()&&boots==i);
        assert(g_HwReady&&!g_AdapterD3&&!g_RestartAfterD3&&!g_ResumeNoDisk);
    }
    drainFail=1;
    assert(HwAdapterSuspend(0)==-1&&g_HwReady&&!g_AdapterD3);
    drainFail=0;g_GpuD3PowerCollapse=0;
    assert(!HwAdapterSuspend(0)&&g_HwReady&&g_Sched.active_fstate==2);
    assert(!HwAdapterSuspend(1)&&!g_HwReady&&g_D3Collapses==101);
    bootFail=1;
    assert(HwAdapterResume()==-4&&g_AdapterD3&&g_RestartAfterD3&&!g_ResumeNoDisk);
    bootFail=0;
    assert(!HwAdapterResume()&&g_D3Resumes==101);
    assert(!TgSetPowerState(NULL,DISPLAY_ADAPTER_HW_ID,PowerDeviceD3,A740_POWER_HIBERNATE));
    wakeFail=1;
    assert(TgSetPowerState(NULL,DISPLAY_ADAPTER_HW_ID,PowerDeviceD0,0)==-7);
    assert(panelOff&&g_AdapterD3&&!g_HwReady);
    wakeFail=0;
    assert(!TgSetPowerState(NULL,DISPLAY_ADAPTER_HW_ID,PowerDeviceD0,0)&&!panelOff);
    assert(!TgSetPowerState(NULL,DISPLAY_ADAPTER_HW_ID,PowerDeviceD3,0));
    wakeFail=1;
    assert(TgSetPowerState(NULL,DISPLAY_ADAPTER_HW_ID,PowerDeviceD0,0)==-7);
    assert(panelOff&&g_AdapterD3&&g_HwReady);
    wakeFail=0;
    assert(!TgSetPowerState(NULL,DISPLAY_ADAPTER_HW_ID,PowerDeviceD0,0)&&!panelOff);
    g_GpuD3PowerCollapse=1;
    stopFail=bootFail=1;
    assert(TgSetPowerState(NULL,DISPLAY_ADAPTER_HW_ID,PowerDeviceD3,0)==-8);
    assert(panelOff&&g_AdapterD3&&!g_HwReady&&g_UkeArb.Connected);
    stopFail=bootFail=0;
    assert(!TgSetPowerState(NULL,DISPLAY_ADAPTER_HW_ID,PowerDeviceD3,0)&&!g_UkeArb.Connected);
    assert(!TgSetPowerState(NULL,DISPLAY_ADAPTER_HW_ID,PowerDeviceD0,0)&&!panelOff);
    puts("PASS: ARC unwind, alias, release retry, 100 D3 cycles, timeout, S4, display and GPU rollback");
}
"""
if __name__ == "__main__":
    hw = (SRC / "hw.c").read_text()
    run_host_test("gpu_d3", MODEL + routine(hw, "static NTSTATUS UkeArbRailsLocked(") +
                  routine(hw, "NTSTATUS HwAdapterSuspend(") +
                  routine(hw, "NTSTATUS HwAdapterResume(") +
                  routine((SRC / "ddi.c").read_text(), "static NTSTATUS TgSetPowerState(") + CASES)
