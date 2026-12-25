#include "zyron/type_adapter.h"

#include <string.h>

bool zy_meta_type_to_shared(ZyTypeKind kind, ZyType *out)
{
    const char *name = zy_meta_type_name(kind);
    ZyType shared;
    if (name == NULL || out == NULL ||
        !zy_type_from_name(name, strlen(name), &shared)) {
        return false;
    }
    *out = shared;
    return true;
}

ZyValueStatus zy_meta_type_coerce(ZyTypeKind annotation, ZyValue value,
                                 bool literal, ZyValue *out)
{
    ZyType shared;
    if (out == NULL || !zy_meta_type_to_shared(annotation, &shared)) {
        return ZY_VAL_BAD_TYPE;
    }
    return literal ? zy_type_coerce_literal(shared, value, out)
                   : zy_type_coerce(shared, value, out);
}
