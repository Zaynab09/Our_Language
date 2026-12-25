#ifndef ZY_MEMORY_INTERNAL_H
#define ZY_MEMORY_INTERNAL_H

#include "memory/gc.h"

#include <stdalign.h>

typedef struct ZyRoot {
    const void *address;
    ZyTrace trace;
    struct ZyRoot *next;
} ZyRoot;

/* Private prefix. The public object model lives in the trailing storage. */
struct ZyGcObject {
    alignas(max_align_t) ZyHeap *owner;
    ZyGcObject *next;
    ZyGcObject *pending;
    ZyTrace trace;
    ZyDrop drop;
    size_t external_refs;
    bool marked;
};

struct ZyHeap {
    ZyAllocator allocator;
    ZyRoot *roots;
    ZyGcObject *objects;
    size_t count;
    size_t allocated_since_gc;
    bool busy;
};

void zy_heap_release_object(ZyHeap *heap, ZyGcObject *object);

#endif
