#ifndef ZYRON_CLOSURE_H
#define ZYRON_CLOSURE_H

#include "zyron/frame.h"
#include "zyron/symtable.h"
#include "zyron/value.h"

/* A captured variable. The local slot of its function and every closure that
 * uses it point to the same cell, so all of them see an assignment. */
typedef struct {
    ZyObject header;
    ZyValue value;
} ZyCell;

typedef struct {
    ZyObject header;
    const ZyFunction *function; /* not owned, must outlive the closure */
    size_t cell_count;
    ZyGcObject *cells[];
} ZyClosure;

/* Both return NULL when out of memory. The caller must make the new object
 * reachable from a GC root before the next collection. */
ZyGcObject *zy_cell_new(ZyHeap *heap, ZyValue value);

/* captures is the list built by zy_scope_capture for this function.
 * locals are the slots of the running function: captured ones hold cells.
 * enclosing is the running closure, NULL if it captures nothing itself. */
ZyGcObject *zy_closure_new(ZyHeap *heap, const ZyFunction *function,
                           const ZyCapture *captures, size_t capture_count,
                           const ZyValue *locals, const ZyClosure *enclosing);

#endif
