#include "zyron/text.h"

#include "collections/sequence.h"
#include "collections/table.h"
#include "nesting.h"
#include "zyron/collection.h"
#include "zyron/type.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *bytes;
    size_t length;
    size_t capacity;
    size_t depth;
} Buffer;

static ZyValueStatus append(Buffer *buffer, const char *bytes, size_t length)
{
    if (length > buffer->capacity - buffer->length) {
        if (length > SIZE_MAX / 2 - buffer->length) {
            return ZY_VAL_OOM;
        }
        size_t capacity = (buffer->length + length) * 2;
        char *grown = realloc(buffer->bytes, capacity);
        if (grown == NULL) {
            return ZY_VAL_OOM;
        }
        buffer->bytes = grown;
        buffer->capacity = capacity;
    }
    if (length > 0) {
        memcpy(buffer->bytes + buffer->length, bytes, length);
        buffer->length += length;
    }
    return ZY_VAL_OK;
}

static ZyValueStatus append_word(Buffer *buffer, const char *word)
{
    return append(buffer, word, strlen(word));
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

/* Text and runes inside a collection: quoted, so "1" differs from 1. */
static ZyValueStatus append_quoted(Buffer *buffer, const char *bytes, size_t length, char quote)
{
    ZyValueStatus status = append(buffer, &quote, 1);
    for (size_t i = 0; i < length && status == ZY_VAL_OK; i++) {
        char c = bytes[i];
        char escaped[2] = {'\\', c == '\n' ? 'n' : c == '\t' ? 't' : c == '\r' ? 'r'
                                  : c == '\0' ? '0' : c};
        bool plain = escaped[1] == c && c != quote && c != '\\';
        status = plain ? append(buffer, &c, 1) : append(buffer, escaped, 2);
    }
    return status == ZY_VAL_OK ? append(buffer, &quote, 1) : status;
}

static ZyValueStatus append_value(Buffer *buffer, ZyValue value);

static ZyCollStatus next_item(ZyObjectKind kind, const void *container, ZyCollCursor *cursor,
                              const void **item, const void **mapped)
{
    switch (kind) {
    case ZY_OBJ_LIST: return zy_list_next(container, cursor, item);
    case ZY_OBJ_TUPLE: return zy_tuple_next(container, cursor, item);
    case ZY_OBJ_VECTOR: return zy_vector_next(container, cursor, item);
    case ZY_OBJ_SET: return zy_set_next(container, cursor, item);
    case ZY_OBJ_MAP: return zy_map_next(container, cursor, item, mapped);
    default: return ZY_COLL_BAD_ARGUMENT;
    }
}

static ZyValueStatus append_items(Buffer *buffer, ZyObjectKind kind, const void *container)
{
    ZyCollCursor cursor = {0};
    const void *item = NULL;
    const void *mapped = NULL;
    size_t count = 0;
    ZyCollStatus next;
    while ((next = next_item(kind, container, &cursor, &item, &mapped)) == ZY_COLL_OK) {
        ZyValueStatus status = count++ > 0 ? append_word(buffer, ", ") : ZY_VAL_OK;
        if (status == ZY_VAL_OK) {
            status = append_value(buffer, *(const ZyValue *)item);
        }
        if (status == ZY_VAL_OK && kind == ZY_OBJ_MAP) {
            status = append_word(buffer, ": ");
            if (status == ZY_VAL_OK) {
                status = append_value(buffer, *(const ZyValue *)mapped);
            }
        }
        if (status != ZY_VAL_OK) {
            return status;
        }
    }
    if (next != ZY_COLL_DONE) {
        return ZY_VAL_UNSUPPORTED;
    }
    /* (1,) is a tuple, (1) is only a number in brackets. */
    return kind == ZY_OBJ_TUPLE && count == 1 ? append_word(buffer, ",") : ZY_VAL_OK;
}

static ZyValueStatus append_collection(Buffer *buffer, ZyValue value, ZyObjectKind kind)
{
    if (kind == ZY_OBJ_SPAN) {
        ZyNumberSpan span = ((const ZySpanObject *)zy_gc_data(value.as.object))->span;
        char word[80];
        if (span.step == 1) {
            snprintf(word, sizeof word, "span(%" PRId64 ", %" PRId64 ")", span.start, span.end);
        } else {
            snprintf(word, sizeof word, "span(%" PRId64 ", %" PRId64 ", %" PRId64 ")",
                     span.start, span.end, span.step);
        }
        return append_word(buffer, word);
    }
    if (kind == ZY_OBJ_SET && zy_collection_empty(value)) {
        return append_word(buffer, "set()"); /* {} is an empty map */
    }
    if (buffer->depth == ZY_VALUE_MAX_DEPTH) {
        return ZY_VAL_TOO_DEEP;
    }
    const char *brackets = kind == ZY_OBJ_TUPLE ? "()"
                           : kind == ZY_OBJ_MAP || kind == ZY_OBJ_SET ? "{}" : "[]";
    ZyValueStatus status = append(buffer, brackets, 1);
    if (status == ZY_VAL_OK) {
        buffer->depth++;
        status = append_items(buffer, kind,
                              ((const ZyCollection *)zy_gc_data(value.as.object))->container);
        buffer->depth--;
    }
    return status == ZY_VAL_OK ? append(buffer, brackets + 1, 1) : status;
}

static ZyValueStatus append_value(Buffer *buffer, ZyValue value)
{
    char word[64];
    switch (value.tag) {
    case ZY_VALUE_NIL: return append_word(buffer, "nil");
    case ZY_VALUE_LOGIC: return append_word(buffer, value.as.logic ? "true" : "false");
    case ZY_VALUE_WHOLE: snprintf(word, sizeof word, "%" PRId64, value.as.whole); break;
    case ZY_VALUE_OCTET: snprintf(word, sizeof word, "%u", (unsigned)value.as.octet); break;
    case ZY_VALUE_REAL: format_real(value.as.real, word, sizeof word); break;
    case ZY_VALUE_RUNE: {
        size_t length = encode_rune(value.as.rune, word);
        return buffer->depth > 0 ? append_quoted(buffer, word, length, '\'')
                                 : append(buffer, word, length);
    }
    case ZY_VALUE_OBJECT: {
        ZyObjectKind kind = zy_object_kind(value);
        if (kind == ZY_OBJ_TEXT) { /* only inside a collection */
            const ZyText *text = zy_text_view(value);
            return append_quoted(buffer, text->bytes, text->length, '"');
        }
        if (zy_is_collection(kind)) {
            return append_collection(buffer, value, kind);
        }
        snprintf(word, sizeof word, "<%s>", zy_type_name(zy_value_type(value)));
        break;
    }
    }
    return append_word(buffer, word);
}

ZyValueStatus zy_value_to_text(ZyHeap *heap, ZyValue value, ZyValue *out)
{
    if (zy_is_text(value)) {
        *out = value;
        return ZY_VAL_OK;
    }
    Buffer buffer = {0};
    ZyValueStatus status = append_value(&buffer, value);
    if (status == ZY_VAL_OK) {
        status = zy_text_new(heap, buffer.bytes, buffer.length, out);
    }
    free(buffer.bytes);
    return status;
}
