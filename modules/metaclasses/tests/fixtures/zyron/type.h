#ifndef ZYRON_TYPE_TEST_FIXTURE_H
#define ZYRON_TYPE_TEST_FIXTURE_H
#include "zyron/value.h"
#include <stddef.h>
/* Test-only declarations of the develop Value API; never used in production. */
typedef enum {
    ZY_TYPE_DYNAMIC, ZY_TYPE_NIL, ZY_TYPE_WHOLE, ZY_TYPE_REAL, ZY_TYPE_LOGIC,
    ZY_TYPE_TEXT, ZY_TYPE_RUNE, ZY_TYPE_OCTET, ZY_TYPE_LIST, ZY_TYPE_TUPLE,
    ZY_TYPE_MAP, ZY_TYPE_SET, ZY_TYPE_VECTOR, ZY_TYPE_SPAN, ZY_TYPE_CALLABLE,
    ZY_TYPE_INSTANCE, ZY_TYPE_ITERATOR, ZY_TYPE_STREAM, ZY_TYPE_MODULE,
    ZY_TYPE_FAULT, ZY_TYPE_TASK
} ZyType;
bool zy_type_from_name(const char *name, size_t length, ZyType *out);
ZyValueStatus zy_type_coerce(ZyType annotation, ZyValue value, ZyValue *out);
ZyValueStatus zy_type_coerce_literal(ZyType annotation, ZyValue value, ZyValue *out);
#endif
