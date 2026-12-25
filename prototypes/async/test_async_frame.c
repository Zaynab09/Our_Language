#ifdef NDEBUG
#undef NDEBUG
#endif
#include "async_frame.h"
#include "zyron/conversion.h"
#include "zyron/text.h"
#include <string.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static ZyCallStack calls;
static ZyValue stack[16];
static const ZyFunction fn = {.name = "work", .local_count = 1};
static const int answer = 42;
static const char fault[] = "read failed";
static bool fail_alloc;
static int remaining = -1;

static void *allocate(void *context, size_t bytes)
{
    (void)context;
    if (fail_alloc || remaining == 0) {
        return NULL;
    }
    if (remaining > 0) {
        --remaining;
    }
    return malloc(bytes);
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
        assert(zy_text_new(vm->heap, "123", 3, local) == ZY_VAL_OK);
        call->ip = 7;
        return zy_await(frame->context);
    }
    assert(call->ip == 7 && local->tag == ZY_VALUE_OBJECT);
    collect(vm->heap, 1); /* The active stack is now the only root. */
    assert(zy_text_view(*local)->length == 3);
    assert(memcmp(zy_text_view(*local)->bytes, "123", 3) == 0);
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

static ZyValueStep send_text(ZyAsyncStack *vm, void *context, ZySignal signal,
                             ZyValue input)
{
    assert(signal == ZY_START && input.tag == ZY_VALUE_NIL);
    ZyValue text;
    const char *bytes = context ? "failed" : "42";
    assert(zy_text_new(vm->heap, bytes, strlen(bytes), &text) == ZY_VAL_OK);
    return (ZyValueStep){context ? ZY_THROW : ZY_RETURN, NULL, text};
}

static ZyValueStep receive_text(ZyAsyncStack *vm, void *context, ZySignal signal,
                                ZyValue input)
{
    ZyCallFrame *call = zy_call_current(vm->calls);
    if (call->ip == 0) {
        assert(signal == ZY_START);
        vm->stack[call->base] = zy_real(1.25);
        call->ip = 2;
        return (ZyValueStep){.action = ZY_AWAIT, .target = context};
    }
    assert(call->ip == 2 && vm->stack[call->base].as.real == 1.25);
    if (signal == ZY_INVALID_WAIT) {
        return (ZyValueStep){ZY_RETURN, NULL, zy_logic(false)};
    }
    assert(signal == ZY_VALUE || signal == ZY_ERROR);
    collect(vm->heap, 1);
    assert(zy_is_text(input));
    ZyValue number = zy_nil();
    if (signal == ZY_VALUE) {
        assert(zy_to_whole(input, &number) == ZY_VAL_OK);
        assert(number.tag == ZY_VALUE_WHOLE && number.as.whole == 42);
    } else {
        const ZyText *text = zy_text_view(input);
        assert(text->length == 6 && memcmp(text->bytes, "failed", 6) == 0);
        assert(zy_to_whole(input, &number) == ZY_VAL_BAD_VALUE);
        assert(number.tag == ZY_VALUE_NIL);
    }
    return (ZyValueStep){signal == ZY_ERROR ? ZY_THROW : ZY_RETURN, NULL, input};
}

static ZyStep detach_before_resume(void *context, ZyResult input)
{
    ZyValueTask *source = context;
    ZyHeap *heap = source->gc.heap;
    assert(input.signal == ZY_START);
    assert(zy_async_detach(source));
    collect(heap, 2); /* Only the reader owns the text and its paused frame. */
    return (ZyStep){.action = ZY_RETURN};
}

