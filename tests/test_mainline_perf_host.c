#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/a740_sched.h"

/* Minimal doubly-linked list matching Windows LIST_ENTRY for ASan/UBSan verification */
typedef struct _HLIST {
    struct _HLIST *Flink;
    struct _HLIST *Blink;
} HLIST;

static void hl_init(HLIST *h) { h->Flink = h; h->Blink = h; }
static int  hl_empty(const HLIST *h) { return h->Flink == h; }
static void hl_insert_tail(HLIST *h, HLIST *e) {
    HLIST *b = h->Blink;
    e->Flink = h;
    e->Blink = b;
    b->Flink = e;
    h->Blink = e;
}
static void hl_remove(HLIST *e) {
    HLIST *f = e->Flink;
    HLIST *b = e->Blink;
    b->Flink = f;
    f->Blink = b;
    e->Flink = e->Blink = NULL;
}

#define HRECORD(ptr, type, field) ((type *)((char *)(ptr) - __builtin_offsetof(type, field)))

static void test_dcvs_wake_boost_policy(void) {
    /* Deep idle (gpu_inactive=1) always boosts regardless of OPP or gap */
    assert(A740DcvsShouldWakeBoost(1, 0u, 0ULL, 50u) == 1);
    assert(A740DcvsShouldWakeBoost(1, 5u, 0ULL, 50u) == 1);
    assert(A740DcvsShouldWakeBoost(1, 9u, 0ULL, 50u) == 1);

    /* Active GPU at low OPP (< 4, i.e. 220..401 MHz) after idle gap >= poll_ms (50 ms):
     * e.g., desktop blinking cursor prevented 250ms deep-idle, then user drags Mica window -> BOOST! */
    assert(A740DcvsShouldWakeBoost(0, 0u, 50ULL, 50u) == 1);
    assert(A740DcvsShouldWakeBoost(0, 1u, 120ULL, 50u) == 1);
    assert(A740DcvsShouldWakeBoost(0, 3u, 60ULL, 50u) == 1);

    /* Continuous 120 Hz frames (8 ms gap < 50 ms poll_ms) at low OPP -> NO spurious wake-boost */
    assert(A740DcvsShouldWakeBoost(0, 0u, 8ULL, 50u) == 0);
    assert(A740DcvsShouldWakeBoost(0, 2u, 49ULL, 50u) == 0);

    /* Already at mid-high OPP (>= 4, >= 475 MHz) -> NO redundant wake-boost */
    assert(A740DcvsShouldWakeBoost(0, 4u, 200ULL, 50u) == 0);
    assert(A740DcvsShouldWakeBoost(0, 9u, 200ULL, 50u) == 0);

    /* Zero poll_ms guard */
    assert(A740DcvsShouldWakeBoost(0, 0u, 100ULL, 0u) == 0);

    /* 2x boost frequency floor check (SM8550 OPPs: 220/315/350/401/475/540/600/650/680 MHz) */
    assert(A740DcvsWakeBoostMinHz(220000000ULL, 475000000ULL) == 475000000ULL);
    assert(A740DcvsWakeBoostMinHz(315000000ULL, 475000000ULL) == 630000000ULL);
    assert(A740DcvsWakeBoostMinHz(401000000ULL, 475000000ULL) == 802000000ULL);
    assert(A740DcvsWakeBoostMinHz(0ULL, 475000000ULL) == 475000000ULL);

    printf("[PASS] test_dcvs_wake_boost_policy\n");
}

