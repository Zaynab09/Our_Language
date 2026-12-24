#ifndef ZY_COLLECTIONS_COMMON_H
#define ZY_COLLECTIONS_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Containers store items by value and know them only through ZyItemType, so
 * they do not depend on the Value API. Items are copied bytewise; the
 * containers never own what an item points to. A GC trace walks the items with
 * the *_next functions. Not thread-safe.
 */
typedef enum {
    ZY_COLL_OK = 0,
    ZY_COLL_DONE,        /* end of iteration */
    ZY_COLL_OOM,
    ZY_COLL_INDEX,       /* index out of range */
    ZY_COLL_NO_KEY,
    ZY_COLL_UNHASHABLE,
    ZY_COLL_CHANGED,     /* items were added or removed during iteration */
    ZY_COLL_BAD_ARGUMENT,
    ZY_COLL_ERROR        /* a callback failed; it keeps the details in its context */
} ZyCollStatus;

/*
 * Callbacks write *out and return OK, or return UNHASHABLE (hash only), OOM or
 * ERROR. The container stops at the first failure and returns that status.
 * They may read any container but must not change one that is in use.
 * context comes from the *_equal or zy_tuple_hash call, for example to limit
 * the depth of nested containers. Other operations pass NULL.
 */
typedef ZyCollStatus (*ZyItemEqual)(const void *a, const void *b, void *context, bool *out);
/* Equal items must hash equally. */
typedef ZyCollStatus (*ZyItemHash)(const void *item, void *context, uint64_t *out);

typedef struct {
    size_t size; /* bytes per item, not 0; any alignment up to max_align_t */
    ZyItemEqual equal;
    ZyItemHash hash;
} ZyItemType;

/* Zero-initialize to start; reuse only with the same container. */
typedef struct {
    size_t position;
    uint64_t version;
    bool started;
} ZyCollCursor;

/* On any failure a container is unchanged and outputs are not written, except
 * that a failed *_new stores NULL. Pointers given back are borrowed and valid
 * until the next add, remove or free. Index 0 is the first item; there are no
 * negative indexes. An item argument may point into the same container. */

#endif
