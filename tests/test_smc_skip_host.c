#include <assert.h>
#include <stdio.h>

#include "a740_smc_policy.h"

static void TestExplicitSkips(void)
{
    const uint32_t gpu = A740_SCM_GPU_INIT_REGS_FID;
    const uint32_t aperture = A740_SCM_CP_APERTURE_FID;
    const uint32_t pas[] = {0x42000201u, 0x42000202u, 0x42000205u, 0x42000206u};

    assert(!A740ScmShouldSkip(gpu, 0, 0));
    assert(!A740ScmShouldSkip(aperture, 0, 0));
    assert(!A740ScmShouldSkip(0, 0, 0));
    assert(!A740ScmShouldSkip(aperture, gpu, 0));
    assert(!A740ScmShouldSkip(gpu, 0, aperture));
    for (size_t i = 0; i < sizeof(pas) / sizeof(pas[0]); ++i) {
        assert(!A740ScmSkipAllowed(pas[i]));
        assert(!A740ScmShouldSkip(pas[i], pas[i], gpu));
        assert(!A740ScmShouldSkip(pas[i], aperture, pas[i]));
    }

#ifdef ADRENO_TARGET_UKE
    assert(A740ScmShouldSkip(gpu, gpu, 0));
    assert(A740ScmShouldSkip(aperture, 0, aperture));
    assert(A740ScmShouldSkip(gpu, aperture, gpu));
    assert(A740ScmShouldSkip(aperture, aperture, gpu));
#else
    assert(!A740ScmShouldSkip(gpu, gpu, 0));
    assert(!A740ScmShouldSkip(aperture, 0, aperture));
#endif
}

static void TestApertureResults(void)
{
    assert(A740ScmApertureResult(1, 0, 0) == A740_SCM_APERTURE_PROGRAMMED);
    assert(A740ScmApertureResult(0, 0, 0) == A740_SCM_APERTURE_FAILED);
    assert(A740ScmApertureResult(0, UINT64_MAX, 0) == A740_SCM_APERTURE_FAILED);
    assert(A740ScmApertureResult(1, A740_SCM_CP_APERTURE_FID, 0) == A740_SCM_APERTURE_FAILED);
    assert(A740ScmApertureResult(1, 0, 1) == A740_SCM_APERTURE_FAILED);
    assert(A740ScmApertureResult(1, UINT64_MAX, 1) == A740_SCM_APERTURE_FAILED);
    assert(A740ScmApertureResult(1, UINT32_MAX, 1) == A740_SCM_APERTURE_FAILED);
    assert(A740ScmApertureResult(1, UINT64_MAX - 1, 0) == A740_SCM_APERTURE_FAILED);
    assert(A740ScmApertureResult(1, UINT64_C(0x1FFFFFFFF), 0) == A740_SCM_APERTURE_FAILED);

#ifdef ADRENO_TARGET_UKE
    assert(A740ScmApertureResult(1, UINT64_MAX, 0) == A740_SCM_APERTURE_UNSUPPORTED);
    assert(A740ScmApertureResult(1, UINT32_MAX, 0) == A740_SCM_APERTURE_UNSUPPORTED);
#else
    assert(A740ScmApertureResult(1, UINT64_MAX, 0) == A740_SCM_APERTURE_FAILED);
    assert(A740ScmApertureResult(1, UINT32_MAX, 0) == A740_SCM_APERTURE_FAILED);
#endif
}

static void TestWaitqPolicy(void)
{
    uint64_t sleepArgs[8] = {2, 1, 0x456, 0, 9, 9, 9, 9};
    assert(A740PasPending(sleepArgs[0]));
    assert(!A740PasWakeAck(sleepArgs, 0));
    assert(A740PasWakeMatches(1, 0, 1, A740_SCM_WAITQ_WAKE_ONE));
    assert(A740PasWakeMatches(1, 0, 1, A740_SCM_WAITQ_WAKE_ALL));
    assert(!A740PasWakeMatches(1, 0, 2, A740_SCM_WAITQ_WAKE_ONE));
    assert(!A740PasWakeMatches(1, 1, 1, A740_SCM_WAITQ_WAKE_ONE));
    assert(!A740PasWakeMatches(1, 0, 1, 0));
    assert(!A740PasWakeMatches(1, 0, 1, 3));

    assert(!A740PasWakePollFatal(1, 0, 0));
    assert(!A740PasWakePollFatal(1, 0, 1));
    assert(!A740PasWakePollFatal(1, (uint64_t)(int64_t)-1, 0));
    assert(!A740PasWakePollFatal(1, UINT32_MAX, 0));
    assert(!A740PasWakePollFatal(1, (uint64_t)(int64_t)-12, 0));
    assert(A740PasWakePollFatal(1, 0, 2));
    assert(A740PasWakePollFatal(1, (uint64_t)(int64_t)-4, 0));

    assert(!A740PasSleepResume(sleepArgs, A740_SCM_MAX_CONTINUATIONS));
    assert(A740PasSleepResume(sleepArgs, 0));
    assert(sleepArgs[0] == A740_SCM_WAITQ_RESUME);
    assert(sleepArgs[1] == 1 && sleepArgs[2] == 0x456);
    for (unsigned i = 3; i < 8; ++i) assert(!sleepArgs[i]);

    sleepArgs[0] = 3;
    assert(!A740PasSleepResume(sleepArgs, 0));
}

int main(void)
{
    uint64_t args[8] = {2, 1, 0x731, 1, 1, 1, 1, 1};
    assert(A740PasPending(args[0]) && !A740PasWakeAck(args, 0));
    assert(!A740PasPending(0) && !A740PasPending(UINT64_MAX));
    args[0] = 3;
    assert(A740PasPending(args[0]) && !A740PasWakeAck(args, 16));
    assert(A740PasWakeAck(args, 0) && args[0] == 0x42002401u);
    assert(args[1] == 1 && args[2] == 0x731);
    for (unsigned i = 3; i < 8; ++i) assert(!args[i]);
    TestWaitqPolicy();
    TestExplicitSkips();
    TestApertureResults();
    puts("PASS: target-specific SCM skips, WAITQ sleep/wake policy, and CP aperture status handling");
    return 0;
}
