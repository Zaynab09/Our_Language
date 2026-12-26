#ifndef ZY_LEXER_UTF8_H
#define ZY_LEXER_UTF8_H

#include <stddef.h>

/* Size of the single well-formed UTF-8 character at s, or 0. available is not 0. */
static inline size_t zy_utf8_size(const unsigned char *s, size_t available) {
    unsigned char first = s[0], low = 0x80, high = 0xBF;
    size_t size;
    if (first < 0x80) return 1;
    if (first >= 0xC2 && first <= 0xDF) size = 2;
    else if (first >= 0xE0 && first <= 0xEF) size = 3;
    else if (first >= 0xF0 && first <= 0xF4) size = 4;
    else return 0;
    /* No overlong forms, surrogates or values above U+10FFFF. */
    if (first == 0xE0) low = 0xA0;
    if (first == 0xED) high = 0x9F;
    if (first == 0xF0) low = 0x90;
    if (first == 0xF4) high = 0x8F;
    if (size > available || s[1] < low || s[1] > high) return 0;
    for (size_t i = 2; i < size; i++)
        if (s[i] < 0x80 || s[i] > 0xBF) return 0;
    return size;
}

#endif
