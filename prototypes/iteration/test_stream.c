#include "zyron/generator.h"
#include "memory/gc.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef NDEBUG
#error "Stream tests require active assertions"
#endif

static unsigned runs;
static ZyValue stream;
static const ZyFunction body = {.arity = 1, .local_count = 2};

/* Test execution hook: two emit sites and a return. */
static ZyIterStatus step(ZyGeneratorStack *stack, ZyValue *item)
{
    runs++;
    ZyValue nested = zy_whole(99);
    assert(zy_next(stream, &nested) == ZY_ITER_ERROR && nested.as.whole == 99);
    ZyCallFrame *frame = zy_call_current(stack->calls);
    assert(frame->function == &body);
    ZyValue *locals = &stack->values[frame->base];
    switch (frame->ip++) {
    case 0:
        assert(stack->top == frame->base + 2 && locals[1].tag == ZY_VALUE_NIL);
        stack->values[stack->top++] = locals[0];
        locals[0] = zy_nil();
        locals[1] = zy_whole(17);
        *item = zy_nil();
        return ZY_ITER_OK;
    case 1:
        assert(stack->top == frame->base + 3 && locals[1].as.whole == 17);
        *item = stack->values[--stack->top];
        return ZY_ITER_OK;
    default:
        assert(frame->ip == 3 && stack->top == frame->base + 2);
        return ZY_ITER_DONE;
    }
}

static void prepare(ZyGeneratorStack *stack, ZyValue argument)
{
    stack->values[stack->top++] = zy_nil();
    stack->values[stack->top++] = argument;
}

static void lifecycle(ZyHeap *heap, ZyGeneratorStack *stack)
{
    ZyGcObject *object = zy_heap_alloc(heap, sizeof(ZyObject), NULL, NULL);
    assert(object);
    *(ZyObject *)zy_gc_data(object) = (ZyObject){.kind = ZY_OBJ_CALLABLE};
    prepare(stack, zy_from_object(object));
    assert(zy_stream_create(heap, stack, &body, 1, step, &stream) == ZY_ITER_OK);
    assert(!runs && !stack->top && !stack->calls->count);
    ZyValue iterator, item = zy_whole(99);
    assert(zy_iter(heap, stream, &iterator) == ZY_ITER_OK);
    assert(iterator.as.object == stream.as.object);
    assert(zy_gc_add_root(heap, &iterator.as.object));
    assert(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 3);
    assert(zy_next(iterator, &item) == ZY_ITER_OK && item.tag == ZY_VALUE_NIL);
    assert(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 3);
    /* Resume above a different caller. Only the saved temporary owns object. */
    stack->values[stack->top++] = zy_whole(41);
    static const ZyFunction caller = {0};
    assert(zy_call_enter(stack->calls, &caller, 0, &stack->top) == ZY_CALL_OK);
    assert(zy_next(stream, &item) == ZY_ITER_OK && item.as.object == object);
    assert(zy_object_kind(item) == ZY_OBJ_CALLABLE);
    item = zy_whole(99);
    assert(zy_next(iterator, &item) == ZY_ITER_DONE);
    assert(zy_next(stream, &item) == ZY_ITER_DONE && runs == 3 && item.as.whole == 99);
    assert(stack->calls->count == 1 && zy_call_current(stack->calls)->function == &caller);
    assert(stack->top == 1 && stack->values[0].as.whole == 41);
    stack->top = zy_call_leave(stack->calls);
    assert(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 1);
    assert(zy_gc_remove_root(heap, &iterator.as.object));
}

/* Fail exactly the selected allocation. */
static unsigned countdown;
static void *allocate(void *ctx, size_t bytes)
{
    (void)ctx;
    return countdown && !--countdown ? NULL : malloc(bytes);
}

static void release(void *ctx, void *ptr)
{
    (void)ctx;
    free(ptr);
}

static void failures(ZyHeap *heap, ZyGeneratorStack *stack)
{
    prepare(stack, zy_whole(3));
    stream = zy_whole(99);
    countdown = 2;
    assert(zy_stream_create(heap, stack, &body, 1, step, &stream) == ZY_ITER_ERROR);
    assert(stack->top == 2 && stack->values[1].as.whole == 3 && !stack->calls->count);
    assert(stream.as.whole == 99);
    for (unsigned mode = 0; mode < 3; mode++) {
        if (mode) prepare(stack, zy_whole(3));
        assert(zy_stream_create(heap, stack, &body, 1, step, &stream) == ZY_ITER_OK);
        unsigned before = runs;
        if (mode == 0) countdown = 1; /* allocation at emit */
        if (mode == 1) stack->calls->count = ZY_FRAMES_MAX;
        if (mode == 2) stack->capacity = 2;
        ZyValue item = zy_whole(99);
        assert(zy_next(stream, &item) == ZY_ITER_ERROR);
        assert(stack->calls->count == (mode == 1 ? ZY_FRAMES_MAX : 0));
        stack->calls->count = 0;
        stack->capacity = 16;
        assert(zy_next(stream, &item) == ZY_ITER_ERROR && item.as.whole == 99);
        assert(runs == before + (mode == 0) && stack->top == 0);
    }
}

int main(void)
{
    ZyHeap *heap = zy_heap_create((ZyAllocator){NULL, allocate, release});
    assert(heap);
    ZyCallStack calls = {0};
    ZyValue slots[16];
    ZyGeneratorStack stack = {&calls, slots, 0, 16};
    lifecycle(heap, &stack);
    failures(heap, &stack);
    assert(zy_gc_collect(heap, NULL) && zy_heap_count(heap) == 0);
    zy_heap_destroy(heap);
    puts("OK: stream iterator, lazy entry, relocated resume, GC, reentry and terminal paths");
}
