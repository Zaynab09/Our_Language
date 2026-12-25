#include "zyron/value_diagnostic.h"

ZyErrorCode zy_error_from_value_status(ZyValueStatus status,
                                       ZyDiagnosticSpan span, ZyError *error)
{
    ZyErrorCode code;
    const char *message;
    switch (status) {
        case ZY_VAL_OK:
            zy_error_clear(error);
            return ZY_ERROR_NONE;
        case ZY_VAL_OVERFLOW:
            code = ZY_ERROR_OVERFLOW;
            message = "numeric result is out of range";
            break;
        case ZY_VAL_ZERO_DIVIDE:
            code = ZY_ERROR_ZERO_DIVISION;
            message = "division by zero";
            break;
        case ZY_VAL_BAD_SHIFT:
            code = ZY_ERROR_VALUE;
            message = "shift count must be in range 0..63";
            break;
        case ZY_VAL_BAD_VALUE:
            code = ZY_ERROR_VALUE;
            message = "invalid value for operation";
            break;
        case ZY_VAL_BAD_TEXT:
            code = ZY_ERROR_VALUE;
            message = "invalid UTF-8 text";
            break;
        case ZY_VAL_BAD_TYPE:
            code = ZY_ERROR_TYPE;
            message = "incompatible value type";
            break;
        case ZY_VAL_UNHASHABLE:
            code = ZY_ERROR_TYPE;
            message = "value is not hashable";
            break;
        case ZY_VAL_TOO_DEEP:
            code = ZY_ERROR_RECURSION;
            message = "collection nesting exceeds limit or is recursive";
            break;
        case ZY_VAL_OOM:
            code = ZY_ERROR_MEMORY;
            message = "out of memory";
            break;
        case ZY_VAL_UNSUPPORTED:
            code = ZY_ERROR_INTERNAL;
            message = "unsupported collection item representation";
            break;
        default:
            code = ZY_ERROR_INTERNAL;
            message = "unknown Value API status";
            break;
    }
    zy_error_set(error, code, ZY_PHASE_RUNTIME, span, message);
    return code;
}
