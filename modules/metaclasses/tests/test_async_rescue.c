/* Genuine Shohrux scheduler + Behruz frames + Yahyo/Ibrohim runtime. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "zyron/async_rescue.h"
#include "memory/gc.h"
#include "zyron/text.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const ZyDiagnosticSpan await_site = {.source_id=8, .start_byte=12, .end_byte=17};
static const ZyDiagnosticSpan origin = {.source_id=7, .start_byte=2, .end_byte=3};
static const ZyHandler rescue = {.start=0, .end=1, .target=9};
static const ZyHandler cleanup_handlers[] = {{0, 1, 9, 0}, {0, 20, 30, 0}};
static const ZyFunction guarded = {.name="guarded", .handlers=&rescue, .handler_count=1};
static const ZyFunction cleanup = {.name="cleanup", .handlers=cleanup_handlers, .handler_count=2};
static const ZyFunction plain = {.name="plain"};

typedef struct {
    ZyTask *target;
    ZyErrorCode expected;
    bool replace;
    unsigned cleanup_count;
    unsigned rescue_count;
    bool raw_error;
    ZyGcObject *original;
} Context;

static ZyValueStep park(ZyAsyncStack *vm, void *ctx, ZySignal signal, ZyValue input)
{
    (void)vm; (void)ctx; (void)signal; (void)input;
    return (ZyValueStep){.action=ZY_PARK};
}

static ZyValueStep fail(ZyAsyncStack *vm, void *ctx, ZySignal signal, ZyValue input)
{
    (void)ctx; (void)signal; (void)input;
    ZyValue fault;
    assert(zy_fault_from_value_status(vm->heap, ZY_VAL_ZERO_DIVIDE, origin, &fault, NULL) == ZY_FAULT_OK);
    return (ZyValueStep){ZY_THROW, NULL, fault};
}

/* The actual scheduler already dispatches ZY_ERROR to its handler on this
 * revision; raw cancel/invalid wait/cycle arrive here and use our bridge.
 * A future VM can use the bridge for ALL signals before its own dispatch. */
static ZyValueStep run_waiter(ZyAsyncStack *vm, void *ptr, ZySignal signal, ZyValue input)
{
    Context *ctx = ptr;
    ZyCallFrame *frame = zy_call_current(vm->calls);
    if (!frame->ip) {
        frame->ip = 1;
        return (ZyValueStep){.action=ZY_AWAIT, .target=ctx->target};
    }
    ZyValue fault = zy_nil();
    const size_t first = vm->calls->count - 1;
    if (signal != ZY_START) {
        if (signal == ZY_ERROR) ctx->raw_error = true;
        ZyAsyncRescueStatus status = zy_async_rescue(vm, first, signal, input, await_site, &fault, NULL);
        if (status == ZY_ASYNC_RESCUE_UNHANDLED) return (ZyValueStep){ZY_THROW, NULL, fault};
        assert(status == ZY_ASYNC_RESCUE_HANDLED);
    }
    assert(zy_gc_collect(vm->heap, NULL));
    assert(frame->ip == 9);
    fault = vm->stack[vm->top - 1];
    assert(zy_fault_view(fault)->diagnostic.code == ctx->expected);
    if (frame->function == &cleanup) {
        ++ctx->cleanup_count;
        ctx->original = fault.as.object;
        if (ctx->replace) {
            ZyError error;
            zy_error_set(&error, ZY_ERROR_VALUE, ZY_PHASE_RUNTIME, await_site, "ensure failed");
            assert(zy_fault_new(vm->heap, &error, &fault) == ZY_FAULT_OK);
        }
        frame->ip = 10;
        ZyValue untouched = zy_whole(99);
        assert(zy_async_rescue(vm, first, ZY_ERROR, fault, await_site, &untouched, NULL) == ZY_ASYNC_RESCUE_HANDLED);
        assert(untouched.tag == ZY_VALUE_WHOLE && untouched.as.whole == 99);
        assert(frame->ip == 30 && zy_gc_collect(vm->heap, NULL));
        fault = vm->stack[vm->top - 1];
        assert(zy_fault_view(fault)->diagnostic.code == (ctx->replace ? ZY_ERROR_VALUE : ctx->expected));
        if (!ctx->replace) assert(fault.as.object == ctx->original);
    }
    ++ctx->rescue_count;
    return (ZyValueStep){ZY_RETURN, NULL, fault};
}

static void schedule(ZyEventLoop *loop, ZyAsyncStack *vm, ZyValueTask *task,
                     const ZyFunction *fn, ZyValueExecute execute, void *context)
{
    vm->stack[vm->top++] = zy_nil();
    assert(zy_call_enter(vm->calls, fn, 0, &vm->top) == ZY_CALL_OK);
#ifdef ZY_ASYNC_CALLBACK_RESCUE
    task->dispatch_errors_in_callback = true;
#endif
    assert(zy_async_value(loop, task, vm, execute, context));
}