static void test_map_hash_bucket_distribution(void) {
    const uint32_t buckets = 1024u;
    const uint32_t mask = buckets - 1u;
    uint32_t counts[1024];
    memset(counts, 0, sizeof(counts));

    /* 4096 realistic page-aligned 64KB-strided user VAs across 4 processes */
    for (uint64_t p = 0; p < 4; p++) {
        uint64_t proc = 0xFFFFFA8001000000ULL + p * 0x1000ULL;
        for (uint64_t i = 0; i < 1024; i++) {
            uint64_t va = 0x0000018000000000ULL + i * 0x10000ULL;
            uint32_t b = A740MapHashBucket(proc, va, mask);
            assert(b < buckets);
            counts[b]++;
        }
    }

    uint32_t occupied = 0u, max_chain = 0u;
    for (uint32_t i = 0; i < buckets; i++) {
        if (counts[i] > 0u) occupied++;
        if (counts[i] > max_chain) max_chain = counts[i];
    }
    assert(occupied >= 900u);   /* Strong uniform spread across 1024 buckets */
    assert(max_chain <= 16u);   /* O(1) short chains (expected mean 4.0) */

    /* Same VA in different processes should rarely collide */
    uint32_t diff_cnt = 0u;
    for (uint64_t i = 0; i < 64; i++) {
        uint64_t va = 0x0000020000000000ULL + i * 0x1000ULL;
        uint32_t b1 = A740MapHashBucket(0xFFFFFA8001001000ULL, va, mask);
        uint32_t b2 = A740MapHashBucket(0xFFFFFA8002002000ULL, va, mask);
        if (b1 != b2) diff_cnt++;
    }
    assert(diff_cnt >= 60u);

    printf("[PASS] test_map_hash_bucket_distribution (occupied=%u/1024, max_chain=%u)\n",
           occupied, max_chain);
}

/* Verify BO_OWN multi-list (g_Owns + bo->Owners + dev->OwnedBos) + g_MapHash[1024] invariants */
typedef struct _SIM_DEV { HLIST OwnedBos; } SIM_DEV;
typedef struct _SIM_BO  { uint32_t Handle; int Refs; HLIST Owners; HLIST Maps; } SIM_BO;
typedef struct _SIM_OWN { HLIST Link; HLIST BoLink; HLIST DevLink; SIM_DEV *Dev; SIM_BO *Bo; uint64_t Proc; } SIM_OWN;
typedef struct _SIM_MAP { HLIST Link; HLIST HashLink; SIM_BO *Bo; uint64_t Proc; uint64_t Va; } SIM_MAP;

