#ifndef ZY_MEMORY_GENERATOR_ROOTS_H
#define ZY_MEMORY_GENERATOR_ROOTS_H

#include "generator.h"
#include "memory/heap.h"

/* Allocate a ZY_OBJ_STREAM. The optional frame belongs to the same heap.
 * Its trace must visit saved locals, a suspended call and any emitted value.
 * The step receives zy_gc_data(frame). Failure leaves the frame untouched. */
ZyGcObject *zy_gc_generator_new(ZyHeap *heap, ZyGeneratorStep step, ZyGcObject *frame);

/* Pass a handle returned by zy_gc_generator_new. Keep the generator reachable
 * during next and while borrowing the item. Copy and root a value before
 * resuming if it has to survive the next step. */
ZyIterResult zy_gc_generator_next(ZyGcObject *handle);

#endif
