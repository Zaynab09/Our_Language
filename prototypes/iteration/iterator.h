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

/* Sequential, read-only sources only. The cursor owns the index. */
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

/* Source and returned items must remain valid for the duration of traversal. */
ZyIterator zy_iter(ZyIterable iterable);
ZyIterResult zy_next(ZyIterator *cursor);

#endif
