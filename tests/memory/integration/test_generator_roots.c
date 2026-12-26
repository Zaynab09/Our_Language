#include "../test.h"
#include "generator_roots.h"
#include "zyron/text.h"
#include "zyron/type.h"

#include <string.h>

typedef struct {
    ZyGeneratorStack stack;
    ZyHeap *heap;
    ZyValue cursor;
    bool fail;
    unsigned runs;
} TestExecution;

static void expect_live(ZyHeap *heap, size_t count) {
    ZY_CHECK(zy_gc_collect(heap, NULL));
    ZY_CHECK(zy_heap_count(heap) == count);
}

/* Test execution hook. The runtime owns entry, suspension and resumption. */
static ZyIterStatus step(ZyGeneratorStack *stack, ZyValue *item) {
    TestExecution *test = (TestExecution *)stack;
    ZyCallFrame *call = zy_call_current(stack->calls);
    ++test->runs;
    expect_live(test->heap, 2); /* stream and the local on the active stack */
    ZY_CHECK(stack->top == call->base + 1);
    ZyValue local = stack->values[call->base];
    ZY_CHECK(zy_text_view(local)->length == 5);
    if (call->ip == 0) {
        ZY_CHECK(zy_next(test->cursor, item) == ZY_ITER_ERROR);
        call->ip = 1;
        *item = zy_nil();
        return ZY_ITER_OK;
    }
    if (call->ip == 1 && test->fail) {
        ZyValue *temp = &stack->values[stack->top];
        ZY_CHECK(zy_text_new(test->heap, "temp", 4, temp) == ZY_VAL_OK);
        ++stack->top;
        expect_live(test->heap, 3);
        ZY_CHECK(zy_call_unwind(stack->calls, 0, &stack->top));
        ZY_CHECK(call->ip == 2);
        expect_live(test->heap, 2);
        return ZY_ITER_ERROR;
    }
    if (call->ip == 1) {
        call->ip = 2;
        *item = local;
        return ZY_ITER_OK;
    }
    ZY_CHECK(call->ip == 2);
    return ZY_ITER_DONE;
}

static void test_stream(bool fail, bool abandon) {
    ZyTracker tracker = {0};
    ZyHeap *heap = zy_heap_create(zy_test_allocator(&tracker));
    ZyCallStack calls = {0};
    ZyValue slots[3] = {0};
    TestExecution test = {.heap = heap, .fail = fail,
        .stack = {.calls = &calls, .values = slots, .top = 2, .capacity = 3}};
    ZY_CHECK(heap && zy_gc_add_source(heap, &test.stack, zy_gc_trace_generator_stack));
    ZY_CHECK(zy_text_new(heap, "local", 5, &slots[1]) == ZY_VAL_OK);
    const ZyHandler handler = {.start = 0, .end = 1, .target = 2};
    const ZyFunction function = {.arity = 1, .local_count = 1,
        .handlers = &handler, .handler_count = 1};
    ZyValue stream = zy_nil();
    tracker.fail = true;
    ZY_CHECK(zy_stream_create(heap, &test.stack, &function, 1, step, &stream) == ZY_ITER_ERROR);
    tracker.fail = false;
    ZY_CHECK(zy_stream_create(heap, &test.stack, &function, 1, step, &stream) == ZY_ITER_OK);
    ZY_CHECK(zy_value_type(stream) == ZY_TYPE_STREAM && test.runs == 0);
    ZY_CHECK(zy_iter(heap, stream, &test.cursor) == ZY_ITER_OK);
    ZY_CHECK(test.cursor.as.object == stream.as.object);
    ZY_CHECK(zy_gc_add_root(heap, &test.cursor.as.object));
    expect_live(heap, 3); /* cursor -> saved frame -> local */
    ZyValue item = zy_whole(42);
    ZY_CHECK(zy_next(test.cursor, &item) == ZY_ITER_OK && item.tag == ZY_VALUE_NIL);
    ZY_CHECK(test.stack.top == 0 && calls.count == 0);
    expect_live(heap, 3);
    if (!abandon) {
        if (!fail) {
            ZY_CHECK(zy_next(test.cursor, &item) == ZY_ITER_OK);
            ZY_CHECK(memcmp(zy_text_view(item)->bytes, "local", 5) == 0);
            expect_live(heap, 3);
        }
        item = zy_whole(42);
        ZyIterStatus end = fail ? ZY_ITER_ERROR : ZY_ITER_DONE;
        ZY_CHECK(zy_next(test.cursor, &item) == end);
        expect_live(heap, 1);
        ZY_CHECK(zy_next(test.cursor, &item) == end && item.as.whole == 42);
        ZY_CHECK(test.runs == (fail ? 2u : 3u));
    }
    ZY_CHECK(zy_gc_remove_root(heap, &test.cursor.as.object));
    expect_live(heap, 0);
    ZY_CHECK(zy_gc_remove_root(heap, &test.stack));
    zy_heap_destroy(heap);
    ZY_CHECK(tracker.live == 0);
}

int main(void) {
    test_stream(false, false);
    test_stream(true, false);
    test_stream(false, true);
    puts("GC streams: public iter/next, live and suspended roots, completion, error, abandonment");
    return 0;
}
