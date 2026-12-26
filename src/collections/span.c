#include "collections/span.h"

/* Unsigned arithmetic throughout; this maps a result back without relying on
 * the implementation-defined out-of-range conversion. */
static int64_t to_signed(uint64_t u) {
    return u <= (uint64_t)INT64_MAX ? (int64_t)u : -(int64_t)(UINT64_MAX - u) - 1;
}

ZyCollStatus zy_span_new(int64_t start, int64_t end, int64_t step, ZyNumberSpan *out) {
    if (out == NULL || step == 0) return ZY_COLL_BAD_ARGUMENT;
    *out = (ZyNumberSpan){start, end, step};
    return ZY_COLL_OK;
}

uint64_t zy_span_length(ZyNumberSpan span) {
    if (span.step > 0 && span.start < span.end)
        return ((uint64_t)span.end - (uint64_t)span.start - 1) / (uint64_t)span.step + 1;
    if (span.step < 0 && span.start > span.end)
        return ((uint64_t)span.start - (uint64_t)span.end - 1) / (0 - (uint64_t)span.step) + 1;
    return 0;
}

ZyCollStatus zy_span_get(ZyNumberSpan span, uint64_t index, int64_t *out) {
    if (out == NULL) return ZY_COLL_BAD_ARGUMENT;
    if (index >= zy_span_length(span)) return ZY_COLL_INDEX;
    *out = to_signed((uint64_t)span.start + index * (uint64_t)span.step);
    return ZY_COLL_OK;
}

bool zy_span_contains(ZyNumberSpan span, int64_t value) {
    if (span.step > 0)
        return value >= span.start && value < span.end
            && ((uint64_t)value - (uint64_t)span.start) % (uint64_t)span.step == 0;
    if (span.step < 0)
        return value <= span.start && value > span.end
            && ((uint64_t)span.start - (uint64_t)value) % (0 - (uint64_t)span.step) == 0;
    return false;
}

ZyCollStatus zy_span_next(ZyNumberSpan span, uint64_t *index, int64_t *out) {
    if (index == NULL || out == NULL) return ZY_COLL_BAD_ARGUMENT;
    if (*index >= zy_span_length(span)) return ZY_COLL_DONE;
    ZyCollStatus status = zy_span_get(span, *index, out);
    if (status == ZY_COLL_OK) (*index)++;
    return status;
}
