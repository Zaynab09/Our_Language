#ifndef ZYRON_TEXT_H
#define ZYRON_TEXT_H

#include "zyron/value.h"

#include <stddef.h>

/* Immutable valid UTF-8. length counts bytes. A zero byte follows them
 * for C functions, but the text itself may contain zero bytes too. */
typedef struct {
    ZyObject header;
    size_t length;
    char bytes[];
} ZyText;

/* New objects must become reachable from a GC root before the next collection.
 * bytes are copied and may be NULL only when length is 0. */
ZyValueStatus zy_text_new(ZyHeap *heap, const char *bytes, size_t length, ZyValue *out);
bool zy_is_text(ZyValue value);
/* Borrowed while the object is alive. The value must be a text. */
const ZyText *zy_text_view(ZyValue value);
/* BAD_TYPE unless both values are text. */
ZyValueStatus zy_text_concat(ZyHeap *heap, ZyValue a, ZyValue b, ZyValue *out);

/* What show prints: a text is returned as is, a real always keeps a fraction
 * or an exponent and reads back as the same number, a collection
 * lists its items with quoted text and runes, any other object becomes <type>.
 * TOO_DEEP for a collection that contains itself. Expects the "C" locale. */
ZyValueStatus zy_value_to_text(ZyHeap *heap, ZyValue value, ZyValue *out);

#endif