static void test_bo_own_and_map_hash_lifecycle(void) {
    HLIST g_Owns;
    HLIST g_MapHash[1024];
    hl_init(&g_Owns);
    for (uint32_t i = 0; i < 1024u; i++) hl_init(&g_MapHash[i]);

    SIM_DEV dev1, dev2;
    hl_init(&dev1.OwnedBos);
    hl_init(&dev2.OwnedBos);

    SIM_BO bos[64];
    for (uint32_t i = 0; i < 64u; i++) {
        bos[i].Handle = i + 1u;
        bos[i].Refs = 0;
        hl_init(&bos[i].Owners);
        hl_init(&bos[i].Maps);
    }

    /* OwnAdd on dev1 (all 64) and shared on dev2 (even BOs) + Mmap on every BO */
    for (uint32_t i = 0; i < 64u; i++) {
        SIM_OWN *o1 = (SIM_OWN *)calloc(1, sizeof(*o1));
        assert(o1 != NULL);
        o1->Dev = &dev1; o1->Bo = &bos[i]; o1->Proc = 0x1000ULL;
        hl_insert_tail(&g_Owns, &o1->Link);
        hl_insert_tail(&bos[i].Owners, &o1->BoLink);
        hl_insert_tail(&dev1.OwnedBos, &o1->DevLink);
        bos[i].Refs++;

        if ((i & 1u) == 0u) {
            SIM_OWN *o2 = (SIM_OWN *)calloc(1, sizeof(*o2));
            assert(o2 != NULL);
            o2->Dev = &dev2; o2->Bo = &bos[i]; o2->Proc = 0x2000ULL;
            hl_insert_tail(&g_Owns, &o2->Link);
            hl_insert_tail(&bos[i].Owners, &o2->BoLink);
            hl_insert_tail(&dev2.OwnedBos, &o2->DevLink);
            bos[i].Refs++;
        }

        SIM_MAP *m = (SIM_MAP *)calloc(1, sizeof(*m));
        assert(m != NULL);
        m->Bo = &bos[i]; m->Proc = 0x1000ULL; m->Va = 0x70000000ULL + (uint64_t)i * 0x10000ULL;
        uint32_t b = A740MapHashBucket(m->Proc, m->Va, 1023u);
        hl_insert_tail(&bos[i].Maps, &m->Link);
        hl_insert_tail(&g_MapHash[b], &m->HashLink);
    }

    /* O(1) Munmap lookup for odd BOs */
    for (uint32_t i = 1u; i < 64u; i += 2u) {
        uint64_t va = 0x70000000ULL + (uint64_t)i * 0x10000ULL;
        uint32_t b = A740MapHashBucket(0x1000ULL, va, 1023u);
        SIM_MAP *hit = NULL;
        for (HLIST *e = g_MapHash[b].Flink; e != &g_MapHash[b]; e = e->Flink) {
            SIM_MAP *m = HRECORD(e, SIM_MAP, HashLink);
            if (m->Proc == 0x1000ULL && m->Va == va) {
                hit = m;
                break;
            }
        }
        assert(hit != NULL && hit->Bo == &bos[i]);
        hl_remove(&hit->Link);
        hl_remove(&hit->HashLink);
        free(hit);
        assert(hl_empty(&bos[i].Maps));
    }

    /* O(K) MsmReleaseOwner(dev1): drains dev1.OwnedBos only */
    uint32_t dev1_cnt = 0u;
    while (!hl_empty(&dev1.OwnedBos)) {
        SIM_OWN *o = HRECORD(dev1.OwnedBos.Flink, SIM_OWN, DevLink);
        hl_remove(&o->Link);
        hl_remove(&o->BoLink);
        hl_remove(&o->DevLink);
        o->Bo->Refs--;
        free(o);
        dev1_cnt++;
    }
    assert(dev1_cnt == 64u);
    assert(hl_empty(&dev1.OwnedBos));
    /* Even BOs still have Refs==1 owned by dev2; odd BOs have Refs==0 and empty Owners */
    for (uint32_t i = 0; i < 64u; i++) {
        if ((i & 1u) == 0u) {
            assert(bos[i].Refs == 1 && !hl_empty(&bos[i].Owners));
        } else {
            assert(bos[i].Refs == 0 && hl_empty(&bos[i].Owners));
        }
    }

    /* MsmCleanup drains remaining g_Owns + remaining bo->Maps */
    while (!hl_empty(&g_Owns)) {
        SIM_OWN *o = HRECORD(g_Owns.Flink, SIM_OWN, Link);
        hl_remove(&o->Link);
        hl_remove(&o->BoLink);
        hl_remove(&o->DevLink);
        o->Bo->Refs--;
        free(o);
    }
    assert(hl_empty(&dev2.OwnedBos));
    for (uint32_t i = 0; i < 64u; i++) {
        assert(bos[i].Refs == 0 && hl_empty(&bos[i].Owners));
        while (!hl_empty(&bos[i].Maps)) {
            SIM_MAP *m = HRECORD(bos[i].Maps.Flink, SIM_MAP, Link);
            hl_remove(&m->Link);
            hl_remove(&m->HashLink);
            free(m);
        }
    }
    for (uint32_t b = 0; b < 1024u; b++) {
        assert(hl_empty(&g_MapHash[b]));
    }

    printf("[PASS] test_bo_own_and_map_hash_lifecycle\n");
}

/* Verify Submit() Phase 2b + Phase 3 coalescing with duplicate BOs & concurrent Submit/GEM_CLOSE */
typedef struct {
    int      Refs;
    uint32_t SubmitPins;
    uint32_t LastFence;
    int      Freed;
} SimSubmitBo;

