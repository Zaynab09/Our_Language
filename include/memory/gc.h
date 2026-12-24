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

/* Optional ownership for native code outside the traced graph. New objects
 * start with zero external references. Pair each successful retain with one
 * release. Reaching zero removes this root; only GC or shutdown frees data. */
bool zy_gc_retain(ZyHeap *heap, ZyGcObject *object);
bool zy_gc_release(ZyHeap *heap, ZyGcObject *object);
size_t zy_gc_external_refcount(const ZyGcObject *object);

/* Explicit stop-the-world mark-and-sweep. reclaimed is optional.
 * Invalid heap, reentry or a foreign object returns false without sweeping. */
bool zy_gc_collect(ZyHeap *heap, size_t *reclaimed);

/* Call after publishing all roots. Collect if successful payload allocations
 * since the last successful GC total at least byte_budget. Zero disables
 * the trigger. Skipping collection succeeds and reports zero reclaimed. */
bool zy_gc_safepoint(ZyHeap *heap, size_t byte_budget, size_t *reclaimed);

#endif
