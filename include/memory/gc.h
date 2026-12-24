#ifndef ZY_MEMORY_GC_H
#define ZY_MEMORY_GC_H

#include "heap.h"

#include <stdbool.h>

/* Register an initialized pointer slot or a stable owner of dynamic roots.
 * The address is borrowed until removed. Registering the same address and
 * trace twice is idempotent. All referenced objects must belong to this heap. */
bool zy_gc_add_root(ZyHeap *heap, ZyGcObject **slot);
bool zy_gc_add_source(ZyHeap *heap, const void *source, ZyTrace trace);
bool zy_gc_remove_root(ZyHeap *heap, const void *address);

/* Explicit stop-the-world mark-and-sweep. reclaimed is optional.
 * Invalid heap, reentry or a foreign object returns false without sweeping. */
bool zy_gc_collect(ZyHeap *heap, size_t *reclaimed);

#endif
