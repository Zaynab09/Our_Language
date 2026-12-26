#ifndef ZYRON_VALUE_H
#define ZYRON_VALUE_H

#include "memory/heap.h"

#include <stdbool.h>
#include <stdint.h>

/* NIL is 0, so a zero-initialized value is nil. */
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
        uint32_t rune; /* Unicode scalar value */
        uint8_t octet;
        ZyGcObject *object; /* never NULL */
    } as;
} ZyValue;

/* CALLABLE is a function, CLASS a blueprint, METHOD a method bound to its
 * receiver. The language type of all three is callable. CELL is internal:
 * programs never see it as a value. */
typedef enum {
    ZY_OBJ_TEXT, ZY_OBJ_LIST, ZY_OBJ_TUPLE, ZY_OBJ_MAP, ZY_OBJ_SET,
    ZY_OBJ_VECTOR, ZY_OBJ_SPAN, ZY_OBJ_CALLABLE, ZY_OBJ_INSTANCE,
    ZY_OBJ_ITERATOR, ZY_OBJ_STREAM, ZY_OBJ_MODULE, ZY_OBJ_FAULT,
    ZY_OBJ_TASK, ZY_OBJ_CLASS, ZY_OBJ_METHOD, ZY_OBJ_CELL
} ZyObjectKind;

/* First field of the payload of every heap object stored in a ZyValue. */
typedef struct {
    ZyObjectKind kind;
} ZyObject;

typedef enum {
    ZY_VAL_OK = 0,
    ZY_VAL_OOM,
    ZY_VAL_BAD_TYPE,    /* operation or annotation does not accept the type */
    ZY_VAL_OVERFLOW,    /* result does not fit its type */
    ZY_VAL_ZERO_DIVIDE,
    ZY_VAL_BAD_SHIFT,   /* shift count outside 0..63 */
    ZY_VAL_UNHASHABLE,
    ZY_VAL_BAD_TEXT,    /* bytes are not valid UTF-8 */
    ZY_VAL_UNSUPPORTED, /* collection whose items are not ZyValue */
    ZY_VAL_BAD_VALUE,   /* right type, but no result exists for this content */
    ZY_VAL_TOO_DEEP     /* nested deeper than ZY_VALUE_MAX_DEPTH, or contains itself */
} ZyValueStatus;

/* Limit of nested collections for equality, hashing and text. */
#define ZY_VALUE_MAX_DEPTH 200

static inline ZyValue zy_nil(void)
{
    return (ZyValue){.tag = ZY_VALUE_NIL};
}

static inline ZyValue zy_whole(int64_t whole)
{
    return (ZyValue){.tag = ZY_VALUE_WHOLE, .as.whole = whole};
}

static inline ZyValue zy_real(double real)
{
    return (ZyValue){.tag = ZY_VALUE_REAL, .as.real = real};
}

static inline ZyValue zy_logic(bool logic)
{
    return (ZyValue){.tag = ZY_VALUE_LOGIC, .as.logic = logic};
}

static inline ZyValue zy_rune(uint32_t rune)
{
    return (ZyValue){.tag = ZY_VALUE_RUNE, .as.rune = rune};
}

static inline ZyValue zy_octet(uint8_t octet)
{
    return (ZyValue){.tag = ZY_VALUE_OCTET, .as.octet = octet};
}

static inline ZyValue zy_from_object(ZyGcObject *object)
{
    return (ZyValue){.tag = ZY_VALUE_OBJECT, .as.object = object};
}

/* The value must be an OBJECT whose payload starts with ZyObject. */
ZyObjectKind zy_object_kind(ZyValue value);

/* In all functions of the Value API outputs are written only on ZY_VAL_OK. */

/* Same object, or same type and same bits. Not a language operator. */
bool zy_value_identical(ZyValue a, ZyValue b);
/* Different types are unequal, except numbers, which compare exactly.
 * Collections of one kind compare their contents, so a list holding NaN is
 * not equal even to itself. */
ZyValueStatus zy_value_equal(ZyValue a, ZyValue b, bool *out);
/* Equal values hash equally. NaN, list, vector, map and set are
 * UNHASHABLE, and so is a tuple that holds one of them.
 * The hash of an object is stable because the heap does not move objects. */
ZyValueStatus zy_value_hash(ZyValue value, uint64_t *out);
/* False for false, nil, zero, empty text and empty collections. */
ZyValueStatus zy_value_truthy(ZyValue value, bool *out);

#endif
