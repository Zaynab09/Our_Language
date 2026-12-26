#ifndef ZYRON_COLLECTION_H
#define ZYRON_COLLECTION_H

#include "collections/common.h"
#include "collections/span.h"
#include "zyron/value.h"

/* Beginning of the payload of every LIST, TUPLE, MAP, SET and VECTOR object.
 * The owner may add fields after it. container is a ZyList, ZyTuple, ZyMap,
 * ZySet or ZyVector, according to the kind. Its items, keys and map values are
 * ZyValue, and its item type is zy_value_item_type(). */
typedef struct {
    ZyObject header;
    void *container;
} ZyCollection;

/* Payload of a SPAN object. */
typedef struct {
    ZyObject header;
    ZyNumberSpan span;
} ZySpanObject;

/* Callbacks of ZyItemType; items point to ZyValue. OOM and UNHASHABLE keep
 * their meaning, any other failure gives ZY_COLL_ERROR. context is private to
 * the value module: pass NULL when calling the containers directly. */
ZyCollStatus zy_value_item_equal(const void *a, const void *b, void *context, bool *out);
ZyCollStatus zy_value_item_hash(const void *item, void *context, uint64_t *out);

static inline ZyItemType zy_value_item_type(void)
{
    return (ZyItemType){sizeof(ZyValue), zy_value_item_equal, zy_value_item_hash};
}

#endif
