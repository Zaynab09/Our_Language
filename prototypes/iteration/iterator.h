#ifndef ZY_ITERATOR_H
#define ZY_ITERATOR_H

#include <stddef.h>

typedef enum {
    ZY_ITER_ERROR = 0,
    ZY_ITER_OK,
    ZY_ITER_DONE
} ZyIterStatus;

/* item is borrowed and meaningful only for OK; NULL is a valid item. */
typedef struct {
    ZyIterStatus status;
    const void *item;
} ZyIterResult;

/* Read-only indexed source. Each call must depend on the supplied index,
 * not on a shared traversal position. The adapter validates its own context.
 * Return DONE at the end, including index SIZE_MAX for a maximal source. */
typedef ZyIterResult (*ZyReadItem)(const void *source, size_t index);

typedef struct {
    const void *source;
    ZyReadItem read;
} ZyIterable;

typedef enum {
    ZY_ITER_FAILED = 0,
    ZY_ITER_ACTIVE,
    ZY_ITER_EXHAUSTED
} ZyIteratorState;

typedef struct {
    ZyIterable iterable;
    size_t index;
    ZyIteratorState state;
} ZyIterator;

/* Initialize via zy_iter; the cursor fields are read-only to callers.
 * Keep the source and borrowed items alive and stable throughout traversal.
 * Synchronization of shared data belongs to the caller. */
ZyIterator zy_iter(ZyIterable iterable);
ZyIterResult zy_next(ZyIterator *cursor);

#endif
