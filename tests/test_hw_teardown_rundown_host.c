/* Model the Uke DIRQL-safe reader gate with C11 sequentially consistent atomics. */
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    unsigned epoch;
    unsigned memptrs[4];
    unsigned busy;
    unsigned timestamp;
    unsigned tsens;
} Runtime;

static _Atomic int online, stop;
static _Atomic unsigned readers, samples;
static Runtime *runtime;

static int enter(void)
{
    atomic_fetch_add(&readers, 1);
    if (atomic_load(&online)) return 1;
    atomic_fetch_sub(&readers, 1);
    return 0;
}

static void quiesce(void)
{
    atomic_store(&online, 0);
    while (atomic_load(&readers) != 0) sched_yield();
    free(runtime);
    runtime = NULL;
}

static void *read_runtime(void *unused)
{
    (void)unused;
    while (!atomic_load(&stop)) {
        if (enter()) {
            const Runtime *r = runtime;
            assert(r != NULL);
            unsigned epoch = r->epoch;
            assert(r->memptrs[3] == epoch + 3u);
            assert(r->busy == epoch * 2u);
            assert(r->timestamp == epoch * 3u);
            assert(r->tsens == epoch * 4u);
            atomic_fetch_add(&samples, 1);
            atomic_fetch_sub(&readers, 1);
        } else {
            sched_yield();
        }
    }
    return NULL;
}

int main(void)
{
    pthread_t workers[4];

    assert(!enter());
    quiesce();
    for (unsigned i = 0; i < 4; i++) assert(pthread_create(&workers[i], NULL, read_runtime, NULL) == 0);
    for (unsigned cycle = 1; cycle <= 1000; cycle++) {
        runtime = malloc(sizeof(*runtime));
        assert(runtime != NULL);
        *runtime = (Runtime){cycle, {cycle, cycle + 1u, cycle + 2u, cycle + 3u},
                             cycle * 2u, cycle * 3u, cycle * 4u};
        unsigned before = atomic_load(&samples);
        atomic_store(&online, 1);
        while (atomic_load(&samples) == before) sched_yield();
        quiesce();
        assert(!enter());
        quiesce(); /* Double stop or a partially initialized start. */
    }
    atomic_store(&stop, 1);
    for (unsigned i = 0; i < 4; i++) assert(pthread_join(workers[i], NULL) == 0);
    assert(atomic_load(&readers) == 0);
    printf("PASS: 1000 stop/start cycles and %u gated reads\n", atomic_load(&samples));
    return 0;
}
