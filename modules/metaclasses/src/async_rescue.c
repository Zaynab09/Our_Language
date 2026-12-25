#include "zyron/async_rescue.h"

static ZyAsyncRescueStatus invalid(ZyError *error, ZyDiagnosticSpan span,
                                   const char *message)
{
    zy_error_set(error, ZY_ERROR_INTERNAL, ZY_PHASE_RUNTIME, span, message);
    return ZY_ASYNC_RESCUE_BAD_ARGUMENT;
}

/* Preflight the same inner-first search used by zy_call_unwind so a bad
 * handler depth cannot partially modify the VM state or write out of bounds. */
static bool valid_handlers(const ZyAsyncStack *vm, size_t first)
{
    for (size_t i = vm->calls->count; i > first; --i) {
        const ZyCallFrame *frame = &vm->calls->frames[i - 1];
        const ZyFunction *fn = frame->function;
        size_t limit = vm->top;
        if (i < vm->calls->count) {
            size_t next_base = vm->calls->frames[i].base;
            if (!next_base || next_base > vm->top) return false;
            limit = next_base - 1; /* caller's live slots before callee */
        }
        if (!fn || !frame->base || frame->base > limit ||
            fn->local_count > limit - frame->base ||
            (fn->handler_count && !fn->handlers)) return false;
        for (size_t j = 0; j < fn->handler_count; ++j) {
            const ZyHandler *handler = &fn->handlers[j];
            if (handler->start >= handler->end) return false;
            if (frame->ip > handler->start && frame->ip <= handler->end) {
                size_t locals_end = frame->base + fn->local_count;
                if (handler->depth > limit - locals_end) return false;
                return locals_end + handler->depth < vm->capacity;
            }
        }
    }
    return true;
}

ZyAsyncRescueStatus zy_async_rescue(ZyAsyncStack *vm, size_t first,
                                    ZySignal signal, ZyValue input,
                                    ZyDiagnosticSpan span, ZyValue *out,
                                    ZyError *diagnostic)
{
    ZyError local;
    ZyError *error = diagnostic ? diagnostic : &local;
    zy_error_clear(error);
    if (!vm || !vm->heap || !vm->calls || !vm->stack || !out ||
        vm->top > vm->capacity || vm->calls->count > ZY_FRAMES_MAX ||
        first > vm->calls->count) {
        return invalid(error, span, "invalid async rescue context");
    }
    if (signal == ZY_START || signal == ZY_VALUE) return ZY_ASYNC_RESCUE_PASS;
    if (signal != ZY_ERROR && signal != ZY_CANCEL && signal != ZY_INVALID_WAIT && signal != ZY_CYCLE) {
        zy_error_set(error, ZY_ERROR_INTERNAL, ZY_PHASE_RUNTIME, span, "internal async scheduler failure");
        return ZY_ASYNC_RESCUE_INTERNAL;
    }
    if (!valid_handlers(vm, first)) return invalid(error, span, "invalid async handler stack depth");

    ZyValue fault = zy_nil();
    ZyFaultStatus status;
    if (signal == ZY_ERROR) {
        /* Only an actual language fault may be delivered via ZY_ERROR.
         * Nil is used by the typed scheduler for adapter failures. Text
         * must be converted at trigger, with its original source span. */
        if (input.tag != ZY_VALUE_OBJECT || !input.as.object ||
            !zy_gc_retain(vm->heap, input.as.object)) {
            zy_error_set(error, ZY_ERROR_INTERNAL, ZY_PHASE_RUNTIME, span, "async error is not a live fault");
            return ZY_ASYNC_RESCUE_INTERNAL;
        }
        const ZyFault *view = zy_fault_view(input);
        if (!view || !zy_error_fault_name(view->diagnostic.code)) {
            (void)zy_gc_release(vm->heap, input.as.object);
            zy_error_set(error, ZY_ERROR_INTERNAL, ZY_PHASE_RUNTIME, span, "async error is not a language fault");
            return ZY_ASYNC_RESCUE_INTERNAL;
        }
        *error = view->diagnostic;
        fault = input;
        /* Neither release nor unwinding collects; the caller publishes it
         * before the next GC safe point. */
        (void)zy_gc_release(vm->heap, input.as.object);
        status = ZY_FAULT_OK;
    } else {
        switch (signal) {
            case ZY_CANCEL:
                zy_error_set(error, ZY_ERROR_CANCELLED, ZY_PHASE_RUNTIME, span, "awaited task cancelled");
                break;
            case ZY_INVALID_WAIT:
                zy_error_set(error, ZY_ERROR_TYPE, ZY_PHASE_RUNTIME, span, "await requires a compatible task");
                break;
            default:
                zy_error_set(error, ZY_ERROR_RUNTIME, ZY_PHASE_RUNTIME, span, "cyclic task dependency");
                break;
        }
        status = zy_fault_new(vm->heap, error, &fault);
    }
    if (status == ZY_FAULT_OOM) return ZY_ASYNC_RESCUE_OOM;
    if (status != ZY_FAULT_OK) return ZY_ASYNC_RESCUE_INTERNAL;
    if (!zy_call_unwind(vm->calls, first, &vm->top)) {
        *out = fault;
        return ZY_ASYNC_RESCUE_UNHANDLED;
    }
    vm->stack[vm->top++] = fault;
    return ZY_ASYNC_RESCUE_HANDLED;
}
