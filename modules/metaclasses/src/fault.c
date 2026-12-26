#include "zyron/fault.h"
#include "zyron/text.h"

#include <stdint.h>
#include <string.h>

const ZyFault *zy_fault_view(ZyValue value)
{
    if (value.tag != ZY_VALUE_OBJECT || value.as.object == NULL) {
        return NULL;
    }
    const ZyObject *header = zy_gc_data(value.as.object);
    if (header == NULL || header->kind != ZY_OBJ_FAULT) {
        return NULL;
    }
    return (const ZyFault *)header;
}

static ZyFaultStatus zy_fault_allocate(ZyHeap *heap, const ZyError *error,
                                       const char *message, size_t length,
                                       ZyValue *out)
{
    if (length > SIZE_MAX - sizeof(ZyFault) - 1) {
        return ZY_FAULT_OOM;
    }
    /* Non-moving GC, no trace or drop: payload owns its bytes and has no edges.
     * The shared heap allocator does not collect during allocation. */
    ZyGcObject *object = zy_heap_alloc(heap, sizeof(ZyFault) + length + 1,
                                       NULL, NULL);
    if (object == NULL) {
        return ZY_FAULT_OOM;
    }
    ZyFault *fault = zy_gc_data(object);
    fault->header.kind = ZY_OBJ_FAULT;
    fault->diagnostic = *error;
    fault->message_length = length;
    if (length != 0) {
        memcpy(fault->message, message, length);
    }
    fault->message[length] = '\0';
    *out = zy_from_object(object);
    return ZY_FAULT_OK;
}

ZyFaultStatus zy_fault_new(ZyHeap *heap, const ZyError *error, ZyValue *out)
{
    if (heap == NULL || error == NULL || out == NULL) {
        return ZY_FAULT_BAD_ARGUMENT;
    }
    if (error->code == ZY_ERROR_NONE) {
        return ZY_FAULT_NO_ERROR;
    }
    if (zy_error_fault_name(error->code) == NULL) {
        return ZY_FAULT_NOT_PUBLIC;
    }
    const char *end = memchr(error->message, '\0', sizeof(error->message));
    if (end == NULL) {
        return ZY_FAULT_BAD_ARGUMENT;
    }
    return zy_fault_allocate(heap, error, error->message,
                             (size_t)(end - error->message), out);
}

ZyFaultStatus zy_fault_from_value_status(ZyHeap *heap, ZyValueStatus status,
                                         ZyDiagnosticSpan span, ZyValue *out,
                                         ZyError *diagnostic)
{
    ZyError error;
    zy_error_from_value_status(status, span, &error);
    if (diagnostic != NULL) {
        *diagnostic = error;
    }
    return zy_fault_new(heap, &error, out);
}

/* Text API guarantees valid UTF-8, but allows NUL bytes. Keep the full message
 * in the fault; escape NUL in the bounded diagnostic preview and never split
 * the next code point when the preview fills. */
static void zy_trigger_diagnostic(ZyError *error, const ZyText *text,
                                  ZyDiagnosticSpan span)
{
    char preview[ZY_ERROR_MESSAGE_CAPACITY];
    size_t src = 0, dst = 0;
    while (src < text->length) {
        const unsigned char lead = (unsigned char)text->bytes[src];
        size_t width = 1;
        if (lead == 0) {
            if (sizeof(preview) - 1 - dst < 2) {
                break;
            }
            preview[dst++] = '\\';
            preview[dst++] = '0';
        } else {
            while (width < text->length - src &&
                   ((unsigned char)text->bytes[src + width] & 0xc0u) == 0x80u) {
                ++width;
            }
            if (sizeof(preview) - 1 - dst < width) {
                break;
            }
            memcpy(preview + dst, text->bytes + src, width);
            dst += width;
        }
        src += width;
    }
    preview[dst] = '\0';
    zy_error_set(error, ZY_ERROR_RUNTIME, ZY_PHASE_RUNTIME, span, preview);
    error->message_truncated = src < text->length;
}

ZyFaultStatus zy_fault_from_trigger(ZyHeap *heap, ZyValue operand,
                                    ZyDiagnosticSpan span, ZyValue *out)
{
    if (heap == NULL || out == NULL) {
        return ZY_FAULT_BAD_ARGUMENT;
    }
    if (zy_fault_view(operand) != NULL) {
        *out = operand;
        return ZY_FAULT_OK;
    }
    if (!zy_is_text(operand)) {
        return ZY_FAULT_BAD_OPERAND;
    }
    const ZyText *text = zy_text_view(operand);
    if (text == NULL) {
        return ZY_FAULT_BAD_OPERAND;
    }
    if (text->length > SIZE_MAX - sizeof(ZyFault) - 1) {
        return ZY_FAULT_OOM;
    }
    ZyError error;
    zy_trigger_diagnostic(&error, text, span);
    return zy_fault_allocate(heap, &error, text->bytes, text->length, out);
}
