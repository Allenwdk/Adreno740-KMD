/*
 * test_contig_pool_host.c - Host unit tests (ASan + UBSan) for the uke
 * boot-reserved <4 GiB contiguous UBWC scanout pool and DispGetUbwcInfo gate.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../src/a740_contig_pool.h"

static void test_add_slot_bounds_and_capacity(void)
{
    A740_CONTIG_POOL pool;
    uint8_t dummy[A740_CONTIG_POOL_MAX_SLOTS + 2];
    uint32_t i;

    a740_contig_pool_reset(&pool);
    assert(pool.slot_count == 0u);
    assert(a740_contig_pool_has_free_slot(&pool) == 0);
    assert(a740_contig_pool_scanout_ubwc_eligible(0, &pool) == 0);
    assert(a740_contig_pool_scanout_ubwc_eligible(1, &pool) == 1);

    /* Reject below 0x80000000, above 4 GiB, undersized, or NULL */
    assert(a740_contig_pool_add_slot(&pool, NULL, 0x90000000ULL, A740_CONTIG_POOL_SLOT_BYTES) == 0);
    assert(a740_contig_pool_add_slot(&pool, &dummy[0], 0x70000000ULL, A740_CONTIG_POOL_SLOT_BYTES) == 0);
    assert(a740_contig_pool_add_slot(&pool, &dummy[0], 0xFF000000ULL, A740_CONTIG_POOL_SLOT_BYTES) == 0);
    assert(a740_contig_pool_add_slot(&pool, &dummy[0], 0x90000000ULL, 16ULL * 1024ULL * 1024ULL) == 0);
    assert(pool.slot_count == 0u);

    /* Fill all 6 slots */
    for (i = 0u; i < A740_CONTIG_POOL_MAX_SLOTS; ++i) {
        uint64_t pa = 0x90000000ULL + (uint64_t)i * A740_CONTIG_POOL_SLOT_BYTES;
        assert(a740_contig_pool_add_slot(&pool, &dummy[i], pa, A740_CONTIG_POOL_SLOT_BYTES) == 1);
    }
    assert(pool.slot_count == A740_CONTIG_POOL_MAX_SLOTS);
    assert(a740_contig_pool_has_free_slot(&pool) == 1);

    /* 7th slot rejected */
    assert(a740_contig_pool_add_slot(&pool, &dummy[A740_CONTIG_POOL_MAX_SLOTS],
                                     0xD0000000ULL, A740_CONTIG_POOL_SLOT_BYTES) == 0);
}

static void test_size_eligibility_and_small_buffers_do_not_starve(void)
{
    A740_CONTIG_POOL pool;
    uint8_t dummy[2];

    a740_contig_pool_reset(&pool);
    assert(a740_contig_pool_add_slot(&pool, &dummy[0], 0x90000000ULL, A740_CONTIG_POOL_SLOT_BYTES) == 1);

    /* Small cursor/cmd buffers (<16 MiB) and oversized (>28 MiB) must bypass pool */
    assert(a740_contig_pool_size_eligible(4096ULL) == 0);
    assert(a740_contig_pool_size_eligible(8ULL * 1024ULL * 1024ULL) == 0);
    assert(a740_contig_pool_size_eligible(32ULL * 1024ULL * 1024ULL) == 0);

    assert(a740_contig_pool_acquire(&pool, 4ULL * 1024ULL * 1024ULL) == NULL);
    assert(pool.in_use_count == 0u);
    assert(pool.acquire_misses == 0ULL);

    /* Pad 7 3200x2136 UBWC 4.0 primary (26,936 KB) and linear (26,700 KB) are eligible */
    assert(a740_contig_pool_size_eligible(26936ULL * 1024ULL) == 1);
    assert(a740_contig_pool_size_eligible(26700ULL * 1024ULL) == 1);
}

