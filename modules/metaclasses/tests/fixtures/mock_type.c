#include "zyron/type.h"
#include <string.h>

/* Standalone test double for the shared type API, not runtime code.
 * The VM uses Yahyo's real implementation; this exercises our adapter. */
bool zy_type_from_name(const char *name, size_t length, ZyType *out)
{
    static const char *const names[] = {
        "dynamic", "nil", "whole", "real", "logic", "text", "rune", "octet",
        "list", "tuple", "map", "set", "vector", "span", "callable", "instance",
        "iterator", "stream", "module", "fault", "task"
    };
    for (size_t i = 0; i < sizeof(names)/sizeof(names[0]); ++i) {
        if (strlen(names[i]) == length && memcmp(names[i], name, length) == 0) {
            *out = (ZyType)i;
            return true;
        }
    }
    return false;
}

ZyValueStatus zy_type_coerce(ZyType annotation, ZyValue value, ZyValue *out)
{
    if (annotation == ZY_TYPE_DYNAMIC ||
        (annotation == ZY_TYPE_NIL && value.tag == ZY_VALUE_NIL) ||
        (annotation == ZY_TYPE_WHOLE && value.tag == ZY_VALUE_WHOLE) ||
        (annotation == ZY_TYPE_REAL && value.tag == ZY_VALUE_REAL) ||
        (annotation == ZY_TYPE_LOGIC && value.tag == ZY_VALUE_LOGIC) ||
        (annotation == ZY_TYPE_OCTET && value.tag == ZY_VALUE_OCTET) ||
        (annotation == ZY_TYPE_RUNE && value.tag == ZY_VALUE_RUNE)) {
        *out = value;
        return ZY_VAL_OK;
    }
    if (annotation == ZY_TYPE_REAL && value.tag == ZY_VALUE_WHOLE) {
        *out = zy_real((double)value.as.whole);
        return ZY_VAL_OK;
    }
    return ZY_VAL_BAD_TYPE;
}

ZyValueStatus zy_type_coerce_literal(ZyType annotation, ZyValue value, ZyValue *out)
{
    if (annotation == ZY_TYPE_OCTET && value.tag == ZY_VALUE_WHOLE) {
        if (value.as.whole < 0 || value.as.whole > 255) {
            return ZY_VAL_OVERFLOW;
        }
        *out = zy_octet((uint8_t)value.as.whole);
        return ZY_VAL_OK;
    }
    return zy_type_coerce(annotation, value, out);
}
