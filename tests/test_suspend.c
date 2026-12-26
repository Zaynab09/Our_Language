#undef NDEBUG /* keep assert active in Release builds */
#include "memory/gc.h"
#include "zyron/closure.h"
#include "zyron/suspend.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static ZyCallStack calls;
static ZyValue stack[64];
static size_t top;

static const ZyFunction numbers = {"numbers", 1, 2, NULL, 0}; /* limit, x */

static ZyValue whole(int64_t n)
{
    return (ZyValue){.tag = ZY_VALUE_WHOLE, .as.whole = n};
}

static bool is_whole(ZyValue value, int64_t n)
{
    return value.tag == ZY_VALUE_WHOLE && value.as.whole == n;
}

static void reset(void)
{
    calls.count = 0;
    top = 0;
}

/* Calls numbers(limit) and pauses it before its first instruction. */
static ZyGcObject *start(ZyHeap *heap, int64_t limit)
{
    stack[top++] = (ZyValue){.tag = ZY_VALUE_NIL}; /* callee */
    stack[top++] = whole(limit);
    assert(zy_call_enter(&calls, &numbers, 1, &top) == ZY_CALL_OK);
    stack[top - 1] = whole(0);
    ZyGcObject *paused = zy_frame_suspend(heap, &calls, stack, &top);
    assert(paused != NULL);
    return paused;
}

/* until x >= limit: emit x; x += 1. Returns false at the end. */
static bool next(ZyHeap *heap, ZyGcObject **paused, int64_t *item)
{
    assert(zy_frame_resume(*paused, &calls, stack, &top) == ZY_CALL_OK);
    *paused = NULL;
    ZyValue *locals = &stack[zy_call_current(&calls)->base];
    if (locals[1].as.whole >= locals[0].as.whole) {
        top = zy_call_leave(&calls);
        return false;
    }
    *item = locals[1].as.whole++;
    *paused = zy_frame_suspend(heap, &calls, stack, &top);
    assert(*paused != NULL);
    return true;
}

static void test_state_survives_at_another_position(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyGcObject *paused = NULL;
    assert(heap != NULL && zy_gc_add_root(heap, &paused));
    reset();

    ZyGcObject *cell = zy_cell_new(heap, whole(42));
    assert(cell != NULL);
    stack[top++] = whole(-1); /* belongs to the caller */
    stack[top++] = (ZyValue){.tag = ZY_VALUE_NIL};
    stack[top++] = whole(7);
    assert(zy_call_enter(&calls, &numbers, 1, &top) == ZY_CALL_OK);
    stack[top - 1] = (ZyValue){.tag = ZY_VALUE_OBJECT, .as.object = cell};
    stack[top++] = whole(99); /* unfinished expression */
    zy_call_current(&calls)->ip = 5;

    paused = zy_frame_suspend(heap, &calls, stack, &top);
    assert(paused != NULL && top == 1 && calls.count == 0);
    assert(is_whole(stack[0], -1));

    /* The cell is reachable only through the paused frame. */
    size_t freed = 99;
    assert(zy_gc_collect(heap, &freed) && freed == 0);

    for (size_t i = 0; i < 10; i++) {
        stack[i] = whole(1000);
    }
    top = 10;
    assert(zy_frame_resume(paused, &calls, stack, &top) == ZY_CALL_OK);
    const ZyCallFrame *frame = zy_call_current(&calls);
    assert(frame->function == &numbers && frame->ip == 5 && frame->base == 11);
    assert(top == 14 && is_whole(stack[11], 7) && is_whole(stack[13], 99));
    assert(stack[12].as.object == cell);
    assert(is_whole(((ZyCell *)zy_gc_data(cell))->value, 42));
    assert(is_whole(stack[9], 1000));
    zy_heap_destroy(heap);
}

static void test_two_generators_alternate(void)
{
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyGcObject *a = NULL, *b = NULL;
    assert(heap != NULL && zy_gc_add_root(heap, &a) && zy_gc_add_root(heap, &b));
    reset();
    a = start(heap, 3);
    b = start(heap, 2);

    int64_t item = -1;
    assert(next(heap, &a, &item) && item == 0);
    assert(next(heap, &a, &item) && item == 1);
    assert(next(heap, &b, &item) && item == 0);
    assert(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 2);
    assert(next(heap, &a, &item) && item == 2);
    assert(next(heap, &b, &item) && item == 1);
    assert(!next(heap, &a, &item) && !next(heap, &b, &item));
    assert(top == 0 && calls.count == 0);
    assert(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 0);
    zy_heap_destroy(heap);
}

static bool refuse;

static void *allocate(void *context, size_t bytes)
{
    (void)context;
    return refuse ? NULL : malloc(bytes);
}

static void release(void *context, void *ptr)
{
    (void)context;
    free(ptr);
}

static void test_errors_change_nothing(void)
{
    ZyHeap *heap = zy_heap_create((ZyAllocator){NULL, allocate, release});
    assert(heap != NULL);
    reset();
    stack[top++] = (ZyValue){.tag = ZY_VALUE_NIL};
    stack[top++] = whole(3);
    assert(zy_call_enter(&calls, &numbers, 1, &top) == ZY_CALL_OK);
    stack[top - 1] = whole(0);

    refuse = true;
    assert(zy_frame_suspend(heap, &calls, stack, &top) == NULL);
    refuse = false;
    assert(calls.count == 1 && top == 3 && is_whole(stack[1], 3));

    /* Without the check this size wraps around to a small one. */
    size_t huge = SIZE_MAX / sizeof(ZyValue) + 2;
    assert(zy_frame_suspend(heap, &calls, stack, &huge) == NULL);
    assert(calls.count == 1 && huge == SIZE_MAX / sizeof(ZyValue) + 2);

    ZyGcObject *paused = zy_frame_suspend(heap, &calls, stack, &top);
    assert(paused != NULL);
    calls.count = ZY_FRAMES_MAX;
    assert(zy_frame_resume(paused, &calls, stack, &top) == ZY_CALL_TOO_DEEP);
    assert(calls.count == ZY_FRAMES_MAX && top == 0);
    calls.count = 0;
    assert(zy_frame_resume(paused, &calls, stack, &top) == ZY_CALL_OK);
    assert(top == 3 && is_whole(stack[1], 3));
    zy_heap_destroy(heap);
}

int main(void)
{
    test_state_survives_at_another_position();
    test_two_generators_alternate();
    test_errors_change_nothing();
    puts("suspend: 3 tests passed");
    return 0;
}
