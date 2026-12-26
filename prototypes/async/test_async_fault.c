#ifdef NDEBUG
#undef NDEBUG
#endif
#include "async_fault.h"
#include <assert.h>
#include <stdio.h>

static const ZyDiagnosticSpan origin = {7, 11, 12, 2, 4, 2, 5};
static const ZyDiagnosticSpan site = {8, 22, 23, 3, 1, 3, 2};

static ZyValueStep fail(ZyAsyncStack *vm, void *context, ZySignal signal, ZyValue input)
{
    (void)context;
    (void)input;
    assert(signal == ZY_START);
    ZyValue error;
    assert(zy_fault_from_value_status(vm->heap, ZY_VAL_ZERO_DIVIDE, origin,
                                      &error, NULL) == ZY_FAULT_OK);
    return (ZyValueStep){ZY_THROW, NULL, error};
}

static ZyValueStep forward(ZyAsyncStack *vm, void *context, ZySignal signal, ZyValue input)
{
    ZyCallFrame *frame = zy_call_current(vm->calls);
    if (!frame->ip) {
        frame->ip = 1;
        return (ZyValueStep){.action = ZY_AWAIT, .target = context};
    }
    ZyValueStep step;
    assert(zy_async_fault(vm->heap, signal, input, site, &step) == ZY_FAULT_OK);
    return step;
}

static ZyValueStep handle(ZyAsyncStack *vm, void *context, ZySignal signal, ZyValue input)
{
    (void)input;
    ZyCallFrame *frame = zy_call_current(vm->calls);
    if (!frame->ip) {
        frame->ip = 1;
        return (ZyValueStep){.action = ZY_AWAIT, .target = context};
    }
    assert(frame->ip == 9 && signal == ZY_START);
    assert(zy_gc_collect(vm->heap, NULL));
    ZyValue value = vm->stack[vm->top - 1];
    assert(zy_fault_view(value));
    return (ZyValueStep){ZY_RETURN, NULL, value};
}

static void test_delivery(bool cancel)
{
    static const ZyHandler handler = {.start = 0, .end = 1, .target = 9};
    static const ZyFunction fn = {.name = "propagate"};
    static const ZyFunction guarded = {.name = "catch", .handlers = &handler,
                                       .handler_count = 1};
    ZyEventLoop loop = {0};
    ZyValueTask tasks[3] = {0};
    ZyCallStack calls = {0};
    ZyValue stack[4];
    ZyAsyncStack vm = {zy_heap_create(zy_default_allocator()), &calls, stack, 0, 4};
    assert(vm.heap);
    ZyValueExecute steps[] = {handle, forward, fail};
    for (size_t i = 0; i < 3; ++i) {
        vm.stack[vm.top++] = zy_nil();
        assert(zy_call_enter(&calls, i == 0 ? &guarded : &fn, 0, &vm.top) == ZY_CALL_OK);
        ZyTask *target = i < 2 ? &tasks[i + 1].gc.task : NULL;
        assert(zy_async_value(&loop, &tasks[i], &vm, steps[i], target));
    }
    assert(zy_run_batch(&loop, 2));
    if (cancel) {
        assert(zy_cancel(&tasks[2].gc.task));
    }
    assert(zy_run(&loop));
    assert(tasks[0].gc.task.state == ZY_DONE && tasks[1].gc.task.state == ZY_FAILED);
    assert(tasks[0].value.as.object == tasks[1].value.as.object);
    if (!cancel) {
        assert(tasks[1].value.as.object == tasks[2].value.as.object);
    }
    assert(zy_async_detach(&tasks[2]) && zy_async_detach(&tasks[1]));
    assert(zy_gc_collect(vm.heap, NULL) && zy_heap_count(vm.heap) == 1);
    const ZyFault *fault = zy_fault_view(tasks[0].value);
    assert(fault && fault->diagnostic.span.source_id == (cancel ? 8u : 7u));
    assert(fault->diagnostic.span.start_byte == (cancel ? 22u : 11u));
    assert(fault->diagnostic.code == (cancel ? ZY_ERROR_CANCELLED : ZY_ERROR_ZERO_DIVISION));
    assert(zy_async_detach(&tasks[0]));
    assert(zy_gc_collect(vm.heap, NULL) && zy_heap_count(vm.heap) == 0);
    zy_heap_destroy(vm.heap);
}

int main(void)
{
    test_delivery(false);
    test_delivery(true);
    ZyHeap *heap = zy_heap_create(zy_default_allocator());
    ZyValueStep step = {.action = ZY_RETURN};
    assert(zy_async_fault(heap, ZY_START, zy_nil(), site, &step) == ZY_FAULT_BAD_ARGUMENT);
    assert(step.action == ZY_RETURN);
    assert(zy_async_fault(heap, ZY_INVALID_WAIT, zy_nil(), site, &step) == ZY_FAULT_OK);
    assert(zy_fault_view(step.value)->diagnostic.code == ZY_ERROR_TYPE);
    assert(zy_async_fault(heap, ZY_CYCLE, zy_nil(), site, &step) == ZY_FAULT_OK);
    assert(zy_fault_view(step.value)->diagnostic.code == ZY_ERROR_RUNTIME);
    zy_heap_destroy(heap);
    puts("async faults: handler, identity, cancellation, invalid await and cycle passed");
    return 0;
}
