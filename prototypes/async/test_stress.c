#ifdef NDEBUG
#undef NDEBUG
#endif
#include "async_frame.h"
#include "zyron/text.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ROUNDS = 4, BATCH = 1000, DEPTH = 1000 };

typedef struct {
    ZyTask task;
    size_t index;
    size_t count;
    size_t round;
    size_t *turn;
} Worker;

static ZyStep tick(void *context, ZyResult input)
{
    Worker *w = context;
    assert(input.signal == ZY_START);
    assert(*w->turn == w->round * w->count + w->index);
    ++*w->turn;
    if (++w->round < ROUNDS) {
        return (ZyStep){.action = ZY_YIELD};
    }
    return (ZyStep){ZY_RETURN, NULL, &w->index};
}

static void check_empty(const ZyEventLoop *loop)
{
    assert(!loop->running && !loop->ready.head && !loop->ready.tail);
}

static void test_fifo(size_t count)
{
    ZyEventLoop loop = {0};
    Worker *workers = calloc(count, sizeof(*workers));
    assert(workers);
    size_t turn = 0;
    for (size_t i = 0; i < count; ++i) {
        Worker *w = &workers[i];
        w->index = i;
        w->count = count;
        w->turn = &turn;
        assert(zy_async(&loop, &w->task, (ZyCoroutine){tick, w}));
    }
    assert(zy_run(&loop) && turn == ROUNDS * count);
    check_empty(&loop);
    for (size_t i = 0; i < count; ++i) {
        Worker *w = &workers[i];
        assert(w->round == ROUNDS && w->task.state == ZY_DONE);
        assert(w->task.result.payload == &w->index && !w->task.next);
    }
    free(workers);
}

static void *tracked_alloc(void *context, size_t bytes)
{
    void *ptr = malloc(bytes);
    if (ptr) {
        ++*(size_t *)context;
    }
    return ptr;
}

static void tracked_free(void *context, void *ptr)
{
    size_t *live = context;
    assert(ptr && *live);
    --*live;
    free(ptr);
}

static void start(ZyAsyncStack *vm, ZyEventLoop *loop, ZyValueTask *task,
                  ZyValueExecute run, void *context)
{
    static const ZyFunction fn = {.name = "stress", .local_count = 1};
    vm->stack[vm->top++] = zy_nil();
    assert(zy_call_enter(vm->calls, &fn, 0, &vm->top) == ZY_CALL_OK);
    vm->stack[vm->top - 1] = zy_nil();
    assert(zy_async_value(loop, task, vm, run, context));
    assert(!vm->top && !vm->calls->count);
}

static ZyValueStep leaf(ZyAsyncStack *vm, void *context, ZySignal signal, ZyValue input)
{
    (void)input;
    assert(signal == ZY_START);
    if (context) {
        ZyValue error;
        assert(zy_text_new(vm->heap, "fault", 5, &error) == ZY_VAL_OK);
        return (ZyValueStep){ZY_THROW, NULL, error};
    }
    return (ZyValueStep){ZY_RETURN, NULL, zy_whole(1)};
}

static ZyValueStep wait_one(ZyAsyncStack *vm, void *context, ZySignal signal, ZyValue input)
{
    ZyCallFrame *call = zy_call_current(vm->calls);
    ZyValue *local = &vm->stack[call->base];
    if (call->ip == 0) {
        assert(signal == ZY_START);
        assert(zy_text_new(vm->heap, "x", 1, local) == ZY_VAL_OK);
        call->ip = 1;
        return (ZyValueStep){.action = ZY_AWAIT, .target = context};
    }
    assert(call->ip == 1 && zy_text_view(*local)->bytes[0] == 'x');
    if (signal == ZY_ERROR) {
        return (ZyValueStep){ZY_THROW, NULL, input};
    }
    assert(signal == ZY_VALUE && input.tag == ZY_VALUE_WHOLE);
    return (ZyValueStep){ZY_RETURN, NULL, zy_whole(input.as.whole + 1)};
}

