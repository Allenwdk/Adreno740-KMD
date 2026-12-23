/*
 * a740_contig_pool.h - Pure, host-testable <4 GiB contiguous scanout pool
 *
 * On SM7675 (uke / Pad 7), MDSS SMMU runs in ABL identity-bypass mode
 * (stage1=0), so UBWC 4.0 direct scanout requires <4 GiB physically
 * contiguous WC backing (~26.3 MiB for 3200x2136 RGBA8 UBWC).
 * After S4 hibernate/resume, <4 GiB RAM can fragment and cause live
 * MmAllocateContiguousMemorySpecifyCache() calls to fail.
 *
 * Reserving 6 x 28 MiB slots at boot (168 MiB total, pinned across S4 by
 * Windows hibernate) keeps DWM triple-buffering + transition swapchains on
 * UBWC 4.0 without silent fallback, while exposing a free-slot check so
 * DispGetUbwcInfo() can safely gate a 7th concurrent swapchain to linear.
 */
#ifndef A740_CONTIG_POOL_H
#define A740_CONTIG_POOL_H

#include <stddef.h>
#include <stdint.h>

#ifdef _MSC_VER
#define A740_CONTIG_POOL_INLINE static __inline
#else
#define A740_CONTIG_POOL_INLINE static inline
#endif

#define A740_CONTIG_POOL_MAX_SLOTS   6u
#define A740_CONTIG_POOL_MIN_BYTES   (16ULL * 1024ULL * 1024ULL)
#define A740_CONTIG_POOL_SLOT_BYTES  (28ULL * 1024ULL * 1024ULL)
#define A740_CONTIG_POOL_PA_MIN      0x80000000ULL
#define A740_CONTIG_POOL_PA_LIMIT    0x100000000ULL

typedef struct A740_CONTIG_POOL_SLOT {
    void    *base_va;
    uint64_t base_pa;
    uint64_t bytes;
    uint32_t in_use;
    uint32_t reserved;
} A740_CONTIG_POOL_SLOT;

typedef struct A740_CONTIG_POOL {
    A740_CONTIG_POOL_SLOT slots[A740_CONTIG_POOL_MAX_SLOTS];
    uint32_t              slot_count;
    uint32_t              in_use_count;
    uint64_t              acquire_hits;
    uint64_t              acquire_misses;
} A740_CONTIG_POOL;

A740_CONTIG_POOL_INLINE void a740_contig_pool_reset(A740_CONTIG_POOL *pool)
{
    uint32_t i;
    if (pool == NULL) {
        return;
    }
    for (i = 0u; i < A740_CONTIG_POOL_MAX_SLOTS; ++i) {
        pool->slots[i].base_va  = NULL;
        pool->slots[i].base_pa  = 0ULL;
        pool->slots[i].bytes    = 0ULL;
        pool->slots[i].in_use   = 0u;
        pool->slots[i].reserved = 0u;
    }
    pool->slot_count     = 0u;
    pool->in_use_count   = 0u;
    pool->acquire_hits   = 0ULL;
    pool->acquire_misses = 0ULL;
}

A740_CONTIG_POOL_INLINE int a740_contig_pool_add_slot(
    A740_CONTIG_POOL *pool,
    void *base_va,
    uint64_t base_pa,
    uint64_t bytes)
{
    A740_CONTIG_POOL_SLOT *slot;
    if (pool == NULL || base_va == NULL) {
        return 0;
    }
    if (pool->slot_count >= A740_CONTIG_POOL_MAX_SLOTS) {
        return 0;
    }
    if (bytes < A740_CONTIG_POOL_SLOT_BYTES) {
        return 0;
    }
    if (base_pa < A740_CONTIG_POOL_PA_MIN ||
        base_pa > A740_CONTIG_POOL_PA_LIMIT ||
        bytes > (A740_CONTIG_POOL_PA_LIMIT - base_pa)) {
        return 0;
    }
    slot = &pool->slots[pool->slot_count++];
    slot->base_va  = base_va;
    slot->base_pa  = base_pa;
    slot->bytes    = bytes;
    slot->in_use   = 0u;
    slot->reserved = 0u;
    return 1;
}

A740_CONTIG_POOL_INLINE int a740_contig_pool_size_eligible(uint64_t size)
{
    return (size >= A740_CONTIG_POOL_MIN_BYTES &&
            size <= A740_CONTIG_POOL_SLOT_BYTES) ? 1 : 0;
}

A740_CONTIG_POOL_INLINE void *a740_contig_pool_acquire(
    A740_CONTIG_POOL *pool,
    uint64_t size)
{
    uint32_t i;
    if (pool == NULL || !a740_contig_pool_size_eligible(size)) {
        return NULL;
    }
    for (i = 0u; i < pool->slot_count; ++i) {
        if (pool->slots[i].in_use == 0u &&
            pool->slots[i].base_va != NULL &&
            pool->slots[i].bytes >= size) {
            pool->slots[i].in_use = 1u;
            pool->in_use_count++;
            pool->acquire_hits++;
            return pool->slots[i].base_va;
        }
    }
    pool->acquire_misses++;
    return NULL;
}

/* Returns 1 if base_va belonged to the pool (caller must NOT free it to OS),
 * or 0 if base_va is not a pool slot (caller frees via MmFreeContiguous*). */
A740_CONTIG_POOL_INLINE int a740_contig_pool_release(
    A740_CONTIG_POOL *pool,
    const void *base_va)
{
    uint32_t i;
    if (pool == NULL || base_va == NULL) {
        return 0;
    }
    for (i = 0u; i < pool->slot_count; ++i) {
        if (pool->slots[i].base_va == base_va) {
            if (pool->slots[i].in_use != 0u) {
                pool->slots[i].in_use = 0u;
                if (pool->in_use_count > 0u) {
                    pool->in_use_count--;
                }
            }
            return 1;
        }
    }
    return 0;
}

A740_CONTIG_POOL_INLINE int a740_contig_pool_has_free_slot(
    const A740_CONTIG_POOL *pool)
{
    if (pool == NULL || pool->slot_count == 0u) {
        return 0;
    }
    return (pool->in_use_count < pool->slot_count) ? 1 : 0;
}

A740_CONTIG_POOL_INLINE int a740_contig_pool_scanout_ubwc_eligible(
    int stage1_active,
    const A740_CONTIG_POOL *pool)
{
    return (stage1_active != 0 || a740_contig_pool_has_free_slot(pool) != 0) ? 1 : 0;
}

#endif /* A740_CONTIG_POOL_H */
