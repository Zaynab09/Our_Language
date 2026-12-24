#ifndef ZY_MEMORY_COLLECTION_ROOTS_H
#define ZY_MEMORY_COLLECTION_ROOTS_H

#include "collections/sequence.h"
#include "collections/table.h"
#include "memory/gc.h"

/* Optional adapter from value_items.c. Use with ZyValue entries and the
 * status-returning collection callbacks. Requires the Value implementation. */
ZyItemType zy_gc_value_items(void);

/* Transfer unique ownership of a live container to one GC object. On NULL
 * the caller retains ownership. Publish the returned handle before the next
 * collection. The original container pointer is now borrowed, never free it.
 * Each successful result has a ZyObject header with the corresponding
 * ZY_OBJ_* kind and can be passed directly to zy_from_object.
 * A trace receives the address of one stored item. Use NULL for plain data.
 * Every referenced object must belong to this heap. */
ZyGcObject *zy_gc_adopt_list(ZyHeap *heap, ZyList *list, ZyTrace item);
ZyGcObject *zy_gc_adopt_tuple(ZyHeap *heap, ZyTuple *tuple, ZyTrace item);
ZyGcObject *zy_gc_adopt_vector(ZyHeap *heap, ZyVector *vector, ZyTrace item);
ZyGcObject *zy_gc_adopt_set(ZyHeap *heap, ZySet *set, ZyTrace item);
ZyGcObject *zy_gc_adopt_map(ZyHeap *heap, ZyMap *map, ZyTrace key, ZyTrace value);

/* Pass only a live handle from an adopt function above. Returns its borrowed
 * container. Numeric spans consist entirely of inline integers. */
void *zy_gc_collection_data(ZyGcObject *handle);

#endif
