#ifndef ZYRON_VALUE_TEST_FIXTURE_H
#define ZYRON_VALUE_TEST_FIXTURE_H

#include "memory/heap.h"
#include <stdint.h>
#include <stdbool.h>

/* Standalone test fixture ONLY: status enum snapshot from Yahyo's
 * include/zyron/value.h at commit 7130bef3165f4b4519ae9db78cd4d45a8a410aed.
 * Never install or add this directory to a production include path. */
typedef enum {
    ZY_VALUE_NIL, ZY_VALUE_WHOLE, ZY_VALUE_OBJECT,
    ZY_VALUE_REAL, ZY_VALUE_LOGIC, ZY_VALUE_RUNE, ZY_VALUE_OCTET
} ZyValueTag;
typedef struct {
    ZyValueTag tag;
    union {
        int64_t whole;
        double real;
        bool logic;
        uint32_t rune;
        uint8_t octet;
        ZyGcObject *object;
    } as;
} ZyValue;
typedef enum {
    ZY_OBJ_TEXT, ZY_OBJ_LIST, ZY_OBJ_TUPLE, ZY_OBJ_MAP, ZY_OBJ_SET,
    ZY_OBJ_VECTOR, ZY_OBJ_SPAN, ZY_OBJ_CALLABLE, ZY_OBJ_INSTANCE,
    ZY_OBJ_ITERATOR, ZY_OBJ_STREAM, ZY_OBJ_MODULE, ZY_OBJ_FAULT,
    ZY_OBJ_TASK, ZY_OBJ_CLASS, ZY_OBJ_METHOD, ZY_OBJ_CELL
} ZyObjectKind;
typedef struct {
    ZyObjectKind kind;
} ZyObject;
static inline ZyValue zy_nil(void) { return (ZyValue){.tag = ZY_VALUE_NIL}; }
static inline ZyValue zy_whole(int64_t whole) {
    return (ZyValue){.tag = ZY_VALUE_WHOLE, .as.whole = whole};
}
static inline ZyValue zy_real(double real) {
    return (ZyValue){.tag = ZY_VALUE_REAL, .as.real = real};
}
static inline ZyValue zy_octet(uint8_t octet) {
    return (ZyValue){.tag = ZY_VALUE_OCTET, .as.octet = octet};
}
static inline ZyValue zy_logic(bool logic) {
    return (ZyValue){.tag = ZY_VALUE_LOGIC, .as.logic = logic};
}
static inline ZyValue zy_from_object(ZyGcObject *object) {
    return (ZyValue){.tag = ZY_VALUE_OBJECT, .as.object = object};
}

typedef enum {
    ZY_VAL_OK = 0,
    ZY_VAL_OOM,
    ZY_VAL_BAD_TYPE,
    ZY_VAL_OVERFLOW,
    ZY_VAL_ZERO_DIVIDE,
    ZY_VAL_BAD_SHIFT,
    ZY_VAL_UNHASHABLE,
    ZY_VAL_BAD_TEXT,
    ZY_VAL_UNSUPPORTED,
    ZY_VAL_BAD_VALUE,
    ZY_VAL_TOO_DEEP
} ZyValueStatus;

#endif
