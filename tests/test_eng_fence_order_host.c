/*
 * Host regression test for WDDM per-node FIFO fence ordering, preemption queue
 * purging, and monotonic completion guard (prevents BugCheck 0x119(1)).
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NUM_NODES 3u
#define MAX_ITEMS 64u

typedef struct {
    uint32_t node;
    uint32_t fence;
    uint32_t prio;
    int      is_preempt;
} SimItem;

typedef struct {
    SimItem  q[NUM_NODES][MAX_ITEMS];
    uint32_t head[NUM_NODES];
    uint32_t tail[NUM_NODES];
    uint32_t count[NUM_NODES];
    uint32_t high_prio[NUM_NODES];
    uint32_t last_completed[NUM_NODES];
    uint32_t last_submitted[NUM_NODES];
    uint32_t suppressed_count;
} SimEng;

static int fence_is_newer(uint32_t fence, uint32_t last_fence)
{
    return (fence != 0u) && ((int32_t)(fence - last_fence) > 0);
}

static void sim_init(SimEng *e)
{
    memset(e, 0, sizeof(*e));
}

static void sim_submit(SimEng *e, uint32_t node, uint32_t fence, uint32_t prio)
{
    assert(node < NUM_NODES);
    assert(e->count[node] < MAX_ITEMS);
    uint32_t idx = e->tail[node];
    e->q[node][idx].node = node;
    e->q[node][idx].fence = fence;
    e->q[node][idx].prio = prio;
    e->q[node][idx].is_preempt = 0;
    e->tail[node] = (idx + 1u) % MAX_ITEMS;
    e->count[node]++;
    if (prio == 0u) {
        e->high_prio[node]++;
    }
    if (fence != 0u) {
        e->last_submitted[node] = fence;
    }
}

static uint32_t sim_purge_non_preempt(SimEng *e, uint32_t node)
{
    SimItem kept[MAX_ITEMS];
    uint32_t kept_n = 0u;
    uint32_t purged = 0u;
    for (uint32_t i = 0; i < e->count[node]; i++) {
        SimItem it = e->q[node][(e->head[node] + i) % MAX_ITEMS];
        if (it.is_preempt) {
            kept[kept_n++] = it;
        } else {
            purged++;
        }
    }
    e->head[node] = 0u;
    e->tail[node] = kept_n % MAX_ITEMS;
    e->count[node] = kept_n;
    e->high_prio[node] = kept_n; /* all remaining items are preempts */
    for (uint32_t i = 0; i < kept_n; i++) {
        e->q[node][i] = kept[i];
    }
    return purged;
}

static uint32_t sim_preempt(SimEng *e, uint32_t node, uint32_t preempt_fence)
{
    uint32_t purged = sim_purge_non_preempt(e, node);
    assert(e->count[node] < MAX_ITEMS);
    uint32_t idx = e->tail[node];
    e->q[node][idx].node = node;
    e->q[node][idx].fence = preempt_fence;
    e->q[node][idx].prio = 0u;
    e->q[node][idx].is_preempt = 1;
    e->tail[node] = (idx + 1u) % MAX_ITEMS;
    e->count[node]++;
    e->high_prio[node]++;
    return purged;
}

static int sim_dequeue(SimEng *e, SimItem *out)
{
    uint32_t best_node = NUM_NODES;
    uint32_t best_prio = 0xFFFFFFFFu;
    for (uint32_t n = 0; n < NUM_NODES; n++) {
        if (e->count[n] == 0u) {
            continue;
        }
        SimItem *head = &e->q[n][e->head[n]];
        uint32_t eff = head->is_preempt ? 0u : (e->high_prio[n] > 0u ? 1u : (head->prio + 2u));
        if (eff < best_prio) {
            best_prio = eff;
            best_node = n;
        }
    }
    if (best_node >= NUM_NODES) {
        return 0;
    }
    *out = e->q[best_node][e->head[best_node]];
    e->head[best_node] = (e->head[best_node] + 1u) % MAX_ITEMS;
    e->count[best_node]--;
    if ((out->is_preempt || out->prio == 0u) && e->high_prio[best_node] > 0u) {
        e->high_prio[best_node]--;
    }
    return 1;
}

static int sim_notify(SimEng *e, const SimItem *it, uint32_t *reported_last)
{
    if (it->is_preempt) {
        if (reported_last) *reported_last = e->last_completed[it->node];
        return 1;
    }
    if (!fence_is_newer(it->fence, e->last_completed[it->node])) {
        e->suppressed_count++;
        return 0;
    }
    /* WDDM invariant: must be strictly newer than previous completed fence */
    assert(fence_is_newer(it->fence, e->last_completed[it->node]));
    e->last_completed[it->node] = it->fence;
    return 1;
}

