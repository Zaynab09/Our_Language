#ifndef ZY_ASYNC_FAULT_H
#define ZY_ASYNC_FAULT_H

#include "async_frame.h"
#include "zyron/fault.h"

/* Optional bridge for typed callbacks. Awaiting a cancelled dependency can
 * raise a fault without changing the state of the cancelled task itself.
 * On failure keep *out unchanged. On success return the step immediately:
 * the scheduler publishes its value to the task root. */
static inline ZyFaultStatus zy_async_fault(ZyHeap *heap, ZySignal signal,
                                           ZyValue input, ZyDiagnosticSpan span,
                                           ZyValueStep *out)
{
    if (!heap || !out) {
        return ZY_FAULT_BAD_ARGUMENT;
    }
    ZyValue fault = zy_nil();
    ZyFaultStatus status;
    if (signal == ZY_ERROR) {
        status = zy_fault_from_trigger(heap, input, span, &fault);
    } else {
        ZyError error;
        switch (signal) {
        case ZY_CANCEL:
            zy_error_set(&error, ZY_ERROR_CANCELLED, ZY_PHASE_RUNTIME, span,
                         "awaited task cancelled");
            break;
        case ZY_INVALID_WAIT:
            zy_error_set(&error, ZY_ERROR_TYPE, ZY_PHASE_RUNTIME, span,
                         "await requires a compatible task");
            break;
        case ZY_CYCLE:
            zy_error_set(&error, ZY_ERROR_RUNTIME, ZY_PHASE_RUNTIME, span,
                         "cyclic task dependency");
            break;
        default:
            return ZY_FAULT_BAD_ARGUMENT;
        }
        status = zy_fault_new(heap, &error, &fault);
    }
    if (status == ZY_FAULT_OK) {
        *out = (ZyValueStep){ZY_THROW, NULL, fault};
    }
    return status;
}

#endif
