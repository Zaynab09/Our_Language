#include "zyron/value.h"

#include "number.h"
#include "zyron/text.h"

#include <assert.h>
#include <math.h>
#include <string.h>

ZyObjectKind zy_object_kind(ZyValue value)
{
    assert(value.tag == ZY_VALUE_OBJECT && value.as.object != NULL);
    return ((const ZyObject *)zy_gc_data(value.as.object))->kind;
}

static bool is_collection(ZyObjectKind kind)
{
    return kind == ZY_OBJ_LIST || kind == ZY_OBJ_TUPLE || kind == ZY_OBJ_MAP ||
           kind == ZY_OBJ_SET || kind == ZY_OBJ_VECTOR || kind == ZY_OBJ_SPAN;
}

bool zy_value_identical(ZyValue a, ZyValue b)
{
    if (a.tag != b.tag) {
        return false;
    }
    switch (a.tag) {
    case ZY_VALUE_NIL: return true;
    case ZY_VALUE_WHOLE: return a.as.whole == b.as.whole;
    case ZY_VALUE_REAL: return memcmp(&a.as.real, &b.as.real, sizeof(double)) == 0;
    case ZY_VALUE_LOGIC: return a.as.logic == b.as.logic;
    case ZY_VALUE_RUNE: return a.as.rune == b.as.rune;
    case ZY_VALUE_OCTET: return a.as.octet == b.as.octet;
    case ZY_VALUE_OBJECT: return a.as.object == b.as.object;
    }
    return false;
}

ZyValueStatus zy_value_equal(ZyValue a, ZyValue b, bool *out)
{
    if (zy_is_number(a) && zy_is_number(b)) {
        *out = zy_number_compare(a, b) == ZY_ORDER_EQUAL;
        return ZY_VAL_OK;
    }
    if (a.tag != ZY_VALUE_OBJECT || b.tag != ZY_VALUE_OBJECT || a.as.object == b.as.object) {
        *out = zy_value_identical(a, b);
        return ZY_VAL_OK;
    }
    ZyObjectKind kind = zy_object_kind(a);
    if (kind != zy_object_kind(b)) {
        *out = false;
        return ZY_VAL_OK;
    }
    if (is_collection(kind)) {
        return ZY_VAL_UNSUPPORTED;
    }
    if (kind == ZY_OBJ_TEXT) {
        const ZyText *x = zy_text_view(a);
        const ZyText *y = zy_text_view(b);
        *out = x->length == y->length && memcmp(x->bytes, y->bytes, x->length) == 0;
        return ZY_VAL_OK;
    }
    *out = false;
    return ZY_VAL_OK;
}

/* SplitMix64 finalizer: spreads small keys over all bits. */
static uint64_t mix(uint64_t x)
{
    x += UINT64_C(0x9e3779b97f4a7c15);
    x = (x ^ (x >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    x = (x ^ (x >> 27)) * UINT64_C(0x94d049bb133111eb);
    return x ^ (x >> 31);
}

static uint64_t hash_real(double real)
{
    int64_t whole;
    if (zy_real_to_whole(real, &whole)) {
        return mix((uint64_t)whole);
    }
    uint64_t bits;
    memcpy(&bits, &real, sizeof bits);
    return mix(bits);
}

/* FNV-1a. shortcut: not seeded, so keys chosen by an attacker can collide. */
static uint64_t hash_text(const ZyText *text)
{
    uint64_t hash = UINT64_C(0xcbf29ce484222325);
    for (size_t i = 0; i < text->length; i++) {
        hash = (hash ^ (unsigned char)text->bytes[i]) * UINT64_C(0x100000001b3);
    }
    return mix(hash);
}

ZyValueStatus zy_value_hash(ZyValue value, uint64_t *out)
{
    /* Keeps true, 'a' and nil apart from the numbers with the same bits. */
    const uint64_t salt = (uint64_t)value.tag << 56;
    switch (value.tag) {
    case ZY_VALUE_NIL: *out = mix(salt ^ UINT64_C(0xff)); return ZY_VAL_OK;
    case ZY_VALUE_WHOLE: *out = mix((uint64_t)value.as.whole); return ZY_VAL_OK;
    case ZY_VALUE_OCTET: *out = mix(value.as.octet); return ZY_VAL_OK;
    case ZY_VALUE_LOGIC: *out = mix(salt ^ (value.as.logic ? 1u : 0u)); return ZY_VAL_OK;
    case ZY_VALUE_RUNE: *out = mix(salt ^ value.as.rune); return ZY_VAL_OK;
    case ZY_VALUE_REAL:
        if (isnan(value.as.real)) {
            return ZY_VAL_UNHASHABLE;
        }
        *out = hash_real(value.as.real);
        return ZY_VAL_OK;
    case ZY_VALUE_OBJECT: break;
    }
    ZyObjectKind kind = zy_object_kind(value);
    if (kind == ZY_OBJ_TEXT) {
        *out = hash_text(zy_text_view(value));
        return ZY_VAL_OK;
    }
    if (kind == ZY_OBJ_TUPLE || kind == ZY_OBJ_SPAN) {
        return ZY_VAL_UNSUPPORTED;
    }
    if (is_collection(kind)) {
        return ZY_VAL_UNHASHABLE;
    }
    *out = mix((uint64_t)(uintptr_t)value.as.object);
    return ZY_VAL_OK;
}

ZyValueStatus zy_value_truthy(ZyValue value, bool *out)
{
    switch (value.tag) {
    case ZY_VALUE_NIL: *out = false; return ZY_VAL_OK;
    case ZY_VALUE_WHOLE: *out = value.as.whole != 0; return ZY_VAL_OK;
    case ZY_VALUE_REAL: *out = value.as.real != 0.0; return ZY_VAL_OK;
    case ZY_VALUE_LOGIC: *out = value.as.logic; return ZY_VAL_OK;
    case ZY_VALUE_RUNE: *out = true; return ZY_VAL_OK;
    case ZY_VALUE_OCTET: *out = value.as.octet != 0; return ZY_VAL_OK;
    case ZY_VALUE_OBJECT: break;
    }
    ZyObjectKind kind = zy_object_kind(value);
    if (is_collection(kind)) {
        return ZY_VAL_UNSUPPORTED;
    }
    *out = kind != ZY_OBJ_TEXT || zy_text_view(value)->length != 0;
    return ZY_VAL_OK;
}

bool zy_value_item_equal(const void *a, const void *b)
{
    bool equal = false;
    return zy_value_equal(*(const ZyValue *)a, *(const ZyValue *)b, &equal) == ZY_VAL_OK &&
           equal;
}

bool zy_value_item_hash(const void *item, uint64_t *out)
{
    return zy_value_hash(*(const ZyValue *)item, out) == ZY_VAL_OK;
}
