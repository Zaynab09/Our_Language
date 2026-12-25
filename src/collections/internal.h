#ifndef ZY_COLLECTIONS_INTERNAL_H
#define ZY_COLLECTIONS_INTERNAL_H

#include <string.h>

#include "collections/common.h"

/* splitmix64 finalizer: spreads poor user hashes over all bits. */
static inline uint64_t zy_mix(uint64_t x) {
    x ^= x >> 30;
    x *= UINT64_C(0xbf58476d1ce4e5b9);
    x ^= x >> 27;
    x *= UINT64_C(0x94d049bb133111eb);
    return x ^ (x >> 31);
}

/* Binds a fresh cursor to the container version, or detects a change. */
static inline ZyCollStatus zy_cursor_check(ZyCollCursor *cursor, uint64_t version) {
    if (!cursor->started) {
        cursor->started = true;
        cursor->version = version;
    }
    return cursor->version == version ? ZY_COLL_OK : ZY_COLL_CHANGED;
}

#endif
