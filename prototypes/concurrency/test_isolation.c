#undef NDEBUG
/* Runs one heap and one event loop per thread, the model proposed for several
 * VMs in one process. ThreadSanitizer checks that they share no state. */
#include "async.h"
#include "concurrency.h"
#include "memory/gc.h"

#include <assert.h>
#include <stdio.h>

enum { WORKERS = 4, ROUNDS = 200, NODES = 50, STEPS = 25 };

typedef struct {
    ZyGcObject *next;
    long number;
} Node;

typedef struct {
    ZyChannel *results;
    long seed;
} Isolate;

static void trace_node(const void *data, ZyVisit visit, void *context)
{
    visit(((const Node *)data)->next, context);
}

static long run_heap(long seed)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyGcObject *list = NULL;
    long sum = 0;
    assert(heap && zy_gc_add_root(heap, &list));
    for (int round = 0; round < ROUNDS; round++) {
        list = NULL;
        for (int i = 0; i < NODES; i++) {
            ZyGcObject *object = zy_heap_alloc(heap, sizeof(Node), trace_node, NULL);
            assert(object);
            *(Node *)zy_gc_data(object) = (Node){list, seed + i};
            list = object;
        }
        size_t reclaimed = 0;
        assert(zy_gc_collect(heap, &reclaimed));
        assert(reclaimed == (round == 0 ? 0u : (size_t)NODES));
        assert(zy_heap_count(heap) == NODES);
    }
    for (ZyGcObject *object = list; object; object = ((Node *)zy_gc_data(object))->next)
        sum += ((Node *)zy_gc_data(object))->number;
    assert(zy_gc_remove_root(heap, &list));
    zy_heap_destroy(heap);
    return sum;
}

static ZyStep count_steps(void *frame, ZyResult input)
{
    (void)input;
    long *steps = frame;
    ZyStep step = {.action = ++*steps < STEPS ? ZY_YIELD : ZY_RETURN};
    return step;
}

static long run_loop(void)
{
    ZyEventLoop loop = {0};
    ZyTask tasks[2] = {0};
    long steps[2] = {0};
    for (int i = 0; i < 2; i++)
        assert(zy_async(&loop, &tasks[i], (ZyCoroutine){count_steps, &steps[i]}));
    assert(zy_run(&loop));
    assert(tasks[0].state == ZY_DONE && tasks[1].state == ZY_DONE);
    return steps[0] + steps[1];
}

static void run_isolate(void *argument)
{
    Isolate *isolate = argument;
    /* Only a copied number leaves the thread, never a heap pointer. */
    long result = run_heap(isolate->seed) + run_loop();
    assert(zy_channel_send(isolate->results, &result) == ZY_SYNC_OK);
}

int main(void)
{
    long buffer[1];
    ZyChannel results;
    ZyThread threads[WORKERS];
    Isolate isolates[WORKERS];
    long total = 0, expected = 0;
    assert(zy_channel_init(&results, buffer, 1, sizeof(long)) == ZY_SYNC_OK);
    for (int i = 0; i < WORKERS; i++) {
        isolates[i] = (Isolate){&results, 1000L * i};
        expected += NODES * 1000L * i + NODES * (NODES - 1) / 2 + 2 * STEPS;
        assert(zy_thread_start(&threads[i], run_isolate, &isolates[i]) == ZY_SYNC_OK);
    }
    for (int i = 0; i < WORKERS; i++) {
        long result;
        assert(zy_channel_receive(&results, &result) == ZY_SYNC_OK);
        total += result;
    }
    for (int i = 0; i < WORKERS; i++)
        assert(zy_thread_join(&threads[i]) == ZY_SYNC_OK);
    assert(total == expected);
    assert(zy_channel_destroy(&results) == ZY_SYNC_OK);
    printf("isolation: %d heaps and event loops ran in parallel\n", WORKERS);
    return 0;
}
