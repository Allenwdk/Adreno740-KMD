#ifndef A740_BUSY_H
#define A740_BUSY_H

#include <stdint.h>

/* GMU XO busy ticks are independent of the current GX OPP. */
static inline uint64_t A740BusyElapsedUs(uint64_t delta, uint64_t elapsed_us)
{
    /* 19.2 ticks per microsecond. Divide first to keep the product bounded. */
    uint64_t us = delta / 96u * 5u + (delta % 96u) * 5u / 96u;
    if (us > elapsed_us) us = elapsed_us;
    return us > 50000u ? 50000u : us;
}

#define A740_PID_MAX_DEBT_US 60000u

static inline uint32_t A740BusyAccumulateDebt(uint32_t pending, uint32_t added)
{
    uint64_t sum = (uint64_t)pending + added;
    return sum > A740_PID_MAX_DEBT_US ? A740_PID_MAX_DEBT_US : (uint32_t)sum;
}

/* The last PID receives the rounding remainder so per-PID charging conserves
 * the global sample. Inputs are bounded to one sample and 128 fence weights. */
static inline uint64_t A740BusyShare(uint64_t sample_us, uint64_t distributed,
                                     uint64_t weight, uint64_t total_weight, int last)
{
    if (total_weight == 0u || distributed >= sample_us) return 0u;
    return last ? sample_us - distributed : sample_us * weight / total_weight;
}

static inline uint32_t A740BusyUnusedUs(uint32_t budget, uint64_t used)
{
    return used >= budget ? 0u : budget - (uint32_t)used;
}

static inline int A740IsTelemetry(uint32_t node, uint32_t bytes, int paging, uint32_t pid)
{
    return node == 0u && bytes == 0u && !paging && pid != 0u;
}

#endif