static void test_value(ZyAsyncStack *vm, bool error)
{
    ZyEventLoop loop = {0};
    ZyValueTask source = {0}, sink = {0};
    ZyTask detach = {0};
    enter(vm);
    assert(zy_async_value(&loop, &sink, vm, receive_text, &source.gc.task));
    enter(vm);
    assert(zy_async_value(&loop, &source, vm, send_text, error ? &sink : NULL));
    assert(!zy_async_detach(&source));
    assert(zy_async(&loop, &detach, (ZyCoroutine){detach_before_resume, &source}));
    assert(zy_run(&loop));
    assert(sink.gc.task.state == (error ? ZY_FAILED : ZY_DONE));
    assert(sink.gc.task.result.payload == &sink.value);
    collect(vm->heap, 1);
    assert(zy_is_text(sink.value));
    assert(zy_async_detach(&sink) && !zy_async_detach(&sink));
    collect(vm->heap, 0);
}

static const ZyHandler handler = {.start = 2, .end = 3, .target = 8};
static const ZyFunction guarded = {
    .name = "guarded", .local_count = 1, .handlers = &handler, .handler_count = 1
};

static ZyValueStep catch_error(ZyAsyncStack *vm, void *context, ZySignal signal,
                               ZyValue input)
{
    ZyCallFrame *call = zy_call_current(vm->calls);
    if (!call->ip) {
        call->ip = 3;
        vm->stack[vm->top++] = zy_whole(100); /* temporary discarded on unwind */
        return (ZyValueStep){.action = ZY_AWAIT, .target = context};
    }
    if (call->function == &fn) {
        assert(call->ip == 3 && signal == ZY_ERROR && zy_is_text(input));
        return (ZyValueStep){ZY_THROW, NULL, input};
    }
    assert(call->ip == 8 && signal == ZY_START && input.tag == ZY_VALUE_NIL);
    assert(vm->top == call->base + 2);
    collect(vm->heap, 1);
    const ZyText *text = zy_text_view(vm->stack[vm->top - 1]);
    assert(text->length == 6 && !memcmp(text->bytes, "failed", 6));
    return (ZyValueStep){ZY_RETURN, NULL, zy_whole(42)};
}

static void test_handler_boundary(ZyAsyncStack *vm, bool handled)
{
    ZyEventLoop loop = {0};
    ZyValueTask source = {0}, sink = {0};
    enter(vm);
    if (handled) {
        zy_call_current(vm->calls)->function = &guarded;
    }
    assert(zy_async_value(&loop, &sink, vm, catch_error, &source.gc.task));
    enter(vm);
    assert(zy_async_value(&loop, &source, vm, send_text, &sink));

    /* An unrelated caller has a matching handler in both scenarios. */
    enter(vm);
    calls.frames[0].function = &guarded;
    calls.frames[0].ip = 3;
    assert(zy_run(&loop));
    assert(calls.count == 1 && calls.frames[0].ip == 3 && vm->top == 2);
    vm->top = zy_call_leave(&calls);
    assert(source.gc.task.state == ZY_FAILED);
    if (handled) {
        assert(sink.gc.task.state == ZY_DONE && sink.value.tag == ZY_VALUE_WHOLE);
        assert(sink.value.as.whole == 42);
    } else {
        assert(sink.gc.task.state == ZY_FAILED && zy_is_text(sink.value));
    }
    assert(zy_async_detach(&source) && zy_async_detach(&sink));
    collect(vm->heap, 0);
}

static ZyValueStep await_twice(ZyAsyncStack *vm, void *context, ZySignal signal,
                               ZyValue input)
{
    ZyValueTask *sources = context;
    ZyCallFrame *call = zy_call_current(vm->calls);
    if (call->ip == 0) {
        assert(signal == ZY_START);
        call->ip = 1;
        return (ZyValueStep){.action = ZY_AWAIT, .target = &sources[0].gc.task};
    }
    assert(signal == ZY_VALUE && zy_is_text(input));
    if (call->ip == 1) {
        call->ip = 2;
        return (ZyValueStep){.action = ZY_AWAIT, .target = &sources[1].gc.task};
    }
    assert(call->ip == 2);
    return (ZyValueStep){ZY_RETURN, NULL, input};
}

