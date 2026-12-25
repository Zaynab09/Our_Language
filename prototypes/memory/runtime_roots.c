#include "runtime_roots.h"

void zy_gc_trace_value(const void *source, ZyVisit visit, void *context) {
    const ZyValue *value = source;
    if (value->tag == ZY_VALUE_OBJECT) {
        visit(value->as.object, context);
    }
}

void zy_gc_trace_stack(const void *source, ZyVisit visit, void *context) {
    const ZyGcValueStack *stack = source;
    for (size_t i = 0; i < stack->top; i++) {
        zy_gc_trace_value(&stack->values[i], visit, context);
    }
}

static bool zy_task_terminal(ZyTaskState state) {
    return state == ZY_DONE || state == ZY_FAILED || state == ZY_CANCELLED;
}

static void zy_trace_task(const void *source, ZyVisit visit, void *context) {
    const ZyGcTask *owner = source;
    const ZyTask *task = &owner->task;
    /* A waiting task is absent from the ready queue. A cancelled task
     * will never resume, so its frame must no longer keep objects alive. */
    if (!zy_task_terminal(task->state)) {
        visit(owner->paused, context);
    }
    const ZyResult *result = &task->result;
    if (owner->trace_payload && result->payload &&
        (result->signal == ZY_VALUE || result->signal == ZY_ERROR)) {
        owner->trace_payload(result->payload, visit, context);
    }
}

bool zy_gc_task_start(ZyHeap *heap, ZyEventLoop *loop, ZyGcTask *owner,
                      ZyCoroutine coroutine, ZyTrace trace_payload) {
    if (!heap || !loop || !owner || owner->heap || owner->task.state != ZY_NEW ||
        !coroutine.resume) {
        return false;
    }
    /* Root registration can fail. Do it before the task becomes runnable. */
    if (!zy_gc_add_source(heap, owner, zy_trace_task)) {
        return false;
    }
    if (!zy_async(loop, &owner->task, coroutine)) {
        zy_gc_remove_root(heap, owner);
        return false;
    }
    owner->heap = heap;
    owner->trace_payload = trace_payload;
    return true;
}

bool zy_gc_task_detach(ZyGcTask *owner) {
    if (!owner || !owner->heap || !zy_task_terminal(owner->task.state) ||
        !zy_gc_remove_root(owner->heap, owner)) {
        return false;
    }
    owner->heap = NULL;
    owner->paused = NULL;
    owner->trace_payload = NULL;
    return true;
}
