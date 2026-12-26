#include "iterator_internal.h"
#include "collections/sequence.h"
#include "collections/table.h"

typedef struct {
    ZyObject header;
    ZyGcObject *owner;
    const void *storage;
    ZyObjectKind kind;
    ZyCollCursor cursor;
    uint64_t span_index;
    ZyIterStatus status;
} ZyIterator;

static void trace_source(const void *data, ZyVisit visit, void *context)
{
    const ZyIterator *iterator = data;
    if (iterator->owner) visit(iterator->owner, context);
}

ZyIterStatus zy_iterator_open(ZyHeap *heap, ZyGcObject *owner, ZyObjectKind kind,
                              const void *storage, ZyValue *out)
{
    if (!storage || !owner || !out) return ZY_ITER_ERROR;
    ZyGcObject *handle = zy_heap_alloc(heap, sizeof(ZyIterator), trace_source, NULL);
    if (!handle) return ZY_ITER_ERROR;
    ZyIterator *iterator = zy_gc_data(handle);
    *iterator = (ZyIterator){.header.kind = ZY_OBJ_ITERATOR, .owner = owner,
        .storage = storage, .kind = kind, .status = ZY_ITER_OK};
    *out = zy_from_object(handle);
    return ZY_ITER_OK;
}

static ZyCollStatus read_item(ZyIterator *iterator, ZyValue *out)
{
    const void *storage = iterator->storage;
    ZyCollCursor *cursor = &iterator->cursor;
    const void *item;
    ZyCollStatus status;
    switch (iterator->kind) {
    case ZY_OBJ_LIST: status = zy_list_next(storage, cursor, &item); break;
    case ZY_OBJ_TUPLE: status = zy_tuple_next(storage, cursor, &item); break;
    case ZY_OBJ_VECTOR: status = zy_vector_next(storage, cursor, &item); break;
    case ZY_OBJ_MAP: status = zy_map_next(storage, cursor, &item, NULL); break;
    case ZY_OBJ_SET: status = zy_set_next(storage, cursor, &item); break;
    case ZY_OBJ_SPAN: {
        int64_t number;
        status = zy_span_next(*(const ZyNumberSpan *)storage, &iterator->span_index, &number);
        if (status == ZY_COLL_OK) *out = zy_whole(number);
        return status;
    }
    default: return ZY_COLL_BAD_ARGUMENT;
    }
    if (status == ZY_COLL_OK) *out = *(const ZyValue *)item;
    return status;
}

ZyIterStatus zy_next(ZyValue value, ZyValue *out)
{
    if (!out || value.tag != ZY_VALUE_OBJECT || !value.as.object)
        return ZY_ITER_ERROR;
    ZyObjectKind kind = zy_object_kind(value);
    if (kind == ZY_OBJ_STREAM) return zy_stream_next(value.as.object, out);
    if (kind != ZY_OBJ_ITERATOR) return ZY_ITER_ERROR;
    ZyIterator *iterator = zy_gc_data(value.as.object);
    if (iterator->status == ZY_ITER_OK) {
        ZyCollStatus status = read_item(iterator, out);
        if (status != ZY_COLL_OK) {
            iterator->owner = NULL;
            iterator->storage = NULL;
            iterator->status = status == ZY_COLL_DONE ? ZY_ITER_DONE : ZY_ITER_ERROR;
        }
    }
    return iterator->status;
}