static void test_consumed_value(ZyAsyncStack *vm, bool cancel)
{
    ZyEventLoop loop = {0};
    ZyValueTask sources[2] = {0}, reader_task = {0};
    enter(vm);
    assert(zy_async_value(&loop, &reader_task, vm, await_twice, sources));
    enter(vm);
    assert(zy_async_value(&loop, &sources[0], vm, send_text, NULL));
    assert(zy_run_batch(&loop, 2));
    ZyTask *task = &reader_task.gc.task;
    assert(task->state == ZY_READY && zy_is_text(reader_task.value));
    assert(zy_async_detach(&sources[0]));
    collect(vm->heap, 2);
    if (cancel) {
        assert(zy_cancel(task));
        collect(vm->heap, 0);
        assert(task->state == ZY_CANCELLED && !task->result.payload);
        assert(reader_task.value.tag == ZY_VALUE_NIL);
    } else {
        enter(vm);
        assert(zy_async_value(&loop, &sources[1], vm, send_text, NULL));
        assert(zy_run_batch(&loop, 1));
        assert(task->state == ZY_WAITING);
        /* Only the two saved frames may survive this collection. */
        collect(vm->heap, 2);
        assert(!task->result.payload && reader_task.value.tag == ZY_VALUE_NIL);
        assert(zy_run(&loop) && task->state == ZY_DONE);
        assert(zy_async_detach(&sources[1]));
        collect(vm->heap, 1);
        assert(zy_is_text(reader_task.value));
    }
    assert(zy_async_detach(&reader_task));
    collect(vm->heap, 0);
}

static void test_value_edges(ZyAsyncStack *vm)
{
    ZyEventLoop loop = {0};
    ZyValueTask cancelled = {0}, sink = {0}, failed = {0};
    ZyTask raw = {0};
    ZyAsyncFrame raw_frame = {0};
    enter(vm);
    remaining = 2; /* register active stack, suspend, then fail the task root */
    assert(!zy_async_value(&loop, &cancelled, vm, send_text, NULL));
    remaining = -1;
    assert(!loop.ready.head && calls.count == 1 && vm->top == 2);
    assert(!cancelled.frame.vm && !cancelled.gc.heap);
    collect(vm->heap, 0);
    assert(zy_async_value(&loop, &cancelled, vm, send_text, NULL));
    assert(zy_cancel(&cancelled.gc.task));
    assert(!cancelled.gc.paused && zy_async_detach(&cancelled));
    collect(vm->heap, 0);

    enter(vm);
    assert(zy_async_value(&loop, &sink, vm, receive_text, &raw));
    enter(vm);
    assert(zy_async_frame(&loop, &raw, &raw_frame, vm, fail_pause, NULL));
    assert(zy_run(&loop));
    fail_alloc = false;
    assert(sink.value.tag == ZY_VALUE_LOGIC && !sink.value.as.logic);
    assert(zy_async_detach(&sink));
    collect(vm->heap, 0);

    enter(vm);
    assert(zy_async_value(&loop, &failed, vm, send_text, NULL));
    vm->capacity = 1;
    assert(zy_run(&loop));
    vm->capacity = 16;
    assert(failed.gc.task.state == ZY_FAILED && failed.failure);
    assert(failed.value.tag == ZY_VALUE_NIL);
    collect(vm->heap, 0);
    assert(zy_async_detach(&failed));
}

int main(void)
{
    ZyHeap *heap = zy_heap_create((ZyAllocator){NULL, allocate, release});
    assert(heap);
    ZyAsyncStack vm = {heap, &calls, stack, 0, 16};
    test_await(&vm, false);
    test_await(&vm, true);
    test_cancel(&vm);
    test_value(&vm, false);
    test_value(&vm, true);
    test_handler_boundary(&vm, true);
    test_handler_boundary(&vm, false);
    test_consumed_value(&vm, true);
    test_consumed_value(&vm, false);
    test_value_edges(&vm);
    test_failures(&vm);
    zy_heap_destroy(heap);
    puts("async + frames + values + GC: 11 test groups passed");
    return 0;
}
