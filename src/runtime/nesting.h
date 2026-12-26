#ifndef ZYRON_NESTING_H
#define ZYRON_NESTING_H

/* Private to the value module: walks over nested collections. */

#include "zyron/value.h"

typedef struct {
    size_t depth;
    ZyValueStatus failure; /* reason of the last ZY_COLL_ERROR */
} ZyNesting;

ZyValueStatus zy_equal_nested(ZyValue a, ZyValue b, ZyNesting *nesting, bool *out);
ZyValueStatus zy_hash_nested(ZyValue value, ZyNesting *nesting, uint64_t *out);

bool zy_is_collection(ZyObjectKind kind);
/* Both values must be collections of the same kind. */
ZyValueStatus zy_collection_equal(ZyValue a, ZyValue b, ZyNesting *nesting, bool *out);
/* tuple or span */
ZyValueStatus zy_collection_hash(ZyValue value, ZyNesting *nesting, uint64_t *out);
bool zy_collection_empty(ZyValue value);

uint64_t zy_hash_mix(uint64_t x);

#endif
