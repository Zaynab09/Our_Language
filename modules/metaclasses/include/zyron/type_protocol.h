#ifndef ZYRON_TYPE_PROTOCOL_H
#define ZYRON_TYPE_PROTOCOL_H

#include <stdbool.h>

/* Opaque handle owned by the shared class/object and memory modules. */
typedef struct ZyClass ZyClass;

/* Local annotation identifiers, NOT shared ZyType values or bytecode ABI.
 * Namespaced to coexist with Yahyo's zyron/type.h. */
typedef enum ZyTypeKind {
    ZY_META_TYPE_INVALID = 0,
    ZY_META_TYPE_WHOLE, ZY_META_TYPE_REAL, ZY_META_TYPE_LOGIC, ZY_META_TYPE_TEXT,
    ZY_META_TYPE_RUNE, ZY_META_TYPE_OCTET, ZY_META_TYPE_NIL,
    ZY_META_TYPE_LIST, ZY_META_TYPE_TUPLE, ZY_META_TYPE_MAP, ZY_META_TYPE_SET,
    ZY_META_TYPE_VECTOR, ZY_META_TYPE_SPAN,
    ZY_META_TYPE_CALLABLE, ZY_META_TYPE_INSTANCE, ZY_META_TYPE_ITERATOR,
    ZY_META_TYPE_STREAM, ZY_META_TYPE_MODULE, ZY_META_TYPE_FAULT, ZY_META_TYPE_TASK,
    ZY_META_TYPE_DYNAMIC
} ZyTypeKind;

typedef struct ZyTypeRef {
    ZyTypeKind kind;
    /* Non-NULL only for a specific instance class. Borrowed, never allocated here. */
    const ZyClass *class_type;
} ZyTypeRef;

typedef enum ZyTypeMatch {
    ZY_META_TYPE_NO = 0,
    ZY_META_TYPE_YES,
    ZY_META_TYPE_DEFERRED
} ZyTypeMatch;

/* The shared class module implements ancestry/MRO; no second MRO here. */
typedef ZyTypeMatch (*ZyClassCompatibilityFn)(void *context,
                                              const ZyClass *expected,
                                              const ZyClass *actual);

const char *zy_meta_type_name(ZyTypeKind kind);
bool zy_meta_type_from_name(const char *name, ZyTypeRef *out);
bool zy_meta_type_valid(ZyTypeRef type);
ZyTypeMatch zy_meta_type_match(ZyTypeRef expected, ZyTypeRef actual,
                          ZyClassCompatibilityFn class_compatibility, void *context);

#endif
