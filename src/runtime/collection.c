#include "zyron/collection.h"

#include "collections/sequence.h"
#include "collections/table.h"
#include "nesting.h"

bool zy_is_collection(ZyObjectKind kind)
{
    return kind == ZY_OBJ_LIST || kind == ZY_OBJ_TUPLE || kind == ZY_OBJ_MAP ||
           kind == ZY_OBJ_SET || kind == ZY_OBJ_VECTOR || kind == ZY_OBJ_SPAN;
}

static const void *container(ZyValue value)
{
    return ((const ZyCollection *)zy_gc_data(value.as.object))->container;
}

static ZyNumberSpan number_span(ZyValue value)
{
    return ((const ZySpanObject *)zy_gc_data(value.as.object))->span;
}

static ZyCollStatus to_coll(ZyValueStatus status, ZyNesting *nesting)
{
    switch (status) {
    case ZY_VAL_OK: return ZY_COLL_OK;
    case ZY_VAL_OOM: return ZY_COLL_OOM;
    case ZY_VAL_UNHASHABLE: return ZY_COLL_UNHASHABLE;
    default: nesting->failure = status; return ZY_COLL_ERROR;
    }
}

static ZyValueStatus from_coll(ZyCollStatus status, const ZyNesting *nesting)
{
    switch (status) {
    case ZY_COLL_OK: return ZY_VAL_OK;
    case ZY_COLL_OOM: return ZY_VAL_OOM;
    case ZY_COLL_UNHASHABLE: return ZY_VAL_UNHASHABLE;
    case ZY_COLL_ERROR: return nesting->failure;
    default: return ZY_VAL_UNSUPPORTED; /* items are not ZyValue */
    }
}

ZyCollStatus zy_value_item_equal(const void *a, const void *b, void *context, bool *out)
{
    ZyNesting start = {0};
    ZyNesting *nesting = context != NULL ? context : &start;
    return to_coll(zy_equal_nested(*(const ZyValue *)a, *(const ZyValue *)b, nesting, out),
                   nesting);
}

ZyCollStatus zy_value_item_hash(const void *item, void *context, uint64_t *out)
{
    ZyNesting start = {0};
    ZyNesting *nesting = context != NULL ? context : &start;
    return to_coll(zy_hash_nested(*(const ZyValue *)item, nesting, out), nesting);
}

/* Spans are equal when they produce the same numbers. */
static bool same_span(ZyNumberSpan a, ZyNumberSpan b)
{
    uint64_t length = zy_span_length(a);
    return length == zy_span_length(b) &&
           (length == 0 || (a.start == b.start && (length == 1 || a.step == b.step)));
}

ZyValueStatus zy_collection_equal(ZyValue a, ZyValue b, ZyNesting *nesting, bool *out)
{
    ZyObjectKind kind = zy_object_kind(a);
    if (kind == ZY_OBJ_SPAN) {
        *out = same_span(number_span(a), number_span(b));
        return ZY_VAL_OK;
    }
    if (nesting->depth == ZY_VALUE_MAX_DEPTH) {
        return ZY_VAL_TOO_DEEP;
    }
    const void *x = container(a);
    const void *y = container(b);
    ZyCollStatus status;
    nesting->depth++;
    switch (kind) {
    case ZY_OBJ_LIST: status = zy_list_equal(x, y, nesting, out); break;
    case ZY_OBJ_TUPLE: status = zy_tuple_equal(x, y, nesting, out); break;
    case ZY_OBJ_VECTOR: status = zy_vector_equal(x, y, nesting, out); break;
    case ZY_OBJ_MAP: status = zy_map_equal(x, y, zy_value_item_equal, nesting, out); break;
    case ZY_OBJ_SET: status = zy_set_equal(x, y, nesting, out); break;
    default: status = ZY_COLL_BAD_ARGUMENT; break;
    }
    nesting->depth--;
    return from_coll(status, nesting);
}

ZyValueStatus zy_collection_hash(ZyValue value, ZyNesting *nesting, uint64_t *out)
{
    if (zy_object_kind(value) == ZY_OBJ_SPAN) {
        ZyNumberSpan span = number_span(value);
        uint64_t length = zy_span_length(span);
        uint64_t hash = zy_hash_mix(length);
        if (length > 0) {
            hash = zy_hash_mix(hash ^ (uint64_t)span.start);
        }
        if (length > 1) {
            hash = zy_hash_mix(hash ^ (uint64_t)span.step);
        }
        *out = hash;
        return ZY_VAL_OK;
    }
    if (nesting->depth == ZY_VALUE_MAX_DEPTH) {
        return ZY_VAL_TOO_DEEP;
    }
    nesting->depth++;
    ZyCollStatus status = zy_tuple_hash(container(value), nesting, out);
    nesting->depth--;
    return from_coll(status, nesting);
}

bool zy_collection_empty(ZyValue value)
{
    switch (zy_object_kind(value)) {
    case ZY_OBJ_LIST: return zy_list_length(container(value)) == 0;
    case ZY_OBJ_TUPLE: return zy_tuple_length(container(value)) == 0;
    case ZY_OBJ_VECTOR: return zy_vector_length(container(value)) == 0;
    case ZY_OBJ_MAP: return zy_map_length(container(value)) == 0;
    case ZY_OBJ_SET: return zy_set_length(container(value)) == 0;
    default: return zy_span_length(number_span(value)) == 0;
    }
}
