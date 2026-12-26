#ifndef ZY_COLLECTIONS_SPAN_H
#define ZY_COLLECTIONS_SPAN_H

#include "collections/common.h"

/* span: lazy range start, start + step, ... with end excluded. Items are
 * computed, so they are returned by value. No signed overflow for any input. */
typedef struct {
    int64_t start, end, step;
} ZyNumberSpan;

ZyCollStatus zy_span_new(int64_t start, int64_t end, int64_t step, ZyNumberSpan *out); /* step not 0 */
uint64_t zy_span_length(ZyNumberSpan span);
ZyCollStatus zy_span_get(ZyNumberSpan span, uint64_t index, int64_t *out);
bool zy_span_contains(ZyNumberSpan span, int64_t value);
/* *index starts at 0 and is advanced on OK; returns OK or DONE. */
ZyCollStatus zy_span_next(ZyNumberSpan span, uint64_t *index, int64_t *out);

#endif