static void test_s4_resume_swapchain_cycle_and_exhaustion_gate(void)
{
    A740_CONTIG_POOL pool;
    uint8_t dummy[A740_CONTIG_POOL_MAX_SLOTS + 1];
    void *ptrs[A740_CONTIG_POOL_MAX_SLOTS];
    uint32_t i;
    const uint64_t pad7_ubwc_bytes = 26936ULL * 1024ULL;

    a740_contig_pool_reset(&pool);
    for (i = 0u; i < A740_CONTIG_POOL_MAX_SLOTS; ++i) {
        uint64_t pa = 0x90000000ULL + (uint64_t)i * A740_CONTIG_POOL_SLOT_BYTES;
        assert(a740_contig_pool_add_slot(&pool, &dummy[i], pa, A740_CONTIG_POOL_SLOT_BYTES) == 1);
    }

    /* Acquire all 6 primaries (e.g., DWM triple-buffer + fullscreen app triple-buffer) */
    for (i = 0u; i < A740_CONTIG_POOL_MAX_SLOTS; ++i) {
        assert(a740_contig_pool_scanout_ubwc_eligible(0, &pool) == 1);
        ptrs[i] = a740_contig_pool_acquire(&pool, pad7_ubwc_bytes);
        assert(ptrs[i] == &dummy[i]);
    }
    assert(pool.in_use_count == A740_CONTIG_POOL_MAX_SLOTS);
    assert(pool.acquire_hits == A740_CONTIG_POOL_MAX_SLOTS);

    /* Pool exhausted: stage1=0 must gate UBWC off to avoid scattered UBWC deadlock,
     * while stage1=1 (SM8550) stays eligible. */
    assert(a740_contig_pool_has_free_slot(&pool) == 0);
    assert(a740_contig_pool_scanout_ubwc_eligible(0, &pool) == 0);
    assert(a740_contig_pool_scanout_ubwc_eligible(1, &pool) == 1);

    /* 7th acquire returns NULL and counts as miss */
    assert(a740_contig_pool_acquire(&pool, pad7_ubwc_bytes) == NULL);
    assert(pool.acquire_misses == 1ULL);

    /* Non-pool pointer returns 0 so caller frees via MmFreeContiguous* */
    assert(a740_contig_pool_release(&pool, &dummy[A740_CONTIG_POOL_MAX_SLOTS]) == 0);
    assert(pool.in_use_count == A740_CONTIG_POOL_MAX_SLOTS);

    /* Releasing one slot immediately restores UBWC eligibility and reuses slot */
    assert(a740_contig_pool_release(&pool, ptrs[2]) == 1);
    assert(pool.in_use_count == A740_CONTIG_POOL_MAX_SLOTS - 1u);
    assert(a740_contig_pool_scanout_ubwc_eligible(0, &pool) == 1);

    /* Double-release of a pool slot is safe and still identified as pool-owned */
    assert(a740_contig_pool_release(&pool, ptrs[2]) == 1);
    assert(pool.in_use_count == A740_CONTIG_POOL_MAX_SLOTS - 1u);

    /* Re-acquire gets slot 2 back (simulating S4 resume swapchain recreation) */
    void *reused = a740_contig_pool_acquire(&pool, pad7_ubwc_bytes);
    assert(reused == &dummy[2]);
    assert(pool.in_use_count == A740_CONTIG_POOL_MAX_SLOTS);

    /* Release all */
    for (i = 0u; i < A740_CONTIG_POOL_MAX_SLOTS; ++i) {
        assert(a740_contig_pool_release(&pool, ptrs[i]) == 1);
    }
    assert(pool.in_use_count == 0u);
    assert(a740_contig_pool_has_free_slot(&pool) == 1);
}

int main(void)
{
    test_add_slot_bounds_and_capacity();
    test_size_eligibility_and_small_buffers_do_not_starve();
    test_s4_resume_swapchain_cycle_and_exhaustion_gate();
    printf("test_contig_pool_host: PASS\n");
    return 0;
}
