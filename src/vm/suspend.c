#include "zyron/suspend.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

static void trace_suspended(const void *data, ZyVisit visit, void *context)
{
    const ZySuspendedFrame *suspended = data;
    for (size_t i = 0; i < suspended->value_count; i++) {
        if (suspended->values[i].tag == ZY_VALUE_OBJECT) {
            visit(suspended->values[i].as.object, context);
        }
    }
}

ZyGcObject *zy_frame_suspend(ZyHeap *heap, ZyCallStack *calls,
                             const ZyValue *stack, size_t *stack_top)
{
    const ZyCallFrame *frame = zy_call_current(calls);
    assert(frame != NULL && *stack_top >= frame->base);

    size_t start = frame->base - 1; /* the callee slot moves too */
    size_t count = *stack_top - start;
    if (count > (SIZE_MAX - sizeof(ZySuspendedFrame)) / sizeof(ZyValue)) {
        return NULL;
    }
    ZyGcObject *object =
        zy_heap_alloc(heap, sizeof(ZySuspendedFrame) + count * sizeof(ZyValue),
                      trace_suspended, NULL);
    if (object == NULL) {
        return NULL;
    }

    ZySuspendedFrame *suspended = zy_gc_data(object);
    suspended->function = frame->function;
    suspended->ip = frame->ip;
    suspended->value_count = count;
    memcpy(suspended->values, &stack[start], count * sizeof(ZyValue));

    *stack_top = zy_call_leave(calls);
    return object;
}

ZyCallStatus zy_frame_resume(ZyGcObject *suspended, ZyCallStack *calls,
                             ZyValue *stack, size_t *stack_top)
{
    ZySuspendedFrame *saved = zy_gc_data(suspended);
    assert(saved->value_count > 0); /* not resumed before */
    if (calls->count == ZY_FRAMES_MAX) {
        return ZY_CALL_TOO_DEEP;
    }

    memcpy(&stack[*stack_top], saved->values,
           saved->value_count * sizeof(ZyValue));
    calls->frames[calls->count++] = (ZyCallFrame){
        .function = saved->function, .ip = saved->ip, .base = *stack_top + 1};
    *stack_top += saved->value_count;
    saved->value_count = 0;
    return ZY_CALL_OK;
}
