#ifndef ZYRON_FAULT_H
#define ZYRON_FAULT_H

#include "zyron/value_diagnostic.h"

/* A language fault is a GC leaf with a shared ZyObject header.
 * diagnostic is a bounded printable preview; message retains the full original
 * UTF-8 bytes (including embedded NULs) from trigger text. */
typedef struct ZyFault {
    ZyObject header;
    ZyError diagnostic;
    size_t message_length;
    char message[];
} ZyFault;

typedef enum ZyFaultStatus {
    ZY_FAULT_OK = 0,
    ZY_FAULT_NO_ERROR,
    ZY_FAULT_NOT_PUBLIC,
    ZY_FAULT_BAD_ARGUMENT,
    ZY_FAULT_BAD_OPERAND,
    ZY_FAULT_OOM
} ZyFaultStatus;

/* Returns a borrowed view, or NULL for non-fault values. Values must belong
 * to the calling heap and be alive. Do not mutate the payload. */
const ZyFault *zy_fault_view(ZyValue value);

/* On OK writes a new unrooted fault. Publish it to a GC root before collection.
 * On all other results *out is unchanged. Internal-only diagnostics do not
 * become catchable language faults. No implicit collection is performed. */
ZyFaultStatus zy_fault_new(ZyHeap *heap, const ZyError *error, ZyValue *out);

/* Convert a Value API status, retaining the original diagnostic even when
 * fault allocation fails. The optional diagnostic is copied by value.
 * OK is returned only when a fault is created; Value OK returns NO_ERROR. */
ZyFaultStatus zy_fault_from_value_status(ZyHeap *heap, ZyValueStatus status,
                                         ZyDiagnosticSpan span, ZyValue *out,
                                         ZyError *diagnostic);

/* Trigger with an existing fault preserves its identity; text creates a
 * RuntimeError (the text-to-category choice is a proposed v0.1 convention).
 * Other operands return BAD_OPERAND for the VM, not a fabricated fault.
 * The caller roots the operand until the result is published. */
ZyFaultStatus zy_fault_from_trigger(ZyHeap *heap, ZyValue operand,
                                    ZyDiagnosticSpan span, ZyValue *out);

#endif