static void delivery(const char *name)
{
    ZyEventLoop loop = {0};
    ZyValueTask tasks[2] = {0};
    ZyCallStack calls = {0};
    ZyValue stack[8] = {0};
    ZyAsyncStack vm = {zy_heap_create(zy_default_allocator()), &calls, stack, 0, 8};
    assert(vm.heap);
    bool failure = strcmp(name, "async_error_identity") == 0;
    bool invalid_wait = strcmp(name, "async_invalid_wait") == 0;
    bool cycle = strcmp(name, "async_cycle") == 0;
    bool unhandled = strcmp(name, "async_unhandled") == 0;
    bool cleanup_case = strcmp(name, "async_ensure_rethrow") == 0 || strcmp(name, "async_ensure_replace") == 0;
    Context ctx = {.target=&tasks[1].gc.task,
                   .expected=failure ? ZY_ERROR_ZERO_DIVISION : invalid_wait ? ZY_ERROR_TYPE :
                             cycle ? ZY_ERROR_RUNTIME : ZY_ERROR_CANCELLED,
                   .replace=strcmp(name, "async_ensure_replace") == 0};
    if (invalid_wait) ctx.target = NULL;
    if (cycle) ctx.target = &tasks[0].gc.task;
    schedule(&loop, &vm, &tasks[0], unhandled ? &plain : cleanup_case ? &cleanup : &guarded, run_waiter, &ctx);
    if (!invalid_wait && !cycle) {
        schedule(&loop, &vm, &tasks[1], &plain, failure ? fail : park, NULL);
        assert(zy_run_batch(&loop, 1));
        if (!failure) assert(zy_cancel(&tasks[1].gc.task));
    }
    assert(zy_run(&loop));
    assert(tasks[0].gc.task.state == (unhandled ? ZY_FAILED : ZY_DONE));
    assert(ctx.rescue_count == (unhandled ? 0u : 1u));
    assert(ctx.cleanup_count == (cleanup_case ? 1u : 0u));
#ifdef ZY_ASYNC_CALLBACK_RESCUE
    if (failure) assert(ctx.raw_error); /* one shared dispatcher, no prior raw unwind */
#endif
    if (!invalid_wait && !cycle) {
        assert(tasks[1].gc.task.state == (failure ? ZY_FAILED : ZY_CANCELLED));
        if (failure) assert(zy_value_identical(tasks[0].value, tasks[1].value));
        assert(zy_async_detach(&tasks[1]));
    }
    assert(zy_gc_collect(vm.heap, NULL) && zy_heap_count(vm.heap) == 1);
    const ZyFault *fault = zy_fault_view(tasks[0].value);
    assert(fault && fault->diagnostic.code == (ctx.replace ? ZY_ERROR_VALUE : ctx.expected));
    assert(fault->diagnostic.span.source_id == (failure ? 7u : 8u));
    assert(zy_async_detach(&tasks[0]));
    assert(zy_gc_collect(vm.heap, NULL) && zy_heap_count(vm.heap) == 0);
    assert(calls.count == 0 && vm.top == 0);
    zy_heap_destroy(vm.heap);
}

#ifdef ZY_ASYNC_CALLBACK_RESCUE
static ZyValueStep fail_internal(ZyAsyncStack *vm, void *ctx, ZySignal signal, ZyValue input)
{
    (void)vm; (void)ctx; (void)signal; (void)input;
    return (ZyValueStep){ZY_THROW, NULL, zy_nil()};
}

static ZyValueStep handle_internal(ZyAsyncStack *vm, void *ptr, ZySignal signal, ZyValue input)
{
    Context *ctx = ptr;
    ZyCallFrame *frame = zy_call_current(vm->calls);
    if (!frame->ip) {
        frame->ip = 1;
        return (ZyValueStep){.action=ZY_AWAIT, .target=ctx->target};
    }
    assert(signal == ZY_ERROR && frame->ip == 1);
    ZyValue out = zy_whole(99);
    ZyError diagnostic;
    assert(zy_async_rescue(vm, vm->calls->count - 1, signal, input, await_site, &out, &diagnostic) == ZY_ASYNC_RESCUE_INTERNAL);
    assert(out.as.whole == 99 && frame->ip == 1 && diagnostic.code == ZY_ERROR_INTERNAL);
    ctx->raw_error = true;
    return (ZyValueStep){ZY_THROW, NULL, zy_nil()};
}

static void scheduler_internal(void)
{
    ZyEventLoop loop = {0}; ZyValueTask tasks[2] = {0};
    ZyCallStack calls = {0}; ZyValue stack[8] = {0};
    ZyAsyncStack vm = {zy_heap_create(zy_default_allocator()), &calls, stack, 0, 8};
    Context ctx = {.target=&tasks[1].gc.task};
    assert(vm.heap);
    schedule(&loop, &vm, &tasks[0], &guarded, handle_internal, &ctx);
    schedule(&loop, &vm, &tasks[1], &plain, fail_internal, NULL);
    assert(zy_run(&loop) && ctx.raw_error);
    assert(tasks[0].gc.task.state == ZY_FAILED && tasks[1].gc.task.state == ZY_FAILED);
    assert(zy_async_detach(&tasks[0]) && zy_async_detach(&tasks[1]));
    assert(zy_gc_collect(vm.heap, NULL) && zy_heap_count(vm.heap) == 0);
    zy_heap_destroy(vm.heap);
}
#endif

