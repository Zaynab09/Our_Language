#ifndef ZYRON_VALUE_DIAGNOSTIC_H
#define ZYRON_VALUE_DIAGNOSTIC_H

#include "zyron/diagnostic.h"
#include "zyron/value.h"

/* Translates the shared Value API status. OK clears error and returns NONE.
 * Failures return a diagnostic code and populate error if non-NULL.
 * UNSUPPORTED and unknown statuses are integration errors (not public faults).
 * No allocation; the caller owns the diagnostic and creates/roots any VM fault.
 * The span contains resolved diagnostic coordinates, not the shared raw span. */
ZyErrorCode zy_error_from_value_status(ZyValueStatus status,
                                       ZyDiagnosticSpan span, ZyError *error);

#endif
