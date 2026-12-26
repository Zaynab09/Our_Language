#include "zyron/type_protocol.h"

#include <stddef.h>
#include <string.h>

static const char *const names[] = {
    NULL, "whole", "real", "logic", "text", "rune", "octet", "nil",
    "list", "tuple", "map", "set", "vector", "span", "callable",
    "instance", "iterator", "stream", "module", "fault", "task", "dynamic"
};

_Static_assert(sizeof(names) / sizeof(names[0]) == ZY_META_TYPE_DYNAMIC + 1,
               "type names must cover all approved types");

const char *zy_meta_type_name(ZyTypeKind kind)
{
    return kind > ZY_META_TYPE_INVALID && kind <= ZY_META_TYPE_DYNAMIC ? names[kind] : NULL;
}

bool zy_meta_type_from_name(const char *name, ZyTypeRef *out)
{
    if (out == NULL) {
        return false;
    }
    *out = (ZyTypeRef){0};
    if (name == NULL) {
        return false;
    }
    for (int i = ZY_META_TYPE_WHOLE; i <= ZY_META_TYPE_DYNAMIC; ++i) {
        if (strcmp(names[i], name) == 0) {
            out->kind = (ZyTypeKind)i;
            return true;
        }
    }
    return false;
}

bool zy_meta_type_valid(ZyTypeRef type)
{
    return zy_meta_type_name(type.kind) != NULL &&
           (type.class_type == NULL || type.kind == ZY_META_TYPE_INSTANCE);
}

ZyTypeMatch zy_meta_type_match(ZyTypeRef expected, ZyTypeRef actual,
                          ZyClassCompatibilityFn class_compatibility, void *context)
{
    if (!zy_meta_type_valid(expected) || !zy_meta_type_valid(actual)) {
        return ZY_META_TYPE_NO;
    }
    if (expected.kind == ZY_META_TYPE_DYNAMIC) {
        return ZY_META_TYPE_YES;
    }
    if (actual.kind == ZY_META_TYPE_DYNAMIC) {
        return ZY_META_TYPE_DEFERRED;
    }
    if (expected.kind != actual.kind) {
        /* Only whole -> real is an implicit runtime annotation conversion.
         * Whole literals -> octet are handled separately by the shared API. */
        if (expected.kind == ZY_META_TYPE_REAL && actual.kind == ZY_META_TYPE_WHOLE) {
            return ZY_META_TYPE_DEFERRED;
        }
        return ZY_META_TYPE_NO;
    }
    if (expected.kind != ZY_META_TYPE_INSTANCE || expected.class_type == NULL ||
        expected.class_type == actual.class_type) {
        return ZY_META_TYPE_YES;
    }
    if (actual.class_type == NULL || class_compatibility == NULL) {
        return ZY_META_TYPE_DEFERRED;
    }
    ZyTypeMatch answer = class_compatibility(context, expected.class_type, actual.class_type);
    return answer == ZY_META_TYPE_YES || answer == ZY_META_TYPE_NO ? answer : ZY_META_TYPE_DEFERRED;
}
