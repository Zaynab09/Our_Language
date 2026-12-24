#ifndef ZYRON_TYPE_PROTOCOL_H
#define ZYRON_TYPE_PROTOCOL_H

#include <stdbool.h>

/* Opaque handle owned by the shared class/object and memory modules. */
typedef struct ZyClass ZyClass;

/* Annotation identifiers, NOT Value tags or a bytecode ABI. */
typedef enum ZyTypeKind {
    ZY_TYPE_INVALID = 0,
    ZY_TYPE_WHOLE, ZY_TYPE_REAL, ZY_TYPE_LOGIC, ZY_TYPE_TEXT,
    ZY_TYPE_RUNE, ZY_TYPE_OCTET, ZY_TYPE_NIL,
    ZY_TYPE_LIST, ZY_TYPE_TUPLE, ZY_TYPE_MAP, ZY_TYPE_SET,
    ZY_TYPE_VECTOR, ZY_TYPE_SPAN,
    ZY_TYPE_CALLABLE, ZY_TYPE_INSTANCE, ZY_TYPE_ITERATOR,
    ZY_TYPE_STREAM, ZY_TYPE_MODULE, ZY_TYPE_FAULT, ZY_TYPE_TASK,
    ZY_TYPE_DYNAMIC
} ZyTypeKind;

typedef struct ZyTypeRef {
    ZyTypeKind kind;
    /* Non-NULL only for a specific instance class. Borrowed, never allocated here. */
    const ZyClass *class_type;
} ZyTypeRef;

typedef enum ZyTypeMatch {
    ZY_TYPE_NO = 0,
    ZY_TYPE_YES,
    ZY_TYPE_DEFERRED
} ZyTypeMatch;

/* The shared class module implements ancestry/MRO; no second MRO here. */
typedef ZyTypeMatch (*ZyClassCompatibilityFn)(void *context,
                                              const ZyClass *expected,
                                              const ZyClass *actual);

const char *zy_type_name(ZyTypeKind kind);
bool zy_type_from_name(const char *name, ZyTypeRef *out);
bool zy_type_valid(ZyTypeRef type);
ZyTypeMatch zy_type_match(ZyTypeRef expected, ZyTypeRef actual,
                          ZyClassCompatibilityFn class_compatibility, void *context);

#endif
