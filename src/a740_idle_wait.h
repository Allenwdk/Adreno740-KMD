#pragma once

#include <stdint.h>

static inline int A740DcvsNeedsSample(int available, int f0, int inactive,
                                     int work, int recovery, int thermal)
{
    return available && (recovery || thermal || work || (f0 && !inactive));
}

static inline int A740DcvsIdleDue(int work, uint64_t elapsedUs, uint32_t inactiveMs)
{
    return !work && elapsedUs >= (uint64_t)inactiveMs * 1000;
}

static inline int A740ShrinkPressure(uint64_t dontNeed, uint64_t live)
{
    return dontNeed > 32ULL * 1024 * 1024 && live > 384ULL * 1024 * 1024;
}

static inline int A740ShrinkShouldWake(int wasPressure, int pressure, int newCandidate)
{
    return pressure && (!wasPressure || newCandidate);
}

#define A740_LOG_FLUSH_100NS 20000000LL

static inline int64_t A740LogMarkDirty(int64_t deadline, int64_t now)
{
    return deadline == 0 ? now + A740_LOG_FLUSH_100NS : deadline;
}

static inline int64_t A740LogFlushRemaining(int64_t deadline, int64_t now)
{
    return deadline == 0 ? -1 : (deadline > now ? deadline - now : 0);
}
