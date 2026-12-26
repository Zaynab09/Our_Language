#ifndef ZY_MEMORY_HEAP_TEST_FIXTURE_H
#define ZY_MEMORY_HEAP_TEST_FIXTURE_H

#include <stddef.h>

typedef struct ZyHeap ZyHeap;
typedef struct ZyGcObject ZyGcObject;
typedef struct {
    void *context;
    void *(*allocate)(void *context, size_t bytes);
    void (*release)(void *context, void *ptr);
} ZyAllocator;
typedef void (*ZyVisit)(ZyGcObject *child, void *context);
typedef void (*ZyTrace)(const void *data, ZyVisit visit, void *context);
typedef void (*ZyDrop)(void *data, ZyAllocator allocator);
ZyAllocator zy_default_allocator(void);
ZyHeap *zy_heap_create(ZyAllocator allocator);
void zy_heap_destroy(ZyHeap *heap);
ZyGcObject *zy_heap_alloc(ZyHeap *heap, size_t bytes, ZyTrace trace, ZyDrop drop);
void *zy_gc_data(ZyGcObject *object);

#endif
