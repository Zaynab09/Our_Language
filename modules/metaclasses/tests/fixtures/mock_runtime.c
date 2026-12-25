#include "mock_runtime.h"
#include "memory/gc.h"

#include <stdlib.h>
#include <string.h>

struct ZyGcObject {
    struct ZyGcObject *next;
    void *payload;
    size_t refs;
};

ZyGcObject *zy_heap_alloc(ZyHeap *heap, size_t bytes, ZyTrace trace, ZyDrop drop)
{
    if (heap == NULL || heap->fail || bytes == 0) {
        return NULL;
    }
    if (trace != NULL || drop != NULL) {
        heap->nonleaf = true;
    }
    ZyGcObject *object = malloc(sizeof(*object));
    if (object == NULL) {
        return NULL;
    }
    object->payload = calloc(1, bytes);
    if (object->payload == NULL) {
        free(object);
        return NULL;
    }
    object->refs = 0;
    object->next = heap->objects;
    heap->objects = object;
    ++heap->allocations;
    return object;
}

void *zy_gc_data(ZyGcObject *object)
{
    return object == NULL ? NULL : object->payload;
}

bool zy_is_text(ZyValue value)
{
    return value.tag == ZY_VALUE_OBJECT && value.as.object != NULL &&
           ((const ZyObject *)zy_gc_data(value.as.object))->kind == ZY_OBJ_TEXT;
}

const ZyText *zy_text_view(ZyValue value)
{
    return zy_is_text(value) ? zy_gc_data(value.as.object) : NULL;
}

ZyValue mock_text(ZyHeap *heap, const char *bytes, size_t length)
{
    ZyGcObject *object = zy_heap_alloc(heap, sizeof(ZyText) + length + 1, NULL, NULL);
    if (object == NULL) {
        return zy_nil();
    }
    ZyText *text = zy_gc_data(object);
    text->header.kind = ZY_OBJ_TEXT;
    text->length = length;
    memcpy(text->bytes, bytes, length);
    text->bytes[length] = '\0';
    return zy_from_object(object);
}

void mock_heap_destroy(ZyHeap *heap)
{
    while (heap->objects != NULL) {
        ZyGcObject *object = heap->objects;
        heap->objects = object->next;
        free(object->payload);
        free(object);
    }
}


ZyAllocator zy_default_allocator(void)
{
    return (ZyAllocator){0};
}

ZyHeap *zy_heap_create(ZyAllocator allocator)
{
    (void)allocator;
    return calloc(1, sizeof(ZyHeap));
}

void zy_heap_destroy(ZyHeap *heap)
{
    if (heap != NULL) {
        mock_heap_destroy(heap);
        free(heap);
    }
}

static bool mock_owns(ZyHeap *heap, ZyGcObject *object)
{
    if (heap == NULL || object == NULL) return false;
    for (ZyGcObject *p = heap->objects; p != NULL; p = p->next) {
        if (p == object) return true;
    }
    return false;
}

bool zy_gc_retain(ZyHeap *heap, ZyGcObject *object)
{
    if (!mock_owns(heap, object) || object->refs == SIZE_MAX) return false;
    ++object->refs;
    return true;
}

bool zy_gc_release(ZyHeap *heap, ZyGcObject *object)
{
    if (!mock_owns(heap, object) || object->refs == 0) return false;
    --object->refs;
    return true;
}

size_t zy_gc_external_refcount(const ZyGcObject *object)
{
    return object == NULL ? 0 : object->refs;
}