static void test_chain(ZyAsyncStack *vm, bool fail)
{
    ZyEventLoop loop = {0};
    ZyValueTask *tasks = calloc(DEPTH, sizeof(*tasks));
    assert(tasks);
    for (size_t i = 0; i + 1 < DEPTH; ++i) {
        start(vm, &loop, &tasks[i], wait_one, &tasks[i + 1].gc.task);
    }
    start(vm, &loop, &tasks[DEPTH - 1], leaf, fail ? &fail : NULL);
    assert(zy_run(&loop));
    check_empty(&loop);
    for (size_t i = DEPTH - 1; i > 0; --i) {
        assert(tasks[i].gc.task.state == (fail ? ZY_FAILED : ZY_DONE));
        assert(zy_async_detach(&tasks[i]));
    }
    assert(zy_gc_collect(vm->heap, NULL));
    assert(zy_heap_count(vm->heap) == (fail ? 1u : 0u));
    if (fail) {
        assert(tasks[0].gc.task.state == ZY_FAILED);
        const ZyText *error = zy_text_view(tasks[0].value);
        assert(error->length == 5 && !memcmp(error->bytes, "fault", 5));
    } else {
        assert(tasks[0].gc.task.state == ZY_DONE);
        assert(tasks[0].value.tag == ZY_VALUE_WHOLE && tasks[0].value.as.whole == DEPTH);
    }
    assert(zy_async_detach(&tasks[0]));
    free(tasks);
}

typedef struct {
    ZyAsyncStack *vm;
    ZyValueTask *tasks;
    ZyValueTask source;
} Batch;

static ZyStep cancel_waiters(void *context, ZyResult input)
{
    Batch *batch = context;
    ZyHeap *heap = batch->vm->heap;
    assert(input.signal == ZY_START && zy_gc_collect(heap, NULL));
    /* One suspended frame and local per waiter, plus the source frame. */
    assert(zy_heap_count(heap) == 2 * BATCH + 1);
    for (size_t i = 0; i < BATCH; ++i) {
        ZyValueTask *item = &batch->tasks[(i * 37) % BATCH];
        assert(item->gc.task.state == ZY_WAITING);
        assert(zy_cancel(&item->gc.task) && !zy_cancel(&item->gc.task));
        assert(!item->gc.paused && !item->gc.task.waiting_on);
    }
    assert(!batch->source.gc.task.waiters.head && !batch->source.gc.task.waiters.tail);
    assert(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 1);
    return (ZyStep){.action = ZY_RETURN};
}

static void test_cancellation(ZyAsyncStack *vm)
{
    ZyEventLoop loop = {0};
    ZyTask controller = {0};
    Batch batch = {.vm = vm, .tasks = calloc(2 * BATCH, sizeof(ZyValueTask))};
    assert(batch.tasks);
    for (size_t i = 0; i < 2 * BATCH; ++i) {
        start(vm, &loop, &batch.tasks[i], wait_one, &batch.source.gc.task);
    }
    assert(zy_async(&loop, &controller, (ZyCoroutine){cancel_waiters, &batch}));
    start(vm, &loop, &batch.source, leaf, NULL);
    for (size_t i = BATCH; i < 2 * BATCH; ++i) {
        assert(batch.tasks[i].gc.task.state == ZY_READY);
        assert(zy_cancel(&batch.tasks[i].gc.task));
    }
    assert(zy_run(&loop));
    check_empty(&loop);
    assert(controller.state == ZY_DONE && batch.source.gc.task.state == ZY_DONE);
    assert(zy_async_detach(&batch.source));
    for (size_t i = 0; i < 2 * BATCH; ++i) {
        assert(batch.tasks[i].gc.task.state == ZY_CANCELLED);
        assert(zy_async_detach(&batch.tasks[i]));
    }
    free(batch.tasks);
}

int main(void)
{
    test_fifo(1000);
    test_fifo(10000);
    puts("FIFO: 1000 and 10000 tasks, 4 rounds each");
    size_t live = 0;
    ZyHeap *heap = zy_heap_create((ZyAllocator){&live, tracked_alloc, tracked_free});
    assert(heap);
    const size_t baseline = live;
    ZyCallStack calls = {0};
    ZyValue slots[4];
    ZyAsyncStack vm = {heap, &calls, slots, 0, 4};
    for (int i = 0; i < 5; ++i) {
        if (i < 2) {
            test_chain(&vm, i == 1);
        } else {
            test_cancellation(&vm);
        }
        assert(!vm.top && !calls.count);
        assert(zy_gc_collect(heap, NULL) && !zy_heap_count(heap));
        assert(live == baseline);
    }
    zy_heap_destroy(heap);
    assert(!live);
    puts("await: depth 1000, result and error passed");
    puts("cancel: 3 batches of 1000 ready + 1000 waiting, zero live allocations");
    return 0;
}
