#include "collection_roots.h"

#include "zyron/value.h"

/* The Value callbacks returning bool cannot report unsupported comparisons.
 * Adapt the status-returning functions so containers can stop on failure. */
static ZyCollStatus zy_item_status(ZyValueStatus status) {
    switch (status) {
    case ZY_VAL_OK:
        return ZY_COLL_OK;
    case ZY_VAL_OOM:
        return ZY_COLL_OOM;
    case ZY_VAL_UNHASHABLE:
        return ZY_COLL_UNHASHABLE;
    default:
        return ZY_COLL_ERROR;
    }
}

static ZyCollStatus zy_item_equal(const void *a, const void *b, void *context, bool *out) {
    (void)context;
    return zy_item_status(zy_value_equal(*(const ZyValue *)a, *(const ZyValue *)b, out));
}

static ZyCollStatus zy_item_hash(const void *item, void *context, uint64_t *out) {
    (void)context;
    return zy_item_status(zy_value_hash(*(const ZyValue *)item, out));
}

ZyItemType zy_gc_value_items(void) {
    return (ZyItemType){sizeof(ZyValue), zy_item_equal, zy_item_hash};
}
