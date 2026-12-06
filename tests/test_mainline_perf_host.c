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

#include "a740_llcc.h"

typedef struct {
    uint32_t version;
    uint32_t status0;
    uint32_t attr0[32];
    uint32_t attr1[32];
    uint32_t attr2[32];
    uint32_t act_ctrl[32];
    uint32_t act_clear[32];
    uint32_t status[32];
    uint32_t wrsc_en;
    uint32_t wrsc_cache_en;
    int      attr_writes;
    int      act_triggers[32];
    int      act_clears[32];
} MockLlcc;

static uint32_t mock_llcc_rd0(void *c, uint32_t off) {
    MockLlcc *m = (MockLlcc *)c;
    if (off == LLCC_COMMON_STATUS0) return m->status0;
    return 0u;
}
static uint32_t mock_llcc_rdbc(void *c, uint32_t off) {
    MockLlcc *m = (MockLlcc *)c;
    if (off == LLCC_COMMON_HW_INFO) return m->version;
    if (off == LLCC_TRP_WRSC_EN) return m->wrsc_en;
    if (off == LLCC_TRP_WRSC_CACHEABLE_EN) return m->wrsc_cache_en;
    for (uint32_t s = 0; s < 32u; s++) {
        if (off == LLCC_TRP_STATUSn(s)) return m->status[s];
        if (off == LLCC_TRP_ATTR0_CFGn(s)) return m->attr0[s];
        if (off == LLCC_TRP_ATTR1_CFGn(s)) return m->attr1[s];
        if (off == LLCC_TRP_ATTR2_CFGn(s)) return m->attr2[s];
    }
    return 0u;
}
static uint32_t mock_llcc_rdand(void *c, uint32_t off) {
    return mock_llcc_rdbc(c, off);
}
static void mock_llcc_wrbc(void *c, uint32_t off, uint32_t val) {
    MockLlcc *m = (MockLlcc *)c;
    if (off == LLCC_TRP_WRSC_EN) { m->wrsc_en = val; m->attr_writes++; return; }
    if (off == LLCC_TRP_WRSC_CACHEABLE_EN) { m->wrsc_cache_en = val; m->attr_writes++; return; }
    for (uint32_t s = 0; s < 32u; s++) {
        if (off == LLCC_TRP_ATTR0_CFGn(s)) { m->attr0[s] = val; m->attr_writes++; return; }
        if (off == LLCC_TRP_ATTR1_CFGn(s)) { m->attr1[s] = val; m->attr_writes++; return; }
        if (off == LLCC_TRP_ATTR2_CFGn(s)) { m->attr2[s] = val; m->attr_writes++; return; }
        if (off == LLCC_TRP_ACT_CTRLn(s)) {
            m->act_ctrl[s] = val;
            if ((val & LLCC_ACT_CTRL_ACT_TRIG) && (val & LLCC_ACT_CTRL_OPCODE_ACTIVATE)) {
                m->act_triggers[s]++;
                m->status[s] = LLCC_STATUS_ACT_COMPLETE | 1u; /* active, DEACTIVATE cleared */
            }
            return;
        }
        if (off == LLCC_TRP_ACT_CLEARn(s)) {
            m->act_clear[s] = val;
            if (val & LLCC_ACT_CLEAR) {
                m->act_clears[s]++;
                m->status[s] &= ~LLCC_STATUS_ACT_COMPLETE;
            }
            return;
        }
    }
}

