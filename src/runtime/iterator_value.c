#include "iterator_internal.h"
#include "zyron/collection.h"

ZyIterStatus zy_iter(ZyHeap *heap, ZyValue source, ZyValue *out)
{
    if (!heap || !out || source.tag != ZY_VALUE_OBJECT || !source.as.object)
        return ZY_ITER_ERROR;
    ZyObjectKind kind = zy_object_kind(source);
    const void *data = zy_gc_data(source.as.object);
    const void *storage;
    switch (kind) {
    case ZY_OBJ_STREAM:
        *out = source;
        return ZY_ITER_OK;
    case ZY_OBJ_SPAN:
        storage = &((const ZySpanObject *)data)->span;
        break;
    case ZY_OBJ_LIST: case ZY_OBJ_TUPLE: case ZY_OBJ_VECTOR:
    case ZY_OBJ_MAP: case ZY_OBJ_SET:
        storage = ((const ZyCollection *)data)->container;
        break;
    default:
        return ZY_ITER_ERROR;
    }
    return zy_iterator_open(heap, source.as.object, kind, storage, out);
}
