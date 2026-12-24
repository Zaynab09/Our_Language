#include "../test.h"
#include "generator_roots.h"
#include "runtime_roots.h"
#include "zyron/suspend.h"
#include "zyron/text.h"
#include "zyron/type.h"

#include <string.h>

typedef struct {
    ZyHeap *heap;
    ZyCallStack calls;
    ZyGcValueStack stack;
    ZyGcObject *stream;
    bool fail;
} ZyTestVm;

typedef struct {
    ZyTestVm *vm;
    ZyGcObject *paused;
    ZyValue emitted;
} ZyContinuation;

static void zy_trace_continuation(const void *data, ZyVisit visit, void *context) {
    const ZyContinuation *frame = data;
    visit(frame->paused, context);
    zy_gc_trace_value(&frame->emitted, visit, context);
}

static void zy_expect_live(ZyHeap *heap, size_t count) {
    ZY_CHECK(zy_gc_collect(heap, NULL));
    ZY_CHECK(zy_heap_count(heap) == count);
}

static ZyIterResult zy_step(void *data) {
    ZyContinuation *frame = data;
    ZyTestVm *vm = frame->vm;
    ZyGcValueStack *stack = &vm->stack;
    ZY_CHECK(zy_frame_resume(frame->paused, &vm->calls, stack->values, &stack->top)
             == ZY_CALL_OK);
    frame->paused = NULL;
    frame->emitted = zy_nil();
    /* During execution only the active stack retains the local text. */
    zy_expect_live(vm->heap, 3);
    ZY_CHECK(stack->top == 2 && zy_text_view(stack->values[1])->length == 5);
    ZyCallFrame *call = zy_call_current(&vm->calls);
    if (call->ip == 0) {
        ZY_CHECK(zy_gc_generator_next(vm->stream).status == ZY_ITER_ERROR);
        call->ip = 1;
        ZY_CHECK(zy_text_new(vm->heap, "item", 4, &frame->emitted) == ZY_VAL_OK);
        frame->paused = zy_frame_suspend(vm->heap, &vm->calls, stack->values, &stack->top);
        ZY_CHECK(frame->paused && stack->top == 0);
        return zy_generator_emit(&frame->emitted);
    }
    ZY_CHECK(call->ip == 1);
    if (vm->fail) {
        /* Unwinding after emit keeps the local but discards the temporary. */
        ZY_CHECK(zy_text_new(vm->heap, "temp", 4, &stack->values[stack->top]) == ZY_VAL_OK);
        ++stack->top;
        zy_expect_live(vm->heap, 4);
        ZY_CHECK(zy_call_unwind(&vm->calls, 0, &stack->top));
        ZY_CHECK(call->ip == 2 && stack->top == 2);
        zy_expect_live(vm->heap, 3);
        ZY_CHECK(zy_text_view(stack->values[1])->length == 5);
    }
    stack->top = zy_call_leave(&vm->calls);
    return (ZyIterResult){vm->fail ? ZY_ITER_ERROR : ZY_ITER_DONE, NULL};
}

static void zy_test_stream(bool fail, bool abandon) {
    ZyTracker tracker = {0};
    ZyValue slots[3] = {zy_nil(), zy_nil(), zy_nil()};
    ZyTestVm vm = {.heap = zy_heap_create(zy_test_allocator(&tracker)),
                   .stack = {slots, 2}, .fail = fail};
    ZY_CHECK(vm.heap && zy_gc_add_source(vm.heap, &vm.stack, zy_gc_trace_stack));
    const ZyHandler handler = {.start = 0, .end = 1, .target = 2};
    const ZyFunction function = {
        .name = "numbers", .arity = 1, .local_count = 1,
        .handlers = &handler, .handler_count = 1
    };
    ZY_CHECK(zy_text_new(vm.heap, "local", 5, &slots[1]) == ZY_VAL_OK);
    ZY_CHECK(zy_call_enter(&vm.calls, &function, 1, &vm.stack.top) == ZY_CALL_OK);
    ZyGcObject *frame = zy_heap_alloc(vm.heap, sizeof(ZyContinuation),
                                      zy_trace_continuation, NULL);
    ZY_CHECK(frame);
    ZyContinuation *data = zy_gc_data(frame);
    *data = (ZyContinuation){.vm = &vm,
        .paused = zy_frame_suspend(vm.heap, &vm.calls, slots, &vm.stack.top)};
    ZY_CHECK(data->paused && !vm.stack.top);
    tracker.fail = true;
    ZY_CHECK(!zy_gc_generator_new(vm.heap, zy_step, frame));
    tracker.fail = false;
    ZY_CHECK(!zy_gc_generator_new(vm.heap, NULL, frame));
    vm.stream = zy_gc_generator_new(vm.heap, zy_step, frame);
    ZY_CHECK(vm.stream && zy_gc_add_root(vm.heap, &vm.stream));
    ZY_CHECK(zy_value_type(zy_from_object(vm.stream)) == ZY_TYPE_STREAM);
    zy_expect_live(vm.heap, 4); /* stream, continuation, saved call, local */
    ZyIterResult result = zy_gc_generator_next(vm.stream);
    ZY_CHECK(result.status == ZY_ITER_OK && result.item);
    zy_expect_live(vm.heap, 5); /* also the emitted text */
    const ZyText *item = zy_text_view(*(const ZyValue *)result.item);
    ZY_CHECK(item->length == 4 && memcmp(item->bytes, "item", 4) == 0);
    if (!abandon) {
        ZyIterStatus end = fail ? ZY_ITER_ERROR : ZY_ITER_DONE;
        ZY_CHECK(zy_gc_generator_next(vm.stream).status == end);
        zy_expect_live(vm.heap, 1); /* a rooted closed stream releases its frame */
        ZY_CHECK(zy_gc_generator_next(vm.stream).status == end);
    }
    ZY_CHECK(zy_gc_remove_root(vm.heap, &vm.stream));
    zy_expect_live(vm.heap, 0);
    ZY_CHECK(zy_gc_remove_root(vm.heap, &vm.stack));
    zy_heap_destroy(vm.heap);
    ZY_CHECK(tracker.live == 0);
}

int main(void) {
    zy_test_stream(false, false);
    zy_test_stream(true, false);
    zy_test_stream(false, true);
    puts("GC generators: completion, error and abandoned suspension passed");
    return 0;
}