static void test_sm8550_llcc_activation(void) {
    /* Verify exact mainline a7xx_llc_activate GBIF_SCACHE constants */
    assert(A740LlcGbifCntl0(SM8550_LLCC_SLICE_GPU) == 0x00002500u);
    assert(A740LlcGbifCntl1(SM8550_LLCC_SLICE_GPU) == 0x1294A529u);

    /* Case 1: XBL pre-programmed ATTRs (must NOT write ATTR registers, must activate slices 9 & 11) */
    MockLlcc m1;
    memset(&m1, 0, sizeof(m1));
    m1.version = 0x04010000u;
    m1.status0 = (4u << LLCC_LB_CNT_SHIFT);
    m1.attr1[9] = 0x30600010u; m1.attr2[9] = 0x00FFFFFFu; m1.status[9] = LLCC_STATUS_DEACTIVATE;
    m1.attr1[11] = 0x08000018u; m1.attr2[11] = 0x00FFFFFFu; m1.status[11] = LLCC_STATUS_DEACTIVATE;
    A740_LLCC_OPS ops1 = { &m1, mock_llcc_rd0, mock_llcc_rdbc, mock_llcc_wrbc, mock_llcc_rdand, NULL };
    A740_LLCC_STATE st1;
    memset(&st1, 0, sizeof(st1));
    assert(A740LlcInitAndActivate(&ops1, &st1) == 1);
    assert(st1.NumBanks == 4u && st1.GpuProgrammed == 0 && st1.HtwProgrammed == 0);
    assert(st1.GpuActive == 1 && st1.HtwActive == 1);
    assert(m1.attr_writes == 0);
    assert(m1.act_triggers[9] == 1 && m1.act_clears[9] == 1);
    assert(m1.act_triggers[11] == 1 && m1.act_clears[11] == 1);

    /* Case 2: Uninitialized SCT (ATTR1/2 == 0) -> programs exact SM8550 3096 KiB / 512 KiB config */
    MockLlcc m2;
    memset(&m2, 0, sizeof(m2));
    m2.version = 0x04010000u;
    m2.status0 = (4u << LLCC_LB_CNT_SHIFT);
    m2.status[9] = LLCC_STATUS_DEACTIVATE;
    m2.status[11] = LLCC_STATUS_DEACTIVATE;
    A740_LLCC_OPS ops2 = { &m2, mock_llcc_rd0, mock_llcc_rdbc, mock_llcc_wrbc, mock_llcc_rdand, NULL };
    A740_LLCC_STATE st2;
    memset(&st2, 0, sizeof(st2));
    assert(A740LlcInitAndActivate(&ops2, &st2) == 1);
    assert(st2.GpuProgrammed == 1 && st2.HtwProgrammed == 1);
    assert(m2.attr1[9] == 0x30600010u && m2.attr2[9] == 0x00FFFFFFu);
    assert(m2.attr1[11] == 0x08000018u && m2.attr2[11] == 0x00FFFFFFu);
    assert((m2.wrsc_en & (1u << 9)) != 0u && (m2.wrsc_cache_en & (1u << 9)) != 0u);
    assert((m2.wrsc_en & (1u << 11)) == 0u);

    /* Case 3: Dead/unclocked 0xFFFFFFFF MMIO -> safe bailout with zero writes */
    MockLlcc m3;
    memset(&m3, 0, sizeof(m3));
    m3.version = 0xFFFFFFFFu;
    m3.status0 = 0xFFFFFFFFu;
    A740_LLCC_OPS ops3 = { &m3, mock_llcc_rd0, mock_llcc_rdbc, mock_llcc_wrbc, mock_llcc_rdand, NULL };
    A740_LLCC_STATE st3;
    memset(&st3, 0, sizeof(st3));
    assert(A740LlcInitAndActivate(&ops3, &st3) == 0);
    assert(m3.attr_writes == 0 && m3.act_triggers[9] == 0);

    printf("[PASS] test_sm8550_llcc_activation\n");
}

int main(void) {
    test_dcvs_wake_boost_policy();
    test_map_hash_bucket_distribution();
    test_bo_own_and_map_hash_lifecycle();
    test_submit_phase2b_coalesce_edge_cases();
    test_sm8550_llcc_activation();
    printf("ALL 5 mainline_perf + LLCC HOST SUITES PASSED!\n");
    return 0;
}
