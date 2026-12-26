#include "internal.h"

#include <stdint.h>

ZyHeap *zy_heap_create(ZyAllocator allocator) {
    ZyHeap *heap = zy_alloc(allocator, sizeof(*heap));
    if (heap) {
        *heap = (ZyHeap){.allocator = allocator};
    }
    return heap;
}

ZyGcObject *zy_heap_alloc(ZyHeap *heap, size_t bytes, ZyTrace trace, ZyDrop drop) {
    if (!heap || heap->busy || !bytes || bytes > SIZE_MAX - sizeof(ZyGcObject)) {
        return NULL;
    }
    ZyGcObject *object = zy_alloc(heap->allocator, sizeof(*object) + bytes);
    if (!object) {
        return NULL;
    }
    *object = (ZyGcObject){
        .owner = heap,
        .next = heap->objects,
        .trace = trace,
        .drop = drop
    };
    heap->objects = object;
    heap->count++;
    /* Saturate so a large allocation cannot wrap past a GC threshold. */
    if (bytes > SIZE_MAX - heap->allocated_since_gc) {
        heap->allocated_since_gc = SIZE_MAX;
    } else {
        heap->allocated_since_gc += bytes;
    }
    return object;
}

void *zy_gc_data(ZyGcObject *object) {
    return object ? (unsigned char *)object + sizeof(*object) : NULL;
}

size_t zy_heap_count(const ZyHeap *heap) {
    return heap ? heap->count : 0;
}

void zy_heap_release_object(ZyHeap *heap, ZyGcObject *object) {
    if (object->drop) {
        object->drop(zy_gc_data(object), heap->allocator);
    }
    zy_free(heap->allocator, object);
    heap->count--;
}

void zy_heap_destroy(ZyHeap *heap) {
    if (!heap || heap->busy) {
        return;
    }
    heap->busy = true;
    while (heap->roots) {
        ZyRoot *root = heap->roots;
        heap->roots = root->next;
        zy_free(heap->allocator, root);
    }
    while (heap->objects) {
        ZyGcObject *object = heap->objects;
        heap->objects = object->next;
        zy_heap_release_object(heap, object);
    }
    zy_free(heap->allocator, heap);
}
