#include "collection_roots.h"

#include "zyron/collection.h"

typedef struct {
    ZyCollection collection; /* Value API prefix: ZyObject header, then container. */
    ZyTrace item; /* key for maps */
    union {
        ZyTrace value; /* only maps have a second trace */
        ZyType element_type; /* only vectors have a declared element type */
    };
} ZyManagedCollection;

static ZyCollStatus zy_next_entry(const ZyManagedCollection *owner, ZyCollCursor *cursor,
                                  const void **item, const void **value) {
    switch (owner->collection.header.kind) {
    case ZY_OBJ_LIST:
        return zy_list_next(owner->collection.container, cursor, item);
    case ZY_OBJ_TUPLE:
        return zy_tuple_next(owner->collection.container, cursor, item);
    case ZY_OBJ_VECTOR:
        return zy_vector_next(owner->collection.container, cursor, item);
    case ZY_OBJ_SET:
        return zy_set_next(owner->collection.container, cursor, item);
    case ZY_OBJ_MAP:
        return zy_map_next(owner->collection.container, cursor, item, value);
    default:
        return ZY_COLL_BAD_ARGUMENT;
    }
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
        if (owner->collection.header.kind == ZY_OBJ_MAP && owner->value) {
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
    switch (owner->collection.header.kind) {
    case ZY_OBJ_LIST:
        zy_list_free(owner->collection.container);
        break;
    case ZY_OBJ_TUPLE:
        zy_tuple_free(owner->collection.container);
        break;
    case ZY_OBJ_VECTOR:
        zy_vector_free(owner->collection.container);
        break;
    case ZY_OBJ_SET:
        zy_set_free(owner->collection.container);
        break;
    case ZY_OBJ_MAP:
        zy_map_free(owner->collection.container);
        break;
    default:
        break; /* Only the five adoption functions create owners. */
    }
}

static ZyGcObject *zy_adopt(ZyHeap *heap, ZyObjectKind kind, void *container,
                             ZyTrace item, ZyTrace value) {
    if (!container) {
        return NULL;
    }
    ZyTrace trace = (item || value) ? zy_trace_collection : NULL;
    ZyGcObject *handle = zy_heap_alloc(heap, sizeof(ZyManagedCollection), trace,
                                       zy_drop_collection);
    if (handle) {
        ZyManagedCollection *owner = zy_gc_data(handle);
        *owner = (ZyManagedCollection){
            .collection = {.header.kind = kind, .container = container},
            .item = item, .value = value
        };
    }
    return handle;
}

ZyGcObject *zy_gc_adopt_list(ZyHeap *heap, ZyList *list, ZyTrace item) {
    return zy_adopt(heap, ZY_OBJ_LIST, list, item, NULL);
}

ZyGcObject *zy_gc_adopt_tuple(ZyHeap *heap, ZyTuple *tuple, ZyTrace item) {
    return zy_adopt(heap, ZY_OBJ_TUPLE, tuple, item, NULL);
}

ZyGcObject *zy_gc_adopt_vector(ZyHeap *heap, ZyVector *vector, ZyTrace item) {
    return zy_gc_adopt_typed_vector(heap, vector, item, ZY_TYPE_DYNAMIC);
}

ZyGcObject *zy_gc_adopt_typed_vector(ZyHeap *heap, ZyVector *vector, ZyTrace item, ZyType type) {
    if ((unsigned)type > ZY_TYPE_TASK) return NULL;
    ZyGcObject *handle = zy_adopt(heap, ZY_OBJ_VECTOR, vector, item, NULL);
    if (handle) {
        ZyManagedCollection *owner = zy_gc_data(handle);
        owner->element_type = type;
    }
    return handle;
}

ZyType zy_gc_vector_type(ZyGcObject *handle) {
    const ZyManagedCollection *owner = zy_gc_data(handle);
    return owner && owner->collection.header.kind == ZY_OBJ_VECTOR
        ? owner->element_type : ZY_TYPE_DYNAMIC;
}

ZyGcObject *zy_gc_adopt_set(ZyHeap *heap, ZySet *set, ZyTrace item) {
    return zy_adopt(heap, ZY_OBJ_SET, set, item, NULL);
}

ZyGcObject *zy_gc_adopt_map(ZyHeap *heap, ZyMap *map, ZyTrace key, ZyTrace value) {
    return zy_adopt(heap, ZY_OBJ_MAP, map, key, value);
}

void *zy_gc_collection_data(ZyGcObject *handle) {
    ZyManagedCollection *owner = zy_gc_data(handle);
    return owner ? owner->collection.container : NULL;
}
