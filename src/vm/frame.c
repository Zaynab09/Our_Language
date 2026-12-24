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

ZyCallFrame *zy_call_current(ZyCallStack *calls)
{
    return calls->count == 0 ? NULL : &calls->frames[calls->count - 1];
}
