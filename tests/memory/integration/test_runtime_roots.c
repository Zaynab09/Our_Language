#include "../test.h"

#include "iterator.h"
#include "runtime_roots.h"
#include "zyron/closure.h"
#include "zyron/suspend.h"

/* Exercise the actual scheduler and suspended frames, including collections
 * at transitions where neither the stack nor the ready queue owns a frame. */
typedef struct {
    ZyHeap *heap;
    ZyGcTask reader;
    ZyGcTask producer;
    ZyGcValueStack stack;
    ZyCallStack calls;
    ZyValue slots[2];
    ZyValue result;
    bool fail;
    bool cancel;
} ZyScenario;

static const ZyHandler zy_reader_handler = {.start = 16, .end = 17, .target = 23};
static const ZyFunction zy_reader_function = {
    .name = "read_result", .handlers = &zy_reader_handler, .handler_count = 1
};

static ZyValue zy_object_value(ZyGcObject *object) {
    ZY_CHECK(object);
    return (ZyValue){.tag = ZY_VALUE_OBJECT, .as.object = object};
}

static ZyGcObject *zy_number_cell(ZyHeap *heap, int64_t number) {
    return zy_cell_new(heap, (ZyValue){.tag = ZY_VALUE_WHOLE, .as.whole = number});
}

static void zy_collect_expect(ZyHeap *heap, size_t reclaimed, size_t live) {
    size_t freed = SIZE_MAX;
    ZY_CHECK(zy_gc_collect(heap, &freed));
    ZY_CHECK(freed == reclaimed && zy_heap_count(heap) == live);
}

static ZyStep zy_read(void *data, ZyResult input) {
    ZyScenario *s = data;
    ZyGcValueStack *stack = &s->stack;
    if (input.signal == ZY_START) {
        ZyValue local = zy_object_value(zy_number_cell(s->heap, 42));
        ZyCapture capture = {.index = 0, .from_local = true};
        stack->values[0] = zy_object_value(zy_closure_new(
            s->heap, &zy_reader_function, &capture, 1, &local, NULL));
        stack->top = 1;
        ZY_CHECK(zy_call_enter(&s->calls, &zy_reader_function, 0, &stack->top)
                 == ZY_CALL_OK);
        zy_call_current(&s->calls)->ip = 17;
        zy_collect_expect(s->heap, 0, 2);
        s->reader.paused = zy_frame_suspend(s->heap, &s->calls,
                                             stack->values, &stack->top);
        ZY_CHECK(s->reader.paused && stack->top == 0);
        stack->values[0] = (ZyValue){.tag = ZY_VALUE_NIL};
        return zy_await(&s->producer.task);
    }

    ZY_CHECK(!s->cancel && input.signal == (s->fail ? ZY_ERROR : ZY_VALUE));
    ZY_CHECK(input.payload == &s->result);
    ZY_CHECK(zy_frame_resume(s->reader.paused, &s->calls,
                             stack->values, &stack->top) == ZY_CALL_OK);
    s->reader.paused = NULL;
    ZY_CHECK(stack->top == 1 && zy_call_current(&s->calls)->ip == 17);
    zy_collect_expect(s->heap, 1, 3); /* Consumed frame only. */
    if (s->fail) {
        /* A restored handler drops the temporary. The inbox still roots
         * the pending error until the handler puts it on the stack. */
        stack->values[stack->top++] = zy_object_value(zy_number_cell(s->heap, 99));
        zy_collect_expect(s->heap, 0, 4);
        ZY_CHECK(zy_call_unwind(&s->calls, 0, &stack->top));
        ZY_CHECK(stack->top == 1 && zy_call_current(&s->calls)->ip == 23);
        zy_collect_expect(s->heap, 1, 3);
        stack->values[stack->top++] = s->result;
    }
    const ZyClosure *closure = zy_gc_data(stack->values[0].as.object);
    const ZyCell *cell = zy_gc_data(closure->cells[0]);
    ZY_CHECK(cell->value.as.whole == 42);
    const ZyCell *response = zy_gc_data(s->result.as.object);
    ZY_CHECK(response->value.as.whole == 73);
    stack->top = zy_call_leave(&s->calls);
    /* A stale operand above top must not keep the closure or cell alive. */
    zy_collect_expect(s->heap, 2, 1);
    return (ZyStep){s->fail ? ZY_THROW : ZY_RETURN, NULL, input.payload};
}

static ZyStep zy_produce(void *data, ZyResult input) {
    ZyScenario *s = data;
    ZY_CHECK(input.signal == ZY_START && s->reader.task.state == ZY_WAITING);
    ZY_CHECK(!zy_gc_task_detach(&s->reader));
    size_t freed = SIZE_MAX;
    ZY_CHECK(zy_gc_safepoint(s->heap, 1, &freed) && freed == 0);
    ZY_CHECK(zy_heap_count(s->heap) == 3); /* Frame -> closure -> cell. */
    if (s->cancel) {
        ZY_CHECK(zy_cancel(&s->reader.task));
        zy_collect_expect(s->heap, 3, 0);
        return (ZyStep){.action = ZY_RETURN};
    }
    s->result = zy_object_value(zy_number_cell(s->heap, 73));
    return (ZyStep){s->fail ? ZY_THROW : ZY_RETURN, NULL, &s->result};
}

