#ifdef NDEBUG
#undef NDEBUG
#endif
#include "async_frame.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static ZyCallStack calls;
static ZyValue stack[16];
static const ZyFunction fn = {"work", 0, 1};
static const int answer = 42;
static const char fault[] = "read failed";
static bool fail_alloc;

static void *allocate(void *context, size_t bytes)
{
    (void)context;
    return fail_alloc ? NULL : malloc(bytes);
}

static void release(void *context, void *ptr)
{
    (void)context;
    free(ptr);
}

static void enter(ZyAsyncStack *vm)
{
    vm->stack[vm->top++] = (ZyValue){0};
    assert(zy_call_enter(vm->calls, &fn, 0, &vm->top) == ZY_CALL_OK);
    vm->stack[vm->top - 1] = (ZyValue){0};
}

static void collect(ZyHeap *heap, size_t expected)
{
    assert(zy_gc_collect(heap, NULL));
    assert(zy_heap_count(heap) == expected);
}

static ZyStep reader(ZyAsyncFrame *frame, ZyResult input)
{
    ZyAsyncStack *vm = frame->vm;
    ZyCallFrame *call = zy_call_current(vm->calls);
    ZyValue *local = &vm->stack[call->base];
    if (call->ip == 0) {
        assert(input.signal == ZY_START);
        local->tag = ZY_VALUE_OBJECT;
        local->as.object = zy_heap_alloc(vm->heap, sizeof(int), NULL, NULL);
        assert(local->as.object);
        *(int *)zy_gc_data(local->as.object) = 123;
        call->ip = 7;
        return zy_await(frame->context);
    }
    assert(call->ip == 7 && local->tag == ZY_VALUE_OBJECT);
    collect(vm->heap, 1); /* The active stack is now the only root. */
    assert(*(int *)zy_gc_data(local->as.object) == 123);
    assert(input.signal == ZY_VALUE || input.signal == ZY_ERROR);
    return (ZyStep){input.signal == ZY_VALUE ? ZY_RETURN : ZY_THROW,
                    NULL, input.payload};
}

static ZyStep producer(ZyAsyncFrame *frame, ZyResult input)
{
    assert(input.signal == ZY_START);
    ZyCallFrame *call = zy_call_current(frame->vm->calls);
    collect(frame->vm->heap, 2); /* Waiting reader + its local object. */
    if (call->ip == 0) {
        call->ip = 1;
        return (ZyStep){.action = ZY_YIELD};
    }
    assert(call->ip == 1);
    if (frame->context) {
        return (ZyStep){ZY_THROW, NULL, fault};
    }
    return (ZyStep){ZY_RETURN, NULL, &answer};
}

static void test_await(ZyAsyncStack *vm, bool error)
{
    ZyEventLoop loop = {0};
    ZyTask a = {0}, b = {0};
    ZyAsyncFrame x = {0}, y = {0};
    enter(vm);
    assert(zy_async_frame(&loop, &a, &x, vm, reader, &b));
    enter(vm);
    assert(zy_async_frame(&loop, &b, &y, vm, producer, error ? &a : NULL));
    collect(vm->heap, 2);
    /* Resume at a different base without damaging an unrelated caller. */
    enter(vm);
    stack[1] = (ZyValue){.tag = ZY_VALUE_WHOLE, .as.whole = 99};
    assert(zy_run(&loop));
    assert(vm->top == 2 && calls.count == 1 && stack[1].as.whole == 99);
    vm->top = zy_call_leave(&calls);
    assert(a.state == (error ? ZY_FAILED : ZY_DONE) && b.state == a.state);
    assert(a.result.payload == (error ? (const void *)fault : (const void *)&answer));
    assert(!x.vm && !y.vm);
    collect(vm->heap, 0);
}

static ZyStep cancel_reader(void *context, ZyResult input)
{
    ZyTask *task = context;
    assert(input.signal == ZY_START && task->state == ZY_WAITING);
    assert(zy_cancel(task));
    return (ZyStep){.action = ZY_RETURN};
}

static void test_cancel(ZyAsyncStack *vm)
{
    ZyEventLoop loop = {0};
    ZyTask a = {0}, b = {0}, c = {0};
    ZyAsyncFrame x = {0};
    enter(vm);
    assert(zy_async_frame(&loop, &a, &x, vm, reader, &b));
    assert(zy_cancel(&a) && !x.vm);
    collect(vm->heap, 0);
    enter(vm);
    assert(zy_async_frame(&loop, &c, &x, vm, reader, &b));
    assert(zy_async(&loop, &b, (ZyCoroutine){cancel_reader, &c}));
    assert(zy_run(&loop));
    assert(c.state == ZY_CANCELLED && !x.vm);
    assert(!zy_gc_remove_root(vm->heap, &x));
    collect(vm->heap, 0);
}

static ZyStep fail_pause(ZyAsyncFrame *frame, ZyResult input)
{
    (void)frame;
    assert(input.signal == ZY_START);
    fail_alloc = true;
    return (ZyStep){.action = ZY_YIELD};
}

static void test_failures(ZyAsyncStack *vm)
{
    ZyEventLoop loop = {0};
    ZyTask a = {0}, b = {0};
    ZyAsyncFrame x = {0};
    assert(!zy_async_frame(&loop, &a, &x, vm, fail_pause, NULL));
    enter(vm);
    fail_alloc = true;
    assert(!zy_async_frame(&loop, &a, &x, vm, fail_pause, NULL));
    assert(!x.vm && a.state == ZY_NEW && calls.count == 1 && vm->top == 2);
    fail_alloc = false;
    assert(zy_async_frame(&loop, &a, &x, vm, fail_pause, NULL));
    assert(zy_run(&loop));
    fail_alloc = false;
    assert(a.state == ZY_FAILED && !x.vm && !calls.count && !vm->top);
    collect(vm->heap, 0);
    enter(vm);
    assert(zy_async_frame(&loop, &b, &x, vm, fail_pause, NULL));
    vm->capacity = 1;
    assert(zy_run(&loop));
    assert(b.state == ZY_FAILED && !x.vm && !calls.count && !vm->top);
    collect(vm->heap, 0);
}

int main(void)
{
    ZyHeap *heap = zy_heap_create((ZyAllocator){NULL, allocate, release});
    assert(heap);
    ZyAsyncStack vm = {heap, &calls, stack, 0, 16};
    test_await(&vm, false);
    test_await(&vm, true);
    test_cancel(&vm);
    test_failures(&vm);
    zy_heap_destroy(heap);
    puts("async + frames + GC: 4 test groups passed");
    return 0;
}
