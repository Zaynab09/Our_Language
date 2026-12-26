#ifndef ZYRON_ASYNC_RESCUE_H
#define ZYRON_ASYNC_RESCUE_H

#include "async_frame.h" /* Shohrux's typed scheduler/VM stack API */
#include "zyron/fault.h"

typedef enum {
    ZY_ASYNC_RESCUE_PASS,       /* normal start or value */
    ZY_ASYNC_RESCUE_HANDLED,    /* same fault pushed at nearest handler */
    ZY_ASYNC_RESCUE_UNHANDLED,  /* fault returned, frame/stack unchanged */
    ZY_ASYNC_RESCUE_INTERNAL,   /* malformed/internal signal, not catchable */
    ZY_ASYNC_RESCUE_OOM,
    ZY_ASYNC_RESCUE_BAD_ARGUMENT
} ZyAsyncRescueStatus;

/* Call on the resumed coroutine BEFORE dispatching an error or running its
 * instruction. first is the index of the first frame belonging to this
 * coroutine. IPs must be past the failing instruction, including await.
 * ZY_CANCEL here means cancellation delivered at a language safe point;
 * hard cancellation (zy_cancel) of the coroutine itself never resumes it.
 * An interrupt vs a cancelled dependency is distinguished by the VM's
 * cancellation policy, not by this function (the scheduler uses one signal).
 * Live input is borrowed from the same heap. The caller traces active stack
 * slots. No collection occurs inside this operation. On HANDLED the fault
 * is published on that stack; on UNHANDLED *out receives the fault and must
 * immediately be published/returned to the scheduler. Other statuses leave
 * *out, stack and call frames unchanged. Optional diagnostic is filled for
 * errors, including OOM; internal failures never become language faults.
 * Ensure is a compiler-generated handler: execute its bytecode normally,
 * then call again with ZY_ERROR and the original fault to rethrow, or with
 * the new fault if cleanup fails. This API does not execute bytecode. */
ZyAsyncRescueStatus zy_async_rescue(ZyAsyncStack *vm, size_t first,
                                    ZySignal signal, ZyValue input,
                                    ZyDiagnosticSpan span, ZyValue *out,
                                    ZyError *diagnostic);

#endif