static ZyStep zy_check_delivery(void *data, ZyResult input) {
    ZyScenario *s = data;
    ZY_CHECK(input.signal == ZY_START && s->reader.task.state == ZY_READY);
    ZY_CHECK(zy_gc_task_detach(&s->producer));
    /* Only the waiting reader's inbox now owns the result. The backing
     * ZyValue remains stable in the scenario until all callbacks finish. */
    zy_collect_expect(s->heap, 0, 4);
    return (ZyStep){.action = ZY_RETURN};
}

static void zy_test_await(bool fail, bool cancel) {
    ZyTracker tracker = {0};
    ZyScenario s = {.heap = zy_heap_create(zy_test_allocator(&tracker)),
                    .fail = fail, .cancel = cancel};
    ZyEventLoop loop = {0};
    ZyTask observer = {0};
    s.stack.values = s.slots;
    ZY_CHECK(zy_gc_add_source(s.heap, &s.stack, zy_gc_trace_stack));
    ZY_CHECK(zy_gc_task_start(s.heap, &loop, &s.reader, (ZyCoroutine){zy_read, &s},
                              zy_gc_trace_value));
    ZY_CHECK(zy_gc_task_start(s.heap, &loop, &s.producer, (ZyCoroutine){zy_produce, &s},
                              zy_gc_trace_value));
    if (!cancel) {
        ZY_CHECK(zy_async(&loop, &observer, (ZyCoroutine){zy_check_delivery, &s}));
    }
    ZY_CHECK(zy_run(&loop));
    ZY_CHECK(!loop.ready.head && !loop.ready.tail && !s.calls.count && !s.stack.top);
    if (cancel) {
        ZY_CHECK(s.reader.task.state == ZY_CANCELLED);
        ZY_CHECK(zy_gc_task_detach(&s.producer));
    } else {
        ZY_CHECK(s.reader.task.state == (fail ? ZY_FAILED : ZY_DONE));
        ZY_CHECK(s.reader.task.result.payload == &s.result);
        zy_collect_expect(s.heap, 0, 1);
    }
    ZY_CHECK(zy_gc_task_detach(&s.reader));
    ZY_CHECK(!zy_gc_task_detach(&s.reader));
    zy_collect_expect(s.heap, cancel ? 0 : 1, 0);
    ZY_CHECK(zy_gc_remove_root(s.heap, &s.stack));
    zy_heap_destroy(s.heap);
    ZY_CHECK(tracker.live == 0);
}

static ZyStep zy_unmanaged(void *data, ZyResult input) {
    ZY_CHECK(input.signal == ZY_START);
    return (ZyStep){ZY_RETURN, NULL, data};
}

static void zy_test_registration(void) {
    ZyTracker tracker = {0};
    ZyHeap *heap = zy_heap_create(zy_test_allocator(&tracker));
    ZyEventLoop loop = {0};
    ZyGcTask owner = {0};
    int answer = 30;
    ZyCoroutine coroutine = {zy_unmanaged, &answer};
    ZY_CHECK(heap);
    tracker.fail = true;
    ZY_CHECK(!zy_gc_task_start(heap, &loop, &owner, coroutine, NULL));
    ZY_CHECK(!loop.ready.head && !loop.ready.tail && owner.task.state == ZY_NEW);
    tracker.fail = false;
    ZY_CHECK(zy_gc_task_start(heap, &loop, &owner, coroutine, NULL));
    ZY_CHECK(!zy_gc_task_start(heap, &loop, &owner, coroutine, NULL));
    ZY_CHECK(!zy_gc_task_detach(&owner));
    ZY_CHECK(zy_run(&loop) && owner.task.result.payload == &answer);
    zy_collect_expect(heap, 0, 0); /* Raw int payload is never read as ZyValue. */
    ZY_CHECK(zy_gc_task_detach(&owner));
    ZY_CHECK(!zy_gc_task_start(heap, &loop, &owner, coroutine, NULL));
    zy_heap_destroy(heap);
    ZY_CHECK(tracker.live == 0);
}

static ZyIterResult zy_read_item(const void *source, size_t index) {
    if (index != 0) {
        return (ZyIterResult){ZY_ITER_DONE, NULL};
    }
    const ZyValue *value = source;
    return (ZyIterResult){ZY_ITER_OK, zy_gc_data(value->as.object)};
}

static void zy_test_borrowed_iterator(void) {
    ZyTracker tracker = {0};
    ZyHeap *heap = zy_heap_create(zy_test_allocator(&tracker));
    ZyGcObject *source = zy_heap_alloc(heap, sizeof(ZyValue), zy_gc_trace_value, NULL);
    ZY_CHECK(source);
    ZyValue *value = zy_gc_data(source);
    *value = zy_object_value(zy_number_cell(heap, 99));
    ZY_CHECK(zy_gc_retain(heap, source));
    ZyIterator cursor = zy_iter((ZyIterable){value, zy_read_item});
    zy_collect_expect(heap, 0, 2);
    ZyIterResult item = zy_next(&cursor);
    ZY_CHECK(item.status == ZY_ITER_OK);
    zy_collect_expect(heap, 0, 2);
    ZY_CHECK(((const ZyCell *)item.item)->value.as.whole == 99);
    ZY_CHECK(zy_next(&cursor).status == ZY_ITER_DONE);
    ZY_CHECK(zy_gc_release(heap, source));
    zy_collect_expect(heap, 2, 0);
    zy_heap_destroy(heap);
    ZY_CHECK(tracker.live == 0);
}

int main(void) {
    zy_test_await(false, false);
    zy_test_await(true, false);
    zy_test_await(false, true);
    zy_test_registration();
    zy_test_borrowed_iterator();
    puts("GC integration: 5 scenarios passed");
    return EXIT_SUCCESS;
}
