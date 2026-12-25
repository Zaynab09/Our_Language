#ifndef ZY_MEMORY_HEAP_H
#define ZY_MEMORY_HEAP_H

#include "allocator.h"

typedef struct ZyHeap ZyHeap;
typedef struct ZyGcObject ZyGcObject;

/* Report all strong references, including duplicate edges. NULL is allowed.
 * Call visit only during this trace. Never mutate the graph while tracing. */
typedef void (*ZyVisit)(ZyGcObject *child, void *context);
typedef void (*ZyTrace)(const void *data, ZyVisit visit, void *context);

/* Release only private, unmanaged resources. Other objects may be gone. */
typedef void (*ZyDrop)(void *data, ZyAllocator allocator);

/* v0.1: the VM, its heap and the event loop share one owner thread.
 * All heap access, including root changes and collection, belongs to it.
 * The caller enforces this contract. Destroy releases even rooted objects. */
ZyHeap *zy_heap_create(ZyAllocator allocator);
void zy_heap_destroy(ZyHeap *heap);
size_t zy_heap_count(const ZyHeap *heap);

/* Allocation never runs GC. Initialize payload fields before collection or
 * destruction. A leaf may omit trace, a self-contained object may omit drop.
 * Zero size, overflow, allocation failure or a busy heap returns NULL. */
ZyGcObject *zy_heap_alloc(ZyHeap *heap, size_t bytes, ZyTrace trace, ZyDrop drop);

/* Borrowed max_align_t-aligned storage, valid while the object is alive. */
void *zy_gc_data(ZyGcObject *object);

#endif
