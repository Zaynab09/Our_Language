#ifndef ZY_ITERATOR_INTERNAL_H
#define ZY_ITERATOR_INTERNAL_H
#include "zyron/iterator.h"
#include "collections/span.h"

/* The value adapter supplies the container or inline ZyNumberSpan from owner.
 * Its address must remain valid until owner is collected. */
ZyIterStatus zy_iterator_open(ZyHeap *heap, ZyGcObject *owner, ZyObjectKind kind,
                              const void *storage, ZyValue *out);
ZyIterStatus zy_stream_next(ZyGcObject *owner, ZyValue *out);
#endif
