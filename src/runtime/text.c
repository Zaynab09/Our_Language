#include "zyron/text.h"

#include "zyron/type.h"

#include <assert.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Rejects overlong forms, surrogates and code points above U+10FFFF. */
static bool valid_utf8(const char *bytes, size_t length)
{
    const unsigned char *s = (const unsigned char *)bytes;
    for (size_t i = 0; i < length;) {
        unsigned char lead = s[i++];
        if (lead < 0x80) {
            continue;
        }
        size_t tail;
        unsigned char low = 0x80;
        unsigned char high = 0xBF;
        if (lead >= 0xC2 && lead <= 0xDF) {
            tail = 1;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            tail = 2;
            low = lead == 0xE0 ? 0xA0 : low;
            high = lead == 0xED ? 0x9F : high;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            tail = 3;
            low = lead == 0xF0 ? 0x90 : low;
            high = lead == 0xF4 ? 0x8F : high;
        } else {
            return false;
        }
        for (; tail > 0; tail--, i++) {
            if (i == length || s[i] < low || s[i] > high) {
                return false;
            }
            low = 0x80;
            high = 0xBF;
        }
    }
    return true;
}

/* Allocates an unfilled text. The caller writes the bytes before returning. */
static ZyText *allocate(ZyHeap *heap, size_t length, ZyValue *out)
{
    if (length >= SIZE_MAX - sizeof(ZyText)) {
        return NULL;
    }
    ZyGcObject *object = zy_heap_alloc(heap, sizeof(ZyText) + length + 1, NULL, NULL);
    if (object == NULL) {
        return NULL;
    }
    ZyText *text = zy_gc_data(object);
    text->header.kind = ZY_OBJ_TEXT;
    text->length = length;
    text->bytes[length] = '\0';
    *out = zy_from_object(object);
    return text;
}

ZyValueStatus zy_text_new(ZyHeap *heap, const char *bytes, size_t length, ZyValue *out)
{
    if (!valid_utf8(bytes, length)) {
        return ZY_VAL_BAD_TEXT;
    }
    ZyText *text = allocate(heap, length, out);
    if (text == NULL) {
        return ZY_VAL_OOM;
    }
    if (length > 0) {
        memcpy(text->bytes, bytes, length);
    }
    return ZY_VAL_OK;
}

bool zy_is_text(ZyValue value)
{
    return value.tag == ZY_VALUE_OBJECT && zy_object_kind(value) == ZY_OBJ_TEXT;
}

const ZyText *zy_text_view(ZyValue value)
{
    assert(zy_is_text(value));
    return zy_gc_data(value.as.object);
}

ZyValueStatus zy_text_concat(ZyHeap *heap, ZyValue a, ZyValue b, ZyValue *out)
{
    if (!zy_is_text(a) || !zy_is_text(b)) {
        return ZY_VAL_BAD_TYPE;
    }
    const ZyText *left = zy_text_view(a);
    const ZyText *right = zy_text_view(b);
    if (left->length > SIZE_MAX - right->length) {
        return ZY_VAL_OOM;
    }
    ZyText *text = allocate(heap, left->length + right->length, out);
    if (text == NULL) {
        return ZY_VAL_OOM;
    }
    memcpy(text->bytes, left->bytes, left->length);
    memcpy(text->bytes + left->length, right->bytes, right->length);
    return ZY_VAL_OK;
}

/* Fewest correctly rounded digits that read back as the same number. */
static void format_real(double real, char *buffer, size_t size)
{
    if (isnan(real) || isinf(real)) {
        snprintf(buffer, size, "%s", isnan(real) ? "nan" : real < 0 ? "-inf" : "inf");
        return;
    }
    int decimals = 0;
    do {
        snprintf(buffer, size, "%.*e", decimals, real);
    } while (strtod(buffer, NULL) != real && ++decimals <= 16);

    long exponent = strtol(strchr(buffer, 'e') + 1, NULL, 10);
    if (exponent >= -4 && exponent < 16) {
        long fraction = decimals - exponent;
        snprintf(buffer, size, "%.*f", fraction > 1 ? (int)fraction : 1, real);
    }
}

static size_t encode_rune(uint32_t rune, char *out)
{
    if (rune < 0x80) {
        out[0] = (char)rune;
        return 1;
    }
    size_t length = rune < 0x800 ? 2 : rune < 0x10000 ? 3 : 4;
    static const unsigned char lead[] = {0, 0, 0xC0, 0xE0, 0xF0};
    for (size_t i = length - 1; i > 0; i--) {
        out[i] = (char)(unsigned char)(0x80 | (rune & 0x3F));
        rune >>= 6;
    }
    out[0] = (char)(unsigned char)(lead[length] | rune);
    return length;
}

ZyValueStatus zy_value_to_text(ZyHeap *heap, ZyValue value, ZyValue *out)
{
    char buffer[64];
    size_t length = 0;
    switch (value.tag) {
    case ZY_VALUE_NIL: strcpy(buffer, "nil"); break;
    case ZY_VALUE_LOGIC: strcpy(buffer, value.as.logic ? "true" : "false"); break;
    case ZY_VALUE_WHOLE: snprintf(buffer, sizeof buffer, "%" PRId64, value.as.whole); break;
    case ZY_VALUE_OCTET: snprintf(buffer, sizeof buffer, "%u", (unsigned)value.as.octet); break;
    case ZY_VALUE_REAL: format_real(value.as.real, buffer, sizeof buffer); break;
    case ZY_VALUE_RUNE:
        /* The length is explicit because the rune may be U+0000. */
        length = encode_rune(value.as.rune, buffer);
        return zy_text_new(heap, buffer, length, out);
    case ZY_VALUE_OBJECT:
        switch (zy_object_kind(value)) {
        case ZY_OBJ_TEXT: *out = value; return ZY_VAL_OK;
        case ZY_OBJ_LIST: case ZY_OBJ_TUPLE: case ZY_OBJ_MAP:
        case ZY_OBJ_SET: case ZY_OBJ_VECTOR: case ZY_OBJ_SPAN:
            return ZY_VAL_UNSUPPORTED;
        default:
            snprintf(buffer, sizeof buffer, "<%s>", zy_type_name(zy_value_type(value)));
            break;
        }
        break;
    }
    length = strlen(buffer);
    return zy_text_new(heap, buffer, length, out);
}
