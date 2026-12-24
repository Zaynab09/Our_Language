#ifndef ZY_COLLECTIONS_SEQUENCE_H
#define ZY_COLLECTIONS_SEQUENCE_H

#include "collections/common.h"

/* list: growable array. equal/hash may be NULL in these types. */
typedef struct ZyList ZyList;
ZyCollStatus zy_list_new(ZyItemType type, ZyList **out);
void zy_list_free(ZyList *list); /* NULL is allowed */
size_t zy_list_length(const ZyList *list);
size_t zy_list_capacity(const ZyList *list);
/* Amortized O(1): capacity grows geometrically. */
ZyCollStatus zy_list_append(ZyList *list, const void *item);
ZyCollStatus zy_list_get(const ZyList *list, size_t index, const void **out);
/* Replacing an item does not disturb running iterations. */
ZyCollStatus zy_list_set(ZyList *list, size_t index, const void *item);
/* index == length appends. */
ZyCollStatus zy_list_insert(ZyList *list, size_t index, const void *item);
/* removed is optional and receives a copy of the item. */
ZyCollStatus zy_list_remove(ZyList *list, size_t index, void *removed);
/* BAD_ARGUMENT when the type has no equal. */
ZyCollStatus zy_list_contains(const ZyList *list, const void *item, bool *out);
/* Same length and pairwise equal items, by the equal of a. BAD_ARGUMENT when a
 * or b has no equal or their item sizes differ. The same holds for tuple and
 * vector. A container is not assumed equal to itself: an item may differ from
 * itself (NaN), and a list that holds itself needs a depth limit in context. */
ZyCollStatus zy_list_equal(const ZyList *a, const ZyList *b, void *context, bool *out);
/* OK with *out set, DONE at the end (repeatable), or CHANGED. */
ZyCollStatus zy_list_next(const ZyList *list, ZyCollCursor *cursor, const void **out);

/* tuple: immutable after creation. items may be NULL when count is 0. */
typedef struct ZyTuple ZyTuple;
ZyCollStatus zy_tuple_new(ZyItemType type, const void *items, size_t count, ZyTuple **out);
void zy_tuple_free(ZyTuple *tuple);
size_t zy_tuple_length(const ZyTuple *tuple);
ZyCollStatus zy_tuple_get(const ZyTuple *tuple, size_t index, const void **out);
ZyCollStatus zy_tuple_equal(const ZyTuple *a, const ZyTuple *b, void *context, bool *out);
/* Depends on the order; UNHASHABLE if any item is, or if the type has no hash. */
ZyCollStatus zy_tuple_hash(const ZyTuple *tuple, void *context, uint64_t *out);
ZyCollStatus zy_tuple_next(const ZyTuple *tuple, ZyCollCursor *cursor, const void **out);

/* vector: fixed length, replaceable items. items as for tuple. */
typedef struct ZyVector ZyVector;
ZyCollStatus zy_vector_new(ZyItemType type, const void *items, size_t count, ZyVector **out);
void zy_vector_free(ZyVector *vector);
size_t zy_vector_length(const ZyVector *vector);
ZyCollStatus zy_vector_get(const ZyVector *vector, size_t index, const void **out);
ZyCollStatus zy_vector_set(ZyVector *vector, size_t index, const void *item);
ZyCollStatus zy_vector_equal(const ZyVector *a, const ZyVector *b, void *context, bool *out);
ZyCollStatus zy_vector_next(const ZyVector *vector, ZyCollCursor *cursor, const void **out);

#endif