static void boundary_and_internal(void)
{
    ZyCallStack calls = {0}; ZyValue stack[8] = {0};
    ZyAsyncStack vm = {zy_heap_create(zy_default_allocator()), &calls, stack, 1, 8};
    assert(vm.heap && zy_call_enter(&calls, &guarded, 0, &vm.top) == ZY_CALL_OK);
    zy_call_current(&calls)->ip = 1;
    ++vm.top;
    assert(zy_call_enter(&calls, &plain, 0, &vm.top) == ZY_CALL_OK);
    zy_call_current(&calls)->ip = 1;
    const size_t top = vm.top;
    ZyError diagnostic;
    ZyValue out = zy_whole(99);
    assert(zy_async_rescue(&vm, 1, ZY_START, zy_nil(), await_site, &out, &diagnostic) == ZY_ASYNC_RESCUE_PASS);
    assert(zy_async_rescue(&vm, 1, ZY_VALUE, zy_whole(42), await_site, &out, NULL) == ZY_ASYNC_RESCUE_PASS);
    assert(zy_async_rescue(&vm, 1, ZY_ERROR, zy_nil(), await_site, &out, NULL) == ZY_ASYNC_RESCUE_INTERNAL);
    assert(zy_async_rescue(&vm, 1, ZY_BAD_STEP, zy_nil(), await_site, &out, NULL) == ZY_ASYNC_RESCUE_INTERNAL);
    ZyValue text;
    assert(zy_text_new(vm.heap, "not a fault", 11, &text) == ZY_VAL_OK);
    assert(zy_async_rescue(&vm, 1, ZY_ERROR, text, await_site, &out, NULL) == ZY_ASYNC_RESCUE_INTERNAL);
    assert(out.as.whole == 99 && calls.count == 2 && vm.top == top);
    assert(zy_async_rescue(&vm, 1, ZY_CANCEL, zy_nil(), await_site, &out, &diagnostic) == ZY_ASYNC_RESCUE_UNHANDLED);
    assert(calls.count == 2 && vm.top == top && diagnostic.code == ZY_ERROR_CANCELLED);
    assert(zy_async_rescue(&vm, 0, ZY_ERROR, out, origin, &out, &diagnostic) == ZY_ASYNC_RESCUE_HANDLED);
    assert(calls.count == 1 && zy_call_current(&calls)->ip == 9 && vm.top == 2);
    assert(zy_value_identical(out, vm.stack[1]) && diagnostic.span.source_id == 8);
    zy_heap_destroy(vm.heap);
#ifdef ZY_ASYNC_CALLBACK_RESCUE
    scheduler_internal();
#endif
}

static void *allocate(void *ctx, size_t size) { return *(bool *)ctx ? NULL : malloc(size); }
static void release(void *ctx, void *ptr) { (void)ctx; free(ptr); }

static void oom_and_depth(void)
{
    bool oom = false;
    ZyHeap *heap = zy_heap_create((ZyAllocator){&oom, allocate, release});
    ZyCallStack calls = {0}; ZyValue stack[2] = {0};
    ZyAsyncStack vm = {heap, &calls, stack, 1, 2};
    assert(heap && zy_call_enter(&calls, &guarded, 0, &vm.top) == ZY_CALL_OK);
    zy_call_current(&calls)->ip = 1;
    ZyValue out = zy_whole(99);
    ZyError error;
    oom = true;
    assert(zy_async_rescue(&vm, 0, ZY_CANCEL, zy_nil(), await_site, &out, &error) == ZY_ASYNC_RESCUE_OOM);
    assert(error.code == ZY_ERROR_CANCELLED && out.as.whole == 99 && vm.top == 1 && calls.frames[0].ip == 1);
    oom = false;
    vm.capacity = 1;
    assert(zy_async_rescue(&vm, 0, ZY_CANCEL, zy_nil(), await_site, &out, &error) == ZY_ASYNC_RESCUE_BAD_ARGUMENT);
    assert(out.as.whole == 99 && vm.top == 1 && calls.frames[0].ip == 1 && zy_heap_count(heap) == 0);
    zy_heap_destroy(heap);
}

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    const char *name = argv[1];
    if (strcmp(name, "async_boundary_internal") == 0) boundary_and_internal();
    else if (strcmp(name, "async_oom_depth") == 0) oom_and_depth();
    else if (strcmp(name, "async_cancel_rescue") == 0 || strcmp(name, "async_error_identity") == 0 ||
             strcmp(name, "async_invalid_wait") == 0 || strcmp(name, "async_cycle") == 0 ||
             strcmp(name, "async_unhandled") == 0 || strcmp(name, "async_ensure_rethrow") == 0 ||
             strcmp(name, "async_ensure_replace") == 0) delivery(name);
    else return 2;
    printf("%s: PASS\n", name);
    return 0;
}
