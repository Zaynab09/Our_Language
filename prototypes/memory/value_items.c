#include "collection_roots.h"
#include "runtime_roots.h"
#include "zyron/collection.h"

ZyGcObject *zy_gc_value_list_new(ZyHeap *heap) {
    ZyList *list;
    if (!heap || zy_list_new(zy_value_item_type(), &list) != ZY_COLL_OK) {
        return NULL;
    }
    ZyGcObject *owner = zy_gc_adopt_list(heap, list, zy_gc_trace_value);
    if (!owner) {
        /* Adoption failed, so the native list is still ours to release. */
        zy_list_free(list);
    }
    return owner;
}
