#ifndef ZY_LITERAL_H
#define ZY_LITERAL_H

#include "lexer/lexer.h"

/*
 * Turns the spelling of a TEXT or RUNE token into its value. Knows nothing of
 * the Value API and never allocates. The caller builds the value:
 *   zy_text_new(heap, bytes, length, &out)   pass length: \0 is allowed inside
 *   zy_rune(code)
 *
 * Escapes: \n \t \r \0 \" \' \\ in both kinds of literal. There is no \u.
 * Other characters stand for themselves and must be valid UTF-8 (no overlong
 * forms, surrogates or values above U+10FFFF).
 */
typedef enum {
    ZY_LITERAL_OK = 0,
    ZY_LITERAL_BAD_ESCAPE,  /* bad: the backslash and the character after it */
    ZY_LITERAL_BAD_UTF8,    /* bad: the first byte of the malformed sequence */
    ZY_LITERAL_BAD_RUNE,    /* bad: the whole literal; it is not one character */
    ZY_LITERAL_BAD_ARGUMENT /* NULL, or span is not a quoted part of source */
} ZyLiteralStatus;

/*
 * span is that of a token of source, quotes included. The first error is
 * reported. bad is optional and is written only with the first three errors;
 * the other outputs are written only on OK.
 */

/* buffer needs room for span.end - span.begin - 2 bytes, the most a literal can
 * give, and may be NULL if that is 0. It must not overlap source. No zero byte
 * is added. After an error its contents are unspecified. */
ZyLiteralStatus zy_literal_text(ZySource source, ZySourceSpan span, char *buffer,
                                size_t *length, ZySourceSpan *bad);
/* *code is a Unicode scalar value. */
ZyLiteralStatus zy_literal_rune(ZySource source, ZySourceSpan span, uint32_t *code,
                                ZySourceSpan *bad);

#endif
