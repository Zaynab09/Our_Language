#ifndef ZY_COLLECTIONS_TABLE_H
#define ZY_COLLECTIONS_TABLE_H

#include "collections/common.h"

/*
 * Hash tables iterate in insertion order. Replacing a value keeps the place of
 * the key and does not disturb iterations; the first of two equal keys is kept.
 * Key types need equal and hash, otherwise *_new returns BAD_ARGUMENT.
 * Lookups with an unhashable key return UNHASHABLE. Memory stays proportional
 * to the live items under repeated insertion and removal.
 */
typedef struct ZyMap ZyMap;
ZyCollStatus zy_map_new(ZyItemType key, size_t value_size, ZyMap **out); /* size not 0 */
void zy_map_free(ZyMap *map); /* NULL is allowed */
size_t zy_map_length(const ZyMap *map);
ZyCollStatus zy_map_set(ZyMap *map, const void *key, const void *value);
ZyCollStatus zy_map_get(const ZyMap *map, const void *key, const void **value); /* or NO_KEY */
ZyCollStatus zy_map_contains(const ZyMap *map, const void *key, bool *out);
ZyCollStatus zy_map_remove(ZyMap *map, const void *key, void *removed); /* optional copy */
/* Same keys with equal values, in any order. BAD_ARGUMENT when the key types or
 * value sizes differ. context is also passed to the equal of the keys. */
ZyCollStatus zy_map_equal(const ZyMap *a, const ZyMap *b, ZyItemEqual value_equal,
                          void *context, bool *out);
/* key and value are each optional. */
ZyCollStatus zy_map_next(const ZyMap *map, ZyCollCursor *cursor,
                         const void **key, const void **value);

typedef struct ZySet ZySet;
ZyCollStatus zy_set_new(ZyItemType type, ZySet **out);
void zy_set_free(ZySet *set);
size_t zy_set_length(const ZySet *set);
/* added is optional: false when an equal item was already there. */
ZyCollStatus zy_set_add(ZySet *set, const void *item, bool *added);
ZyCollStatus zy_set_contains(const ZySet *set, const void *item, bool *out);
ZyCollStatus zy_set_remove(ZySet *set, const void *item); /* or NO_KEY */
/* Same items in any order. BAD_ARGUMENT when the item types differ. */
ZyCollStatus zy_set_equal(const ZySet *a, const ZySet *b, void *context, bool *out);
ZyCollStatus zy_set_next(const ZySet *set, ZyCollCursor *cursor, const void **out);

#endif
