#ifndef ZY_ITERATOR_H
#define ZY_ITERATOR_H

#include "iter_status.h"
#include "zyron/value.h"

/* source must be a live language value in heap. On OK publish the returned
 * iterator in a GC root before collecting. Collections get fresh cursors. A stream is its own iterator.
 * A rooted active iterator traces its source and the source traces its items. */
ZyIterStatus zy_iter(ZyHeap *heap, ZyValue source, ZyValue *out);

/* Writes out only on OK, including a yielded nil. Root object results kept
 * across safepoints. DONE and traversal failures are terminal. */
ZyIterStatus zy_next(ZyValue iterator, ZyValue *out);

#endif
