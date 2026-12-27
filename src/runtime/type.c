#include "zyron/type.h"

#include <assert.h>
#include <string.h>

/* Indexed by ZyType. */
static const char *const names[] = {
    "dynamic", "nil", "whole", "real", "logic", "text", "rune", "octet",
    "list", "tuple", "map", "set", "vector", "span",
    "callable", "instance", "iterator", "stream", "module", "fault", "task"
};
_Static_assert(sizeof names / sizeof names[0] == ZY_TYPE_TASK + 1, "one name per type");

const char *zy_type_name(ZyType type)
{
    return names[type];
}

bool zy_type_from_name(const char *name, size_t length, ZyType *out)
{
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (strlen(names[i]) == length && memcmp(names[i], name, length) == 0) {
            *out = (ZyType)i;
            return true;
        }
    }
    return false;
}

ZyType zy_value_type(ZyValue value)
{
    switch (value.tag) {
    case ZY_VALUE_NIL: return ZY_TYPE_NIL;
    case ZY_VALUE_WHOLE: return ZY_TYPE_WHOLE;
    case ZY_VALUE_REAL: return ZY_TYPE_REAL;
    case ZY_VALUE_LOGIC: return ZY_TYPE_LOGIC;
    case ZY_VALUE_RUNE: return ZY_TYPE_RUNE;
    case ZY_VALUE_OCTET: return ZY_TYPE_OCTET;
    case ZY_VALUE_OBJECT: break;
    }
    switch (zy_object_kind(value)) {
    case ZY_OBJ_TEXT: return ZY_TYPE_TEXT;
    case ZY_OBJ_LIST: return ZY_TYPE_LIST;
    case ZY_OBJ_TUPLE: return ZY_TYPE_TUPLE;
    case ZY_OBJ_MAP: return ZY_TYPE_MAP;
    case ZY_OBJ_SET: return ZY_TYPE_SET;
    case ZY_OBJ_VECTOR: return ZY_TYPE_VECTOR;
    case ZY_OBJ_SPAN: return ZY_TYPE_SPAN;
    case ZY_OBJ_CALLABLE:
    case ZY_OBJ_CLASS:
    case ZY_OBJ_METHOD: return ZY_TYPE_CALLABLE;
    case ZY_OBJ_INSTANCE: return ZY_TYPE_INSTANCE;
    case ZY_OBJ_ITERATOR: return ZY_TYPE_ITERATOR;
    case ZY_OBJ_STREAM: return ZY_TYPE_STREAM;
    case ZY_OBJ_MODULE: return ZY_TYPE_MODULE;
    case ZY_OBJ_FAULT: return ZY_TYPE_FAULT;
    case ZY_OBJ_TASK: return ZY_TYPE_TASK;
    case ZY_OBJ_CELL: break;
    }
    assert(0 && "a cell is not a program value");
    return ZY_TYPE_DYNAMIC;
}

ZyTypeCheck zy_type_check(ZyType annotation, ZyType known)
{
    if (annotation == ZY_TYPE_DYNAMIC || annotation == known) {
        return ZY_CHECK_ACCEPT;
    }
    if (known == ZY_TYPE_DYNAMIC || (annotation == ZY_TYPE_REAL && known == ZY_TYPE_WHOLE)) {
        return ZY_CHECK_RUNTIME;
    }
    return ZY_CHECK_REJECT;
}

ZyValueStatus zy_type_coerce(ZyType annotation, ZyValue value, ZyValue *out)
{
    if (annotation == ZY_TYPE_REAL && value.tag == ZY_VALUE_WHOLE) {
        *out = zy_real((double)value.as.whole);
        return ZY_VAL_OK;
    }
    if (annotation != ZY_TYPE_DYNAMIC && annotation != zy_value_type(value)) {
        return ZY_VAL_BAD_TYPE;
    }
    *out = value;
    return ZY_VAL_OK;
}

ZyValueStatus zy_type_coerce_literal(ZyType annotation, ZyValue value, ZyValue *out)
{
    if (annotation == ZY_TYPE_OCTET && value.tag == ZY_VALUE_WHOLE) {
        if (value.as.whole < 0 || value.as.whole > UINT8_MAX) {
            return ZY_VAL_OVERFLOW;
        }
        *out = zy_octet((uint8_t)value.as.whole);
        return ZY_VAL_OK;
    }
    return zy_type_coerce(annotation, value, out);
}
