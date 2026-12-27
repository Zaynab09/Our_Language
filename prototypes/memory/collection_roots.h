#ifndef ZY_MEMORY_COLLECTION_ROOTS_H
#define ZY_MEMORY_COLLECTION_ROOTS_H

#include "collections/sequence.h"
#include "collections/table.h"
#include "memory/gc.h"
#include "zyron/type.h"

/* Create an empty list with Value's shared callbacks and GC tracing.
 * Failure leaves no container behind. Root the result before the next GC. */
ZyGcObject *zy_gc_value_list_new(ZyHeap *heap);

/* Transfer unique ownership of a live container to one GC object. On NULL
 * the caller retains ownership. Publish the returned handle before the next
 * collection. The original container pointer is now borrowed, never free it.
 * The payload starts with ZyCollection (ZyObject header and container).
 * Only publish a handle as a language value when the stored items, keys
 * and map values are ZyValue and the item type is zy_value_item_type().
 * A trace receives the address of one stored item. Use NULL for plain data.
 * Every referenced object must belong to this heap. */
ZyGcObject *zy_gc_adopt_list(ZyHeap *heap, ZyList *list, ZyTrace item);
ZyGcObject *zy_gc_adopt_tuple(ZyHeap *heap, ZyTuple *tuple, ZyTrace item);
ZyGcObject *zy_gc_adopt_vector(ZyHeap *heap, ZyVector *vector, ZyTrace item);
/* The VM keeps T on the owner of vector[T], including for empty vectors
 * and aliases. Generic C vectors have no annotation (ZY_TYPE_DYNAMIC). */
ZyGcObject *zy_gc_adopt_typed_vector(ZyHeap *heap, ZyVector *vector, ZyTrace item, ZyType type);
ZyType zy_gc_vector_type(ZyGcObject *handle);
ZyGcObject *zy_gc_adopt_set(ZyHeap *heap, ZySet *set, ZyTrace item);
ZyGcObject *zy_gc_adopt_map(ZyHeap *heap, ZyMap *map, ZyTrace key, ZyTrace value);

/* Pass only a live handle from an adopt function above. Returns its borrowed
 * container. Numeric spans consist entirely of inline integers. */
void *zy_gc_collection_data(ZyGcObject *handle);

#endif