static void test_same_node_fifo_with_prio_inheritance(void)
{
    SimEng e;
    SimItem it;
    sim_init(&e);

    /* Reproduces BugCheck 0x119(1, 0xf8f, 0xf90): Node 0 gets normal 3D 0xf8f (prio 2)
     * followed by Flip 0xf90 (prio 0), while Node 2 has low-prio work 0x10 (prio 2). */
    sim_submit(&e, 2, 0x10u, 2u);
    sim_submit(&e, 0, 0xf8fu, 2u);
    sim_submit(&e, 0, 0xf90u, 0u);

    /* Priority inheritance boosts Node 0 ahead of Node 2, AND preserves Node 0 FIFO! */
    assert(sim_dequeue(&e, &it) && it.node == 0u && it.fence == 0xf8fu);
    assert(sim_notify(&e, &it, NULL) == 1);
    assert(sim_dequeue(&e, &it) && it.node == 0u && it.fence == 0xf90u);
    assert(sim_notify(&e, &it, NULL) == 1);
    assert(sim_dequeue(&e, &it) && it.node == 2u && it.fence == 0x10u);
    assert(sim_notify(&e, &it, NULL) == 1);
    assert(e.suppressed_count == 0u);
    printf("PASS: test_same_node_fifo_with_prio_inheritance\n");
}

static void test_cross_node_paging_priority(void)
{
    SimEng e;
    SimItem it;
    sim_init(&e);

    /* Node 1 (Paging, prio 0) must still run ahead of Node 0 (3D, prio 2). */
    sim_submit(&e, 0, 100u, 2u);
    sim_submit(&e, 1, 50u, 0u);
    assert(sim_dequeue(&e, &it) && it.node == 1u && it.fence == 50u);
    assert(sim_notify(&e, &it, NULL) == 1);
    assert(sim_dequeue(&e, &it) && it.node == 0u && it.fence == 100u);
    assert(sim_notify(&e, &it, NULL) == 1);
    printf("PASS: test_cross_node_paging_priority\n");
}

static void test_preempt_purges_stale_and_allows_resubmit(void)
{
    SimEng e;
    SimItem in_flight, it;
    uint32_t preempt_last = 0u;
    sim_init(&e);

    /* Reproduces BugCheck 0x119(1, 0xcdb, 0xcdb):
     * 0xcda is currently running; 0xcdb and 0xcdc are queued; Preempt arrives. */
    sim_submit(&e, 0, 0xcdau, 2u);
    sim_submit(&e, 0, 0xcdbu, 2u);
    sim_submit(&e, 0, 0xcdcu, 2u);
    assert(sim_dequeue(&e, &in_flight) && in_flight.fence == 0xcdau);

    /* PreemptNode purges 0xcdb and 0xcdc while 0xcda is executing */
    assert(sim_preempt(&e, 0, 0x9001u) == 2u);

    /* In-flight 0xcda finishes, then Preempt completes reporting LastCompleted=0xcda */
    assert(sim_notify(&e, &in_flight, NULL) == 1);
    assert(sim_dequeue(&e, &it) && it.is_preempt && it.fence == 0x9001u);
    assert(sim_notify(&e, &it, &preempt_last) == 1);
    assert(preempt_last == 0xcdau);
    assert(!sim_dequeue(&e, &it)); /* No stale 0xcdb or 0xcdc left! */

    /* dxgmms2 re-submits 0xcdb after preemption -> must complete cleanly ONCE */
    sim_submit(&e, 0, 0xcdbu, 2u);
    assert(sim_dequeue(&e, &it) && !it.is_preempt && it.fence == 0xcdbu);
    assert(sim_notify(&e, &it, NULL) == 1);
    assert(e.last_completed[0] == 0xcdbu);
    assert(e.suppressed_count == 0u);
    printf("PASS: test_preempt_purges_stale_and_allows_resubmit\n");
}

static void test_monotonic_guard_and_wraparound(void)
{
    SimEng e;
    SimItem dup = { 0u, 0xcdbu, 2u, 0 };
    SimItem old = { 0u, 0xcdau, 2u, 0 };
    SimItem wrap_max = { 0u, 0xFFFFFFFFu, 2u, 0 };
    SimItem wrap_one = { 0u, 1u, 2u, 0 };
    sim_init(&e);

    assert(sim_notify(&e, &dup, NULL) == 1);
    assert(sim_notify(&e, &dup, NULL) == 0); /* duplicate suppressed */
    assert(sim_notify(&e, &old, NULL) == 0); /* older suppressed */
    assert(e.suppressed_count == 2u);

    /* 32-bit wrap-around: 0xFFFFFFFE -> 0xFFFFFFFF -> 1 */
    e.last_completed[0] = 0xFFFFFFFEu;
    assert(sim_notify(&e, &wrap_max, NULL) == 1);
    assert(e.last_completed[0] == 0xFFFFFFFFu);
    assert(sim_notify(&e, &wrap_one, NULL) == 1);
    assert(e.last_completed[0] == 1u);
    printf("PASS: test_monotonic_guard_and_wraparound\n");
}

int main(void)
{
    test_same_node_fifo_with_prio_inheritance();
    test_cross_node_paging_priority();
    test_preempt_purges_stale_and_allows_resubmit();
    test_monotonic_guard_and_wraparound();
    printf("ALL ENG FENCE ORDERING TESTS PASSED!\n");
    return 0;
}
