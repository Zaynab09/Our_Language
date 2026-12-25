#ifndef ZYRON_TYPE_H
#define ZYRON_TYPE_H

#include "zyron/value.h"

#include <stddef.h>

/* CHECK_TYPE stores these numbers in .zybc files: keep them and add new types
 * at the end. */
typedef enum {
    ZY_TYPE_DYNAMIC, /* also: no annotation, or type unknown to the analyzer */
    ZY_TYPE_NIL, ZY_TYPE_WHOLE, ZY_TYPE_REAL, ZY_TYPE_LOGIC, ZY_TYPE_TEXT,
    ZY_TYPE_RUNE, ZY_TYPE_OCTET,
    ZY_TYPE_LIST, ZY_TYPE_TUPLE, ZY_TYPE_MAP, ZY_TYPE_SET, ZY_TYPE_VECTOR,
    ZY_TYPE_SPAN,
    ZY_TYPE_CALLABLE, ZY_TYPE_INSTANCE, ZY_TYPE_ITERATOR, ZY_TYPE_STREAM,
    ZY_TYPE_MODULE, ZY_TYPE_FAULT, ZY_TYPE_TASK
} ZyType;

const char *zy_type_name(ZyType type);
/* Exact, case-sensitive spelling of an annotation. False when unknown. */
bool zy_type_from_name(const char *name, size_t length, ZyType *out);
/* Never DYNAMIC. Internal cells must be unwrapped first. */
ZyType zy_value_type(ZyValue value);

typedef enum {
    ZY_CHECK_ACCEPT, /* store as is, no runtime check */
    ZY_CHECK_REJECT, /* report a type error */
    ZY_CHECK_RUNTIME /* emit a zy_type_coerce step */
} ZyTypeCheck;

/* For the analyzer: can a value of the known type be stored under the
 * annotation? A whole stored as real gives RUNTIME, because it is converted.
 * For literals call zy_type_coerce_literal instead. */
ZyTypeCheck zy_type_check(ZyType annotation, ZyType known);

/* Checks an assigned value; out receives the value to store. Converts whole to
 * real, rounding above 2^53. BAD_TYPE when the value does not fit. */
ZyValueStatus zy_type_coerce(ZyType annotation, ZyValue value, ZyValue *out);
/* For literals. Also turns whole into octet, OVERFLOW outside 0..255. */
ZyValueStatus zy_type_coerce_literal(ZyType annotation, ZyValue value, ZyValue *out);

#endif
