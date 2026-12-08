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

int main(void)
{
    TestExplicitSkips();
    TestApertureResults();
    puts("PASS: target-specific SCM skips and CP aperture status handling");
    return 0;
}
