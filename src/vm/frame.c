#include "zyron/frame.h"

#include <assert.h>

ZyCallStatus zy_call_enter(ZyCallStack *calls, const ZyFunction *function,
                           size_t argc, size_t *stack_top)
{
    assert(function->local_count >= function->arity);
    assert(*stack_top > argc); /* callee and arguments are on the stack */

    if (argc != function->arity) {
        return ZY_CALL_BAD_ARGC;
    }
    if (calls->count == ZY_FRAMES_MAX) {
        return ZY_CALL_TOO_DEEP;
    }

    size_t base = *stack_top - argc;
    calls->frames[calls->count++] =
        (ZyCallFrame){.function = function, .ip = 0, .base = base};
    *stack_top = base + function->local_count;
    return ZY_CALL_OK;
}

size_t zy_call_leave(ZyCallStack *calls)
{
    assert(calls->count > 0);
    return calls->frames[--calls->count].base - 1;
}

bool zy_call_unwind(ZyCallStack *calls, size_t first, size_t *stack_top)
{
    for (size_t i = calls->count; i > first; i--) {
        ZyCallFrame *frame = &calls->frames[i - 1];
        const ZyFunction *function = frame->function;
        for (size_t h = 0; h < function->handler_count; h++) {
            const ZyHandler *handler = &function->handlers[h];
            /* ip is already past the instruction that failed */
            if (frame->ip > handler->start && frame->ip <= handler->end) {
                calls->count = i;
                frame->ip = handler->target;
                *stack_top = frame->base + function->local_count + handler->depth;
                return true;
            }
        }
    }
    return false;
}

ZyCallFrame *zy_call_current(ZyCallStack *calls)
{
    return calls->count == 0 ? NULL : &calls->frames[calls->count - 1];
}
