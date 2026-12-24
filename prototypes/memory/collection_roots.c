#include "collection_roots.h"

typedef enum {
    ZY_GC_LIST, ZY_GC_TUPLE, ZY_GC_VECTOR, ZY_GC_SET, ZY_GC_MAP
} ZyCollectionKind;

typedef struct {
    ZyCollectionKind kind;
    void *container;
    ZyTrace item; /* key for maps */
    ZyTrace value;
} ZyManagedCollection;

static ZyCollStatus zy_next_entry(const ZyManagedCollection *owner, ZyCollCursor *cursor,
                                  const void **item, const void **value) {
    switch (owner->kind) {
    case ZY_GC_LIST:
        return zy_list_next(owner->container, cursor, item);
    case ZY_GC_TUPLE:
        return zy_tuple_next(owner->container, cursor, item);
    case ZY_GC_VECTOR:
        return zy_vector_next(owner->container, cursor, item);
    case ZY_GC_SET:
        return zy_set_next(owner->container, cursor, item);
    case ZY_GC_MAP:
        return zy_map_next(owner->container, cursor, item, value);
    }
    return ZY_COLL_BAD_ARGUMENT;
}

static void zy_trace_collection(const void *data, ZyVisit visit, void *context) {
    const ZyManagedCollection *owner = data;
    /* Private cursor: tracing never advances the program's iterator. */
    ZyCollCursor cursor = {0};
    const void *item = NULL;
    const void *value = NULL;
    ZyCollStatus status;
    while ((status = zy_next_entry(owner, &cursor, &item, &value)) == ZY_COLL_OK) {
        if (owner->item) {
            owner->item(item, visit, context);
        }
        if (owner->value) {
            owner->value(value, visit, context);
        }
    }
    if (status != ZY_COLL_DONE) {
        /* An incomplete traversal cannot prove any object unreachable. */
        zy_gc_abort_trace(context);
    }
}

static void zy_drop_collection(void *data, ZyAllocator allocator) {
    (void)allocator;
    ZyManagedCollection *owner = data;
    switch (owner->kind) {
    case ZY_GC_LIST:
        zy_list_free(owner->container);
        break;
    case ZY_GC_TUPLE:
        zy_tuple_free(owner->container);
        break;
    case ZY_GC_VECTOR:
        zy_vector_free(owner->container);
        break;
    case ZY_GC_SET:
        zy_set_free(owner->container);
        break;
    case ZY_GC_MAP:
        zy_map_free(owner->container);
        break;
    }
}

static ZyGcObject *zy_adopt(ZyHeap *heap, ZyCollectionKind kind, void *container,
                             ZyTrace item, ZyTrace value) {
    if (!container) {
        return NULL;
    }
    ZyTrace trace = (item || value) ? zy_trace_collection : NULL;
    ZyGcObject *handle = zy_heap_alloc(heap, sizeof(ZyManagedCollection), trace,
                                       zy_drop_collection);
    if (handle) {
        ZyManagedCollection *owner = zy_gc_data(handle);
        *owner = (ZyManagedCollection){kind, container, item, value};
    }
    return handle;
}

ZyGcObject *zy_gc_adopt_list(ZyHeap *heap, ZyList *list, ZyTrace item) {
    return zy_adopt(heap, ZY_GC_LIST, list, item, NULL);
}

ZyGcObject *zy_gc_adopt_tuple(ZyHeap *heap, ZyTuple *tuple, ZyTrace item) {
    return zy_adopt(heap, ZY_GC_TUPLE, tuple, item, NULL);
}

ZyGcObject *zy_gc_adopt_vector(ZyHeap *heap, ZyVector *vector, ZyTrace item) {
    return zy_adopt(heap, ZY_GC_VECTOR, vector, item, NULL);
}

ZyGcObject *zy_gc_adopt_set(ZyHeap *heap, ZySet *set, ZyTrace item) {
    return zy_adopt(heap, ZY_GC_SET, set, item, NULL);
}

ZyGcObject *zy_gc_adopt_map(ZyHeap *heap, ZyMap *map, ZyTrace key, ZyTrace value) {
    return zy_adopt(heap, ZY_GC_MAP, map, key, value);
}

void *zy_gc_collection_data(ZyGcObject *handle) {
    ZyManagedCollection *owner = zy_gc_data(handle);
    return owner ? owner->container : NULL;
}
