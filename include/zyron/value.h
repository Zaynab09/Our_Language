#ifndef ZYRON_VALUE_H
#define ZYRON_VALUE_H

#include "memory/heap.h"

#include <stdint.h>

/* shortcut: placeholder with only what closures need, replace with Yahyo's
 * Value API as soon as feature/value-object provides it. */
typedef enum { ZY_VALUE_NIL, ZY_VALUE_WHOLE, ZY_VALUE_OBJECT } ZyValueTag;

typedef struct {
    ZyValueTag tag;
    union {
        int64_t whole;
        ZyGcObject *object;
    } as;
} ZyValue;

#endif