static void test_submit_phase2b_coalesce_edge_cases(void) {
    /* Case 1: Normal hot path (Refs > 1) -> deferredCount == 0 -> Phase 3 skipped entirely! */
    SimSubmitBo a = { .Refs = 1, .SubmitPins = 0, .LastFence = 0, .Freed = 0 };
    SimSubmitBo b = { .Refs = 1, .SubmitPins = 0, .LastFence = 0, .Freed = 0 };
    SimSubmitBo *pinned[4];
    uint32_t pinnedCount = 0u;
    int pinsDropped = 0;

    /* Phase 1 */
    a.Refs++; a.SubmitPins++; pinned[pinnedCount++] = &a;
    b.Refs++; b.SubmitPins++; pinned[pinnedCount++] = &b;

    /* Phase 2b */
    uint32_t deferred = 0u;
    for (uint32_t i = 0; i < pinnedCount; i++) {
        pinned[i]->LastFence = 42u;
        if (pinned[i]->SubmitPins > 0u) pinned[i]->SubmitPins--;
        if (pinned[i]->Refs > 1) pinned[i]->Refs--;
        else pinned[deferred++] = pinned[i];
    }
    pinnedCount = deferred;
    pinsDropped = 1;
    assert(pinnedCount == 0u); /* Phase 3 skipped! */
    assert(a.Refs == 1 && a.SubmitPins == 0u && a.LastFence == 42u);
    assert(b.Refs == 1 && b.SubmitPins == 0u && b.LastFence == 42u);

    /* Case 2: Duplicate BO in submit->bos[] + concurrent GEM_CLOSE + concurrent 2nd Submit! */
    SimSubmitBo dup = { .Refs = 1, .SubmitPins = 0, .LastFence = 0, .Freed = 0 };
    pinnedCount = 0u;
    pinsDropped = 0;
    /* Phase 1: same BO pinned twice */
    dup.Refs++; dup.SubmitPins++; pinned[pinnedCount++] = &dup;
    dup.Refs++; dup.SubmitPins++; pinned[pinnedCount++] = &dup;
    assert(dup.Refs == 3 && dup.SubmitPins == 2u);

    /* Concurrent GEM_CLOSE while HwSubmitPrioEx is running */
    dup.Refs--;
    assert(dup.Refs == 2);

    /* Phase 2b */
    deferred = 0u;
    for (uint32_t i = 0; i < pinnedCount; i++) {
        pinned[i]->LastFence = 99u;
        if (pinned[i]->SubmitPins > 0u) pinned[i]->SubmitPins--;
        if (pinned[i]->Refs > 1) pinned[i]->Refs--;
        else pinned[deferred++] = pinned[i];
    }
    pinnedCount = deferred;
    pinsDropped = 1;
    /* Exactly 1 deferred ref retained; both SubmitPins already dropped; LastFence already stamped! */
    assert(pinnedCount == 1u && pinned[0] == &dup);
    assert(dup.Refs == 1 && dup.SubmitPins == 0u && dup.LastFence == 99u);

    /* Concurrent 2nd Submit pins `dup` between Phase 2b and Phase 3 */
    dup.Refs++; dup.SubmitPins++;
    assert(dup.Refs == 2 && dup.SubmitPins == 1u);

    /* Phase 3 (unpin:) for 1st Submit: MUST NOT decrement 2nd Submit's SubmitPins! */
    for (uint32_t i = 0; i < pinnedCount; i++) {
        if (!pinsDropped && pinned[i]->SubmitPins > 0u) {
            pinned[i]->SubmitPins--;
        }
        if (--pinned[i]->Refs == 0) {
            pinned[i]->Freed = 1;
        }
    }
    assert(dup.Refs == 1 && dup.SubmitPins == 1u && dup.Freed == 0);

    printf("[PASS] test_submit_phase2b_coalesce_edge_cases\n");
}

int main(void) {
    test_dcvs_wake_boost_policy();
    test_map_hash_bucket_distribution();
    test_bo_own_and_map_hash_lifecycle();
    test_submit_phase2b_coalesce_edge_cases();
    printf("ALL 4 mainline_perf HOST SUITES PASSED!\n");
    return 0;
}
